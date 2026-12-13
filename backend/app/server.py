import json
import os
import traceback
from http import HTTPStatus
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, urlparse

from . import repository
from .db import connect, init_db, json_loads


def _json_response(handler: BaseHTTPRequestHandler, status: int, payload: dict) -> None:
    body = json.dumps(payload, separators=(",", ":"), ensure_ascii=False).encode("utf-8")
    handler.send_response(status)
    handler.send_header("Content-Type", "application/json; charset=utf-8")
    handler.send_header("Content-Length", str(len(body)))
    handler.end_headers()
    handler.wfile.write(body)


def _read_json(handler: BaseHTTPRequestHandler) -> dict:
    length = int(handler.headers.get("Content-Length", "0"))
    raw = handler.rfile.read(length) if length > 0 else b""
    if not raw:
        return {}
    try:
        data = json.loads(raw.decode("utf-8"))
    except json.JSONDecodeError as e:
        raise ValueError(f"invalid JSON: {e}") from e
    if not isinstance(data, dict):
        raise ValueError("JSON body must be an object")
    return data


def _error(handler: BaseHTTPRequestHandler, status: int, message: str, details: dict | None = None) -> None:
    payload = {"ok": False, "error": message}
    if details:
        payload["details"] = details
    _json_response(handler, status, payload)


