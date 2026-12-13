import json
import os
import tempfile
import threading
import unittest
from pathlib import Path
from urllib.request import Request, urlopen

# Allow running as: python -m unittest discover -s backend/tests
BACKEND_DIR = Path(__file__).resolve().parents[1]
import sys
if str(BACKEND_DIR) not in sys.path:
    sys.path.insert(0, str(BACKEND_DIR))

from app.db import connect, init_db  # noqa: E402
from app import repository  # noqa: E402
from app.server import create_server  # noqa: E402


class SchemaAndIngestTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.db_path = Path(self.tmp.name) / "test.db"
        self.conn = connect(self.db_path)
        init_db(self.conn)

    def tearDown(self):
        self.conn.close()
        self.tmp.cleanup()

    def test_schema_tables_exist(self):
        rows = self.conn.execute(
            "SELECT name FROM sqlite_master WHERE type='table' ORDER BY name"
        ).fetchall()
        names = {r["name"] for r in rows}
        expected = {
            "players",
            "devices",
            "racket_calibrations",
            "sessions",
            "session_summaries",
            "candidate_events",
            "event_feature_metrics",
            "feedback_corrections",
            "sync_state",
            "sync_artifacts",
            "api_ingest_idempotency",
            "schema_migrations",
        }
        self.assertTrue(expected.issubset(names), f"missing tables: {expected - names}")

    def test_upsert_player_device_calibration(self):
        player = repository.upsert_player(self.conn, {"player_id": "p1", "display_name": "Alice"})
        self.assertEqual(player["player_id"], "p1")
        self.assertEqual(player["display_name"], "Alice")

        device = repository.upsert_device(self.conn, {
            "device_id": "d1",
            "player_id": "p1",
            "hardware_model": "XIAO-nRF52840",
            "firmware_version": "0.1.0",
        })
        self.assertEqual(device["device_id"], "d1")
        self.assertEqual(device["player_id"], "p1")

        cal = repository.upsert_calibration(self.conn, {
            "calibration_id": "cal-1",
            "device_id": "d1",
            "player_id": "p1",
            "axis_map_id": 1,
            "calibration_status": "active",
        })
        self.assertEqual(cal["calibration_id"], "cal-1")
        self.assertEqual(cal["axis_map_id"], 1)

    def test_ingest_session_summary_events_idempotent(self):
        payload = {
            "device_id": "dev-001",
            "session_id": "sess-001",
            "player_id": "player-1",
            "source": "ble_sync",
            "session": {
                "sport": "padel",
                "start_mono_ms": 1000,
                "end_mono_ms": 5000,
                "firmware_version": "fw-0.1.0",
                "protocol_version": "v0",
                "schema_version": 0,
                "event_count": 2,
                "digest": "abc123",
                "integrity_status": "verified",
            },
            "summary": {
                "summary_version": "s0",
                "total_events": 2,
                "valid_events": 2,
                "invalid_events": 0,
                "session_duration_ms": 4000,
                "metrics": {"max_swing_speed": 12.3},
            },
            "events": [
                {
                    "event_seq": 1,
                    "t_start_ms": 1100,
                    "duration_ms": 120,
                    "schema_version": 0,
                    "quality_flags": 0,
                    "crc_ok": 1,
                    "decoded_features": {"peak_gyro_z": 420},
                    "feature_metrics": [
                        {"metric_name": "peak_gyro_z", "metric_value_num": 420, "unit": "dps", "evidence_class": "measured"}
                    ],
                },
                {
                    "event_seq": 2,
                    "t_start_ms": 2200,
                    "duration_ms": 90,
                    "schema_version": 0,
                    "quality_flags": 0,
                    "crc_ok": 1,
                    "decoded_features": {"peak_gyro_z": 510},
                },
            ],
        }

        first = repository.ingest_session_bundle(self.conn, payload)
        self.assertTrue(first["ok"])
        self.assertEqual(first["events_received"], 2)
        self.assertEqual(first["events_inserted"], 2)
        self.assertEqual(first["events_updated"], 0)
        self.assertTrue(first["summary_stored"])

        # Repeat same ingest: must be idempotent (no duplicates, no errors).
        second = repository.ingest_session_bundle(self.conn, payload)
        self.assertTrue(second["ok"])
        self.assertEqual(second["events_received"], 2)
        self.assertEqual(second["events_inserted"], 0)
        self.assertEqual(second["events_updated"], 2)

        sessions = repository.list_sessions(self.conn, device_id="dev-001")
        self.assertEqual(len(sessions), 1)
        self.assertEqual(sessions[0]["session_id"], "sess-001")
        self.assertEqual(sessions[0]["player_id"], "player-1")

        events = repository.list_events(self.conn, "dev-001", "sess-001")
        self.assertEqual(len(events), 2)
        self.assertEqual([e["event_seq"] for e in events], [1, 2])
        self.assertEqual(events[0]["t_start_ms"], 1100)
        # feature metric stored
        self.assertEqual(len(events[0]["feature_metrics"]), 1)
        self.assertEqual(events[0]["feature_metrics"][0]["metric_name"], "peak_gyro_z")
        self.assertEqual(events[0]["feature_metrics"][0]["metric_value_num"], 420.0)

        # Summary stored
        summary = repository.get_session_summary(self.conn, "dev-001", "sess-001")
        self.assertIsNotNone(summary)
        self.assertEqual(summary["total_events"], 2)
        metrics = json.loads(summary["metrics_json"])
        self.assertEqual(metrics["max_swing_speed"], 12.3)

    def test_feedback_correction(self):
        # session must exist
        repository.ingest_session_bundle(self.conn, {
            "device_id": "d2", "session_id": "s2", "events": [],
        })
        fb = repository.create_feedback_correction(self.conn, {
            "device_id": "d2",
            "session_id": "s2",
            "event_seq": 1,
            "correction_type": "label_correction",
            "original_label": "forehand",
            "corrected_label": "backhand",
            "source": "user",
        })
        self.assertEqual(fb["correction_type"], "label_correction")
        listed = repository.list_feedback_corrections(self.conn, "d2", "s2")
        self.assertEqual(len(listed), 1)
        self.assertEqual(listed[0]["corrected_label"], "backhand")


class HttpApiTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.db_path = str(Path(self.tmp.name) / "api.db")
        self.server = create_server(host="127.0.0.1", port=0, db_path=self.db_path)
        self.port = self.server.server_address[1]
        self.thread = threading.Thread(target=self.server.serve_forever, daemon=True)
        self.thread.start()

    def tearDown(self):
        self.server.shutdown()
        self.server.server_close()
        self.thread.join(timeout=2)
        self.tmp.cleanup()

    def _request(self, method, path, body=None, headers=None):
        data = None if body is None else json.dumps(body).encode("utf-8")
        req = Request(f"http://127.0.0.1:{self.port}{path}", data=data, method=method)
        req.add_header("Content-Type", "application/json")
        for k, v in (headers or {}).items():
            req.add_header(k, v)
        try:
            with urlopen(req, timeout=5) as resp:
                return resp.status, json.loads(resp.read().decode("utf-8"))
        except Exception as e:
            # urllib throws on non-2xx; handle
            if hasattr(e, "read"):
                return e.code, json.loads(e.read().decode("utf-8"))
            raise

    def test_health(self):
        status, body = self._request("GET", "/health")
        self.assertEqual(status, 200)
        self.assertTrue(body["ok"])

    def test_ingest_and_list_via_http(self):
        status, body = self._request("POST", "/v1/players", {"player_id": "p1", "display_name": "A"})
        self.assertEqual(status, 200)
        self.assertEqual(body["player"]["player_id"], "p1")

        status, body = self._request("POST", "/v1/devices", {"device_id": "dev-http", "player_id": "p1"})
        self.assertEqual(status, 200)

        ingest = {
            "device_id": "dev-http",
            "session_id": "sess-http",
            "player_id": "p1",
            "summary": {"total_events": 1, "valid_events": 1},
            "events": [{"event_seq": 10, "t_start_ms": 100, "duration_ms": 50}],
        }
        status, body = self._request("POST", "/v1/ingest/session", ingest)
        self.assertEqual(status, 200)
        self.assertEqual(body["events_inserted"], 1)

        # Repeat: idempotent (no duplicates)
        status, body = self._request("POST", "/v1/ingest/session", ingest)
        self.assertEqual(status, 200)
        self.assertEqual(body["events_inserted"], 0)
        self.assertEqual(body["events_updated"], 1)

        status, body = self._request("GET", "/v1/sessions?device_id=dev-http")
        self.assertEqual(status, 200)
        self.assertEqual(len(body["sessions"]), 1)

        status, body = self._request("GET", "/v1/sessions/dev-http/sess-http/events")
        self.assertEqual(status, 200)
        self.assertEqual(body["count"], 1)
        self.assertEqual(body["events"][0]["event_seq"], 10)

        # feedback
        status, body = self._request("POST", "/v1/sessions/dev-http/sess-http/feedback", {
            "correction_type": "false_positive",
            "event_seq": 10,
            "notes": "not a swing",
        })
        self.assertEqual(status, 201)
        status, body = self._request("GET", "/v1/sessions/dev-http/sess-http/feedback")
        self.assertEqual(status, 200)
        self.assertEqual(len(body["feedback"]), 1)

    def test_request_level_idempotency_key(self):
        ingest = {
            "device_id": "dev-idem",
            "session_id": "sess-idem",
            "events": [{"event_seq": 1, "t_start_ms": 1, "duration_ms": 1}],
        }
        status, body1 = self._request("POST", "/v1/ingest/session", ingest, headers={"X-Idempotency-Key": "k1"})
        self.assertEqual(status, 200)
        status, body2 = self._request("POST", "/v1/ingest/session", ingest, headers={"X-Idempotency-Key": "k1"})
        self.assertEqual(status, 200)
        self.assertTrue(body2.get("idempotent_replay"))
        # underlying row still only once
        status, listed = self._request("GET", "/v1/sessions/dev-idem/sess-idem/events")
        self.assertEqual(listed["count"], 1)


if __name__ == "__main__":
    unittest.main()