class PaddleHandler(BaseHTTPRequestHandler):
    server_version = "PaddleBackend/0.1"

    def log_message(self, fmt: str, *args) -> None:  # quieter tests
        if os.environ.get("PADDLE_BACKEND_LOG", "1") != "0":
            super().log_message(fmt, *args)

    @property
    def db_path(self):
        return self.server.db_path  # type: ignore[attr-defined]

    def _conn(self):
        conn = connect(self.db_path)
        init_db(conn)
        return conn

    def _route(self):
        parsed = urlparse(self.path)
        path = parsed.path.rstrip("/") or "/"
        query = {k: v[0] if len(v) == 1 else v for k, v in parse_qs(parsed.query).items()}
        parts = [p for p in path.split("/") if p]
        return path, parts, query

    def do_GET(self):  # noqa: N802
        try:
            self._handle_get()
        except Exception as e:
            traceback.print_exc()
            _error(self, 500, "internal_error", {"message": str(e)})

    def do_POST(self):  # noqa: N802
        try:
            self._handle_post()
        except ValueError as e:
            _error(self, 400, "bad_request", {"message": str(e)})
        except KeyError as e:
            _error(self, 400, "missing_field", {"field": str(e)})
        except Exception as e:
            traceback.print_exc()
            _error(self, 500, "internal_error", {"message": str(e)})

    def do_PUT(self):  # noqa: N802
        self.do_POST()

    def _handle_get(self):
        path, parts, query = self._route()
        conn = self._conn()
        try:
            if path == "/health":
                return _json_response(self, 200, {"ok": True, "service": "paddle-backend", "db": str(self.db_path)})

            # /v1/sessions?device_id=&player_id=
            if path == "/v1/sessions":
                sessions = repository.list_sessions(
                    conn,
                    device_id=query.get("device_id"),
                    player_id=query.get("player_id"),
                    limit=int(query.get("limit", 100)),
                )
                return _json_response(self, 200, {"ok": True, "sessions": sessions})

            # /v1/sessions/{device_id}/{session_id}
            if len(parts) == 4 and parts[0] == "v1" and parts[1] == "sessions":
                device_id, session_id = parts[2], parts[3]
                session = repository.get_session(conn, device_id, session_id)
                if not session:
                    return _error(self, 404, "not_found", {"resource": "session"})
                summary = repository.get_session_summary(conn, device_id, session_id)
                return _json_response(self, 200, {"ok": True, "session": session, "summary": summary})

            # /v1/sessions/{device_id}/{session_id}/events
            if len(parts) == 5 and parts[0] == "v1" and parts[1] == "sessions" and parts[4] == "events":
                device_id, session_id = parts[2], parts[3]
                session = repository.get_session(conn, device_id, session_id)
                if not session:
                    return _error(self, 404, "not_found", {"resource": "session"})
                events = repository.list_events(conn, device_id, session_id)
                return _json_response(self, 200, {
                    "ok": True,
                    "device_id": device_id,
                    "session_id": session_id,
                    "count": len(events),
                    "events": events,
                })

            # /v1/sessions/{device_id}/{session_id}/feedback
            if len(parts) == 5 and parts[0] == "v1" and parts[1] == "sessions" and parts[4] == "feedback":
                device_id, session_id = parts[2], parts[3]
                feedback = repository.list_feedback_corrections(conn, device_id, session_id)
                return _json_response(self, 200, {"ok": True, "feedback": feedback})

            # /v1/players/{player_id}
            if len(parts) == 3 and parts[0] == "v1" and parts[1] == "players":
                player = repository.get_player(conn, parts[2])
                if not player:
                    return _error(self, 404, "not_found", {"resource": "player"})
                return _json_response(self, 200, {"ok": True, "player": player})

            # /v1/devices/{device_id}
            if len(parts) == 3 and parts[0] == "v1" and parts[1] == "devices":
                device = repository.get_device(conn, parts[2])
                if not device:
                    return _error(self, 404, "not_found", {"resource": "device"})
                return _json_response(self, 200, {"ok": True, "device": device})

            # /v1/calibrations/{calibration_id}
            if len(parts) == 3 and parts[0] == "v1" and parts[1] == "calibrations":
                cal = repository.get_calibration(conn, parts[2])
                if not cal:
                    return _error(self, 404, "not_found", {"resource": "calibration"})
                return _json_response(self, 200, {"ok": True, "calibration": cal})

            return _error(self, 404, "not_found", {"path": path})
        finally:
            conn.close()

    def _handle_post(self):
        path, parts, _query = self._route()
        body = _read_json(self)
        conn = self._conn()
        try:
            # Upsert player
            if path == "/v1/players":
                _require(body, ["player_id"])
                player = repository.upsert_player(conn, body)
                return _json_response(self, 200, {"ok": True, "player": player})

            # Upsert device
            if path == "/v1/devices":
                _require(body, ["device_id"])
                device = repository.upsert_device(conn, body)
                return _json_response(self, 200, {"ok": True, "device": device})

            # Upsert calibration
            if path == "/v1/calibrations":
                _require(body, ["calibration_id"])
                cal = repository.upsert_calibration(conn, body)
                return _json_response(self, 200, {"ok": True, "calibration": cal})

            # Ingest session summary + events (idempotent)
            if path == "/v1/ingest/session":
                _require(body, ["device_id", "session_id"])
                # Validate event shapes
                for i, ev in enumerate(body.get("events") or []):
                    if not isinstance(ev, dict):
                        raise ValueError(f"events[{i}] must be an object")
                    if "event_seq" not in ev:
                        raise ValueError(f"events[{i}].event_seq is required")
                    if not isinstance(ev["event_seq"], int):
                        raise ValueError(f"events[{i}].event_seq must be an integer")
                    for j, m in enumerate(ev.get("feature_metrics") or []):
                        if not isinstance(m, dict) or "metric_name" not in m:
                            raise ValueError(f"events[{i}].feature_metrics[{j}].metric_name is required")
                if body.get("summary") is not None and not isinstance(body.get("summary"), dict):
                    raise ValueError("summary must be an object")
                if body.get("session") is not None and not isinstance(body.get("session"), dict):
                    raise ValueError("session must be an object")

                # Request-level idempotency key (optional). Natural idempotency is also enforced by
                # (device_id, session_id, event_seq) PK on candidate_events.
                idem_key = self.headers.get("X-Idempotency-Key") or body.get("idempotency_key")
                scope = "session_ingest"
                if idem_key:
                    existing = repository.get_ingest_idempotency(conn, scope, body["device_id"], body["session_id"], str(idem_key))
                    if existing and existing.get("response_body_json"):
                        cached = json_loads(existing["response_body_json"])
                        cached["idempotent_replay"] = True
                        return _json_response(self, int(existing.get("response_status") or 200), cached)

                result = repository.ingest_session_bundle(conn, body)

                if idem_key:
                    repository.store_ingest_idempotency(
                        conn, scope, body["device_id"], body["session_id"], str(idem_key),
                        request_hash=None, status=200, body=result,
                    )
                return _json_response(self, 200, result)

            # Feedback correction for a session
            if len(parts) == 5 and parts[0] == "v1" and parts[1] == "sessions" and parts[4] == "feedback":
                device_id, session_id = parts[2], parts[3]
                if not repository.get_session(conn, device_id, session_id):
                    return _error(self, 404, "not_found", {"resource": "session"})
                _require(body, ["correction_type"])
                payload = dict(body)
                payload["device_id"] = device_id
                payload["session_id"] = session_id
                fb = repository.create_feedback_correction(conn, payload)
                return _json_response(self, 201, {"ok": True, "feedback": fb})

            # Upsert sync state for a session
            if len(parts) == 5 and parts[0] == "v1" and parts[1] == "sessions" and parts[4] == "sync-state":
                device_id, session_id = parts[2], parts[3]
                if not repository.get_session(conn, device_id, session_id):
                    return _error(self, 404, "not_found", {"resource": "session"})
                _require(body, ["state"])
                payload = dict(body)
                payload["device_id"] = device_id
                payload["session_id"] = session_id
                st = repository.upsert_sync_state(conn, payload)
                return _json_response(self, 200, {"ok": True, "sync_state": st})

            return _error(self, 404, "not_found", {"path": path})
        finally:
            conn.close()


def _require(body: dict, fields: list[str]) -> None:
    missing = [f for f in fields if body.get(f) is None or body.get(f) == ""]
    if missing:
        raise ValueError(f"missing required field(s): {', '.join(missing)}")


def create_server(host: str = "127.0.0.1", port: int = 8000, db_path: str | None = None) -> ThreadingHTTPServer:
    server = ThreadingHTTPServer((host, port), PaddleHandler)
    server.db_path = db_path  # type: ignore[attr-defined]
    # Ensure DB initialized
    conn = connect(db_path)
    init_db(conn)
    conn.close()
    return server


def serve(host: str = "127.0.0.1", port: int = 8000, db_path: str | None = None) -> None:
    server = create_server(host=host, port=port, db_path=db_path)
    print(f"Paddle backend listening on http://{host}:{port} (db={db_path or os.environ.get('PADDLE_BACKEND_DB', 'backend/paddle_backend.db')})")
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        server.server_close()


if __name__ == "__main__":
    serve(
        host=os.environ.get("PADDLE_BACKEND_HOST", "127.0.0.1"),
        port=int(os.environ.get("PADDLE_BACKEND_PORT", "8000")),
        db_path=os.environ.get("PADDLE_BACKEND_DB"),
    )
