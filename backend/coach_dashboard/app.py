from __future__ import annotations

import json
import mimetypes
import os
import sys
from http import HTTPStatus
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, urlparse

from db import connect, init_db, json_dumps, json_loads, new_id, row_to_dict, rows_to_dicts, utc_now_iso

BASE_DIR = Path(__file__).resolve().parent
STATIC_DIR = BASE_DIR / "static"
DEFAULT_DB = Path(os.environ.get("COACH_DB_PATH", str(BASE_DIR / "coach_dashboard.db")))


def _json_response(handler: BaseHTTPRequestHandler, status: int, payload: dict) -> None:
    body = json.dumps(payload, ensure_ascii=False).encode("utf-8")
    handler.send_response(status)
    handler.send_header("Content-Type", "application/json; charset=utf-8")
    handler.send_header("Content-Length", str(len(body)))
    handler.send_header("Cache-Control", "no-store")
    handler.end_headers()
    handler.wfile.write(body)


def _read_json(handler: BaseHTTPRequestHandler) -> dict:
    length = int(handler.headers.get("Content-Length", "0"))
    raw = handler.rfile.read(length) if length > 0 else b"{}"
    if not raw:
        return {}
    try:
        data = json.loads(raw.decode("utf-8"))
    except Exception as e:
        raise ValueError(f"Invalid JSON body: {e}") from e
    if not isinstance(data, dict):
        raise ValueError("JSON body must be an object")
    return data


def _safe_int(value, default=None):
    if value is None or value == "":
        return default
    try:
        return int(value)
    except Exception:
        return default


def _safe_float(value, default=None):
    if value is None or value == "":
        return default
    try:
        return float(value)
    except Exception:
        return default


def _iso_or_none(value):
    if value is None:
        return None
    if isinstance(value, str) and value.strip():
        return value.strip()
    return None


def _duration_minutes_from_session(session: dict) -> float | None:
    # Real export carries startMonoMs/endMonoMs in summary.session; duration not explicit.
    start = session.get("start_mono_ms")
    end = session.get("end_mono_ms")
    if start is None or end is None:
        return None
    try:
        ms = int(end) - int(start)
    except Exception:
        return None
    if ms < 0:
        return None
    return round(ms / 60000.0, 2)


def _compute_injury_snapshot(conn, player_id: str) -> dict:
    sessions = rows_to_dicts(
        conn.execute(
            """
            SELECT * FROM sessions WHERE player_id = ?
            ORDER BY COALESCE(started_at, imported_at) DESC, imported_at DESC
            """,
            (player_id,),
        ).fetchall()
    )
    now = utc_now_iso()
    source_ids = [s["id"] for s in sessions]
    base = {
        "id": new_id("risk"),
        "player_id": player_id,
        "computed_at": now,
        "formula_version": "injury-risk-v1-real-metrics-only",
        "source_session_ids_json": json_dumps(source_ids),
    }
    if not sessions:
        snap = {
            **base,
            "status": "unavailable",
            "risk_level": None,
            "acwr_ratio": None,
            "overhead_share_pct": None,
            "high_intensity_pct": None,
            "late_match_fade_pct": None,
            "timing_drift_ms": None,
            "primary_driver": None,
            "recommended_action": None,
            "recovery_hours": None,
            "input_summary_json": json_dumps({"reason": "no_sessions"}),
            "unavailable_reason": "No real imported sessions for this player.",
        }
        _store_injury_snapshot(conn, snap)
        return snap

    def load_of(s):
        # Real volume proxy: usable_event_count preferred, else candidate_event_count, else event_count.
        for k in ("usable_event_count", "candidate_event_count", "event_count"):
            v = s.get(k)
            if v is not None:
                try:
                    return float(v)
                except Exception:
                    pass
        return 0.0

    latest = sessions[0]
    prior = sessions[1:]
    acute = load_of(latest)
    chronic = (sum(load_of(s) for s in prior) / len(prior)) if prior else acute
    acwr = round(acute / chronic, 2) if chronic > 0 else 1.0

    # quality stress: flagged / candidate
    cand = latest.get("candidate_event_count") or 0
    flagged = latest.get("quality_flagged_event_count") or 0
    quality_stress_pct = round((flagged / cand) * 100, 1) if cand else None

    crc_cov = latest.get("crc_ok_coverage")
    crc_cov_pct = round(float(crc_cov) * 100, 1) if crc_cov is not None else None

    # Risk points based only on real available signals.
    risk_points = 0.0
    drivers = []
    if len(prior) >= 1:
        if acwr >= 1.3:
            risk_points += 2.5
            drivers.append(f"Acute event-load spike ({acwr}x vs prior avg)")
        elif acwr >= 1.15:
            risk_points += 1.0
            drivers.append(f"Mild event-load increase ({acwr}x vs prior avg)")
        elif acwr <= 0.7:
            drivers.append(f"Load drop ({acwr}x vs prior avg)")
    else:
        drivers.append("Only one session imported; load ratio confidence limited")

    if quality_stress_pct is not None:
        if quality_stress_pct >= 20:
            risk_points += 1.5
            drivers.append(f"High quality-flag rate ({quality_stress_pct}%)")
        elif quality_stress_pct >= 8:
            risk_points += 0.5
            drivers.append(f"Moderate quality-flag rate ({quality_stress_pct}%)")

    if crc_cov_pct is not None and crc_cov_pct < 95:
        risk_points += 1.0
        drivers.append(f"Low CRC-ok coverage ({crc_cov_pct}%)")

    if risk_points >= 3.0:
        level = "elevated"
        recovery = 48
        action = "Reduce next session volume and review data quality before high-load work."
    elif risk_points >= 1.5:
        level = "monitor"
        recovery = 24
        action = "Monitor next session load and data quality; avoid sudden volume spike."
    else:
        level = "optimal"
        recovery = 12
        action = "No load spike or quality stress detected from available real metrics."

    snap = {
        **base,
        "status": "computed",
        "risk_level": level,
        "acwr_ratio": acwr,
        "overhead_share_pct": None,  # needs ML stroke classification
        "high_intensity_pct": None,  # needs intensity model
        "late_match_fade_pct": None, # needs timeline/events
        "timing_drift_ms": None,     # needs timing model
        "primary_driver": drivers[0] if drivers else "No risk signal from available metrics",
        "recommended_action": action,
        "recovery_hours": recovery,
        "input_summary_json": json_dumps({
            "sessions_considered": len(sessions),
            "latest_session_id": latest["id"],
            "acute_load_usable_events": acute,
            "chronic_load_usable_events": round(chronic, 2),
            "acwr_ratio": acwr,
            "latest_quality_flagged_event_count": flagged,
            "latest_candidate_event_count": cand,
            "latest_quality_stress_pct": quality_stress_pct,
            "latest_crc_ok_coverage_pct": crc_cov_pct,
            "unavailable_inputs": [
                "hr_uwb_telemetry",
                "ml_stroke_classification",
                "overhead_share_pct",
                "intensity_distribution",
                "late_match_fade",
                "timing_drift",
            ],
            "note": "Computed from real imported session metrics only. Missing inputs shown as unavailable.",
        }),
        "unavailable_reason": None,
    }
    _store_injury_snapshot(conn, snap)
    return snap


def _store_injury_snapshot(conn, snap: dict) -> None:
    conn.execute(
        """
        INSERT INTO injury_risk_snapshots (
          id, player_id, computed_at, formula_version, status, risk_level,
          acwr_ratio, overhead_share_pct, high_intensity_pct, late_match_fade_pct,
          timing_drift_ms, primary_driver, recommended_action, recovery_hours,
          source_session_ids_json, input_summary_json, unavailable_reason
        ) VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)
        """,
        (
            snap["id"], snap["player_id"], snap["computed_at"], snap["formula_version"],
            snap["status"], snap.get("risk_level"), snap.get("acwr_ratio"),
            snap.get("overhead_share_pct"), snap.get("high_intensity_pct"),
            snap.get("late_match_fade_pct"), snap.get("timing_drift_ms"),
            snap.get("primary_driver"), snap.get("recommended_action"),
            snap.get("recovery_hours"), snap["source_session_ids_json"],
            snap["input_summary_json"], snap.get("unavailable_reason"),
        ),
    )
    conn.commit()


def _compute_nutrition_snapshot(conn, player_id: str) -> dict:
    player = row_to_dict(conn.execute("SELECT * FROM players WHERE id = ?", (player_id,)).fetchone())
    sessions = rows_to_dicts(
        conn.execute(
            """
            SELECT * FROM sessions WHERE player_id = ?
            ORDER BY COALESCE(started_at, imported_at) DESC, imported_at DESC
            """,
            (player_id,),
        ).fetchall()
    )
    now = utc_now_iso()
    source_ids = [s["id"] for s in sessions]
    base = {
        "id": new_id("nutri"),
        "player_id": player_id,
        "computed_at": now,
        "formula_version": "nutrition-v1-real-metrics-only",
        "source_session_ids_json": json_dumps(source_ids),
    }

    if not player:
        snap = {**base, "status": "unavailable", "unavailable_reason": "Player not found.",
                "input_summary_json": json_dumps({"reason": "player_not_found"})}
        _store_nutrition_snapshot(conn, snap)
        return snap

    weight = player.get("body_weight_kg")
    # duration from real session mono timestamps if present
    durations = []
    for s in sessions:
        d = s.get("duration_minutes")
        if d is not None:
            try:
                durations.append(float(d))
            except Exception:
                pass
    avg_duration = (sum(durations) / len(durations)) if durations else None

    missing = []
    if weight is None:
        missing.append("body_weight_kg")
    if avg_duration is None:
        missing.append("session_duration (no start/end mono ms in imported exports)")

    if missing:
        snap = {
            **base,
            "status": "unavailable",
            "pre_match_carbs_g": None,
            "intra_hydration_ml_per_hr": None,
            "intra_sodium_mg_per_hr": None,
            "post_match_protein_g": None,
            "post_match_carbs_g": None,
            "estimated_match_kcal": None,
            "sweat_loss_tier": None,
            "input_summary_json": json_dumps({
                "body_weight_kg": weight,
                "avg_duration_minutes": avg_duration,
                "sessions_considered": len(sessions),
                "missing_inputs": missing,
                "unavailable_inputs": ["hr_uwb_telemetry", "ml_intensity_model", "sweat_rate_measurement"],
            }),
            "unavailable_reason": "Missing real inputs: " + ", ".join(missing),
        }
        _store_nutrition_snapshot(conn, snap)
        return snap

    weight = max(35.0, min(180.0, float(weight)))
    duration_min = max(10.0, min(300.0, float(avg_duration)))
    duration_h = duration_min / 60.0

    # Conservative calculations based only on body weight + duration. No HR/UWB.
    pre_match_carbs_g = int(round(weight * (1.0 + min(0.4, duration_h * 0.2))))
    intra_hydration_ml_per_hr = 650  # conservative default; no sweat/HR data
    intra_sodium_mg_per_hr = 500    # conservative default
    post_match_protein_g = int(round(weight * 0.3))
    post_match_carbs_g = int(round(weight * 0.8))
    # rough MET estimate for racket sport moderate effort without HR: 6.5 MET
    # kcal/min = MET * 3.5 * weight_kg / 200
    estimated_match_kcal = int(round((6.5 * 3.5 * weight / 200.0) * duration_min / 10) * 10)
    sweat_loss_tier = "Moderate"  # unknown without telemetry

    snap = {
        **base,
        "status": "computed",
        "pre_match_carbs_g": pre_match_carbs_g,
        "intra_hydration_ml_per_hr": intra_hydration_ml_per_hr,
        "intra_sodium_mg_per_hr": intra_sodium_mg_per_hr,
        "post_match_protein_g": post_match_protein_g,
        "post_match_carbs_g": post_match_carbs_g,
        "estimated_match_kcal": estimated_match_kcal,
        "sweat_loss_tier": sweat_loss_tier,
        "input_summary_json": json_dumps({
            "body_weight_kg": weight,
            "avg_duration_minutes": round(duration_min, 2),
            "sessions_considered": len(sessions),
            "assumptions": [
                "No HR/UWB telemetry: used conservative fixed hydration/sodium defaults",
                "No sweat-rate measurement: sweat loss tier marked Moderate (default)",
                "Energy estimate uses moderate racket-sport MET (6.5) without HR intensity",
            ],
            "unavailable_inputs": ["hr_uwb_telemetry", "sweat_rate_measurement", "ml_intensity_model"],
            "note": "Computed from real body weight and real session duration only.",
        }),
        "unavailable_reason": None,
    }
    _store_nutrition_snapshot(conn, snap)
    return snap


def _store_nutrition_snapshot(conn, snap: dict) -> None:
    conn.execute(
        """
        INSERT INTO nutrition_targets (
          id, player_id, computed_at, formula_version, status,
          pre_match_carbs_g, intra_hydration_ml_per_hr, intra_sodium_mg_per_hr,
          post_match_protein_g, post_match_carbs_g, estimated_match_kcal, sweat_loss_tier,
          source_session_ids_json, input_summary_json, unavailable_reason
        ) VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)
        """,
        (
            snap["id"], snap["player_id"], snap["computed_at"], snap["formula_version"],
            snap["status"], snap.get("pre_match_carbs_g"), snap.get("intra_hydration_ml_per_hr"),
            snap.get("intra_sodium_mg_per_hr"), snap.get("post_match_protein_g"),
            snap.get("post_match_carbs_g"), snap.get("estimated_match_kcal"),
            snap.get("sweat_loss_tier"), snap["source_session_ids_json"],
            snap["input_summary_json"], snap.get("unavailable_reason"),
        ),
    )
    conn.commit()


def import_session_export_payload(conn, payload: dict, source_file: str | None = None, player_id: str | None = None) -> dict:
    """Import a real mobile export JSON. Supports session_report_summary-v1 payloads."""
    # Accept either the summary itself or a wrapper containing it.
    summary = payload
    if "session_report_summary" in payload and isinstance(payload["session_report_summary"], dict):
        summary = payload["session_report_summary"]
    # Sometimes bundle-like structure
    if "report" not in summary and "session" not in summary:
        raise ValueError("Unsupported export JSON: expected session_report_summary-v1 shape with 'session' and 'report'.")

    session = summary.get("session") or {}
    report = summary.get("report") or {}
    session_uuid = session.get("sessionUuid") or payload.get("sessionUuid")
    if not session_uuid:
        raise ValueError("Export missing session.sessionUuid")

    start_ms = session.get("startMonoMs")
    end_ms = session.get("endMonoMs")
    duration_minutes = None
    if start_ms is not None and end_ms is not None:
        try:
            duration_minutes = round((int(end_ms) - int(start_ms)) / 60000.0, 3)
        except Exception:
            duration_minutes = None

    # started_at: real export doesn't have wall clock; we store NULL (honest).
    started_at = session.get("wallClockAnchor") or session.get("startedAt") or None
    export_meta = summary.get("exportMetadata") or payload.get("exportMetadata")

    existing = conn.execute("SELECT id, player_id FROM sessions WHERE id = ?", (session_uuid,)).fetchone()
    # If caller specified player_id, use it; else keep existing; else NULL.
    resolved_player_id = player_id or (existing["player_id"] if existing else None)
    if resolved_player_id:
        exists = conn.execute("SELECT 1 FROM players WHERE id = ?", (resolved_player_id,)).fetchone()
        if not exists:
            # Do not violate FK; keep unassigned but make the issue explicit.
            raise ValueError(f"player_id '{resolved_player_id}' not found. Create the player first or omit --player-id.")

    conn.execute(
        """
        INSERT INTO sessions (
          id, player_id, source, source_file, sport, started_at, duration_minutes,
          session_integrity_status, sync_state, event_count, candidate_event_count,
          crc_ok_count, crc_failed_count, quality_flagged_event_count, usable_event_count,
          crc_ok_coverage, is_pending_validation, pending_validation_label,
          report_json, export_metadata_json, imported_at
        ) VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)
        ON CONFLICT(id) DO UPDATE SET
          player_id=COALESCE(excluded.player_id, sessions.player_id),
          source=excluded.source,
          source_file=excluded.source_file,
          sport=excluded.sport,
          started_at=excluded.started_at,
          duration_minutes=excluded.duration_minutes,
          session_integrity_status=excluded.session_integrity_status,
          sync_state=excluded.sync_state,
          event_count=excluded.event_count,
          candidate_event_count=excluded.candidate_event_count,
          crc_ok_count=excluded.crc_ok_count,
          crc_failed_count=excluded.crc_failed_count,
          quality_flagged_event_count=excluded.quality_flagged_event_count,
          usable_event_count=excluded.usable_event_count,
          crc_ok_coverage=excluded.crc_ok_coverage,
          is_pending_validation=excluded.is_pending_validation,
          pending_validation_label=excluded.pending_validation_label,
          report_json=excluded.report_json,
          export_metadata_json=excluded.export_metadata_json,
          imported_at=excluded.imported_at
        """,
        (
            session_uuid,
            resolved_player_id,
            "mobile_export_v1",
            source_file,
            session.get("sport"),
            started_at,
            duration_minutes,
            session.get("integrityStatus"),
            session.get("syncState"),
            _safe_int(session.get("eventCount")),
            _safe_int(report.get("candidateEventCount")),
            _safe_int(report.get("crcOkCount")),
            _safe_int(report.get("crcFailedCount")),
            _safe_int(report.get("qualityFlaggedEventCount")),
            _safe_int(report.get("usableEventCount")),
            _safe_float(report.get("crcOkCoverage")),
            1 if report.get("isPendingValidation") is True else (0 if report.get("isPendingValidation") is False else None),
            report.get("pendingValidationLabel"),
            json_dumps(summary),
            json_dumps(export_meta) if export_meta is not None else None,
            utc_now_iso(),
        ),
    )
    conn.commit()
    return row_to_dict(conn.execute("SELECT * FROM sessions WHERE id = ?", (session_uuid,)).fetchone())  # type: ignore[return-value]


def load_player_dashboard(conn, player_id: str) -> dict:
    player = row_to_dict(conn.execute("SELECT * FROM players WHERE id = ?", (player_id,)).fetchone())
    if not player:
        raise KeyError("player not found")
    groups = rows_to_dicts(conn.execute(
        """SELECT g.* FROM groups g JOIN group_members gm ON gm.group_id=g.id WHERE gm.player_id=? ORDER BY g.name""",
        (player_id,),
    ).fetchall())
    sessions = rows_to_dicts(conn.execute(
        """SELECT * FROM sessions WHERE player_id=? ORDER BY COALESCE(started_at, imported_at) DESC, imported_at DESC""",
        (player_id,),
    ).fetchall())
    feedback = rows_to_dicts(conn.execute(
        """SELECT * FROM coach_feedback WHERE player_id=? ORDER BY created_at DESC LIMIT 50""",
        (player_id,),
    ).fetchall())
    notes = rows_to_dicts(conn.execute(
        """SELECT * FROM player_notes WHERE player_id=? ORDER BY created_at DESC LIMIT 50""",
        (player_id,),
    ).fetchall())

    # Trends (real metrics only)
    trend_points = []
    for s in reversed(sessions):  # chronological
        trend_points.append({
            "session_id": s["id"],
            "started_at": s.get("started_at"),
            "imported_at": s.get("imported_at"),
            "usable_event_count": s.get("usable_event_count"),
            "candidate_event_count": s.get("candidate_event_count"),
            "crc_ok_coverage": s.get("crc_ok_coverage"),
            "quality_flagged_event_count": s.get("quality_flagged_event_count"),
            "duration_minutes": s.get("duration_minutes"),
        })

    def avg(key):
        vals = [float(s[key]) for s in sessions if s.get(key) is not None]
        return round(sum(vals) / len(vals), 3) if vals else None

    summary = {
        "session_count": len(sessions),
        "latest_session": sessions[0] if sessions else None,
        "avg_usable_event_count": avg("usable_event_count"),
        "avg_candidate_event_count": avg("candidate_event_count"),
        "avg_crc_ok_coverage": avg("crc_ok_coverage"),
        "avg_quality_flagged_event_count": avg("quality_flagged_event_count"),
        "avg_duration_minutes": avg("duration_minutes"),
        "trends": trend_points,
        "data_availability": {
            "hr_uwb_telemetry": False,
            "ml_stroke_classification": False,
            "timing_phase_model": False,
            "workload_model": False,
            "notes": "Only real imported session export metrics are shown. HR/UWB/ML/timing/workload models unavailable unless present in real exports.",
        },
    }

    injury = _compute_injury_snapshot(conn, player_id)
    nutrition = _compute_nutrition_snapshot(conn, player_id)

    # refetch latest stored snapshots (the ones we just inserted) are fine to return
    return {
        "player": player,
        "groups": groups,
        "sessions": sessions,
        "feedback": feedback,
        "notes": notes,
        "summary": summary,
        "injury_risk": injury,
        "nutrition": nutrition,
    }


class Handler(BaseHTTPRequestHandler):
    server_version = "CoachDashboard/0.1"

    def log_message(self, fmt, *args):  # quieter
        sys.stderr.write("%s - %s\n" % (self.address_string(), fmt % args))

    def _send_static(self, path: str) -> None:
        # map / -> index.html
        rel = path.lstrip("/")
        if rel == "":
            rel = "index.html"
        target = (STATIC_DIR / rel).resolve()
        if not str(target).startswith(str(STATIC_DIR.resolve())) or not target.is_file():
            self.send_error(HTTPStatus.NOT_FOUND, "Not found")
            return
        ctype, _ = mimetypes.guess_type(str(target))
        body = target.read_bytes()
        self.send_response(HTTPStatus.OK)
        self.send_header("Content-Type", ctype or "application/octet-stream")
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(body)

    def _route(self):
        parsed = urlparse(self.path)
        return parsed.path, parse_qs(parsed.query)

    def do_GET(self):  # noqa: N802
        path, qs = self._route()
        try:
            if path == "/api/health":
                return _json_response(self, 200, {"ok": True, "db": str(DEFAULT_DB)})
            if path == "/api/roster":
                return self._get_roster()
            if path == "/api/groups":
                return self._get_groups()
            if path == "/api/sessions":
                return self._get_sessions(qs)
            if path == "/api/feedback":
                return self._get_feedback(qs)
            if path == "/api/notes":
                return self._get_notes(qs)
            if path.startswith("/api/players/") and path.endswith("/dashboard"):
                player_id = path[len("/api/players/"):-len("/dashboard")]
                return self._get_player_dashboard(player_id)
            if path == "/api/players":
                return self._get_players()
            # static
            if path == "/" or not path.startswith("/api/"):
                return self._send_static(path)
            self.send_error(HTTPStatus.NOT_FOUND, "Not found")
        except KeyError as e:
            _json_response(self, 404, {"error": str(e)})
        except ValueError as e:
            _json_response(self, 400, {"error": str(e)})
        except Exception as e:
            _json_response(self, 500, {"error": str(e)})

    def do_POST(self):  # noqa: N802
        path, _ = self._route()
        try:
            body = _read_json(self)
            if path == "/api/players":
                return self._create_player(body)
            if path == "/api/groups":
                return self._create_group(body)
            if path.startswith("/api/groups/") and path.endswith("/members"):
                group_id = path[len("/api/groups/"):-len("/members")]
                return self._add_group_member(group_id, body)
            if path == "/api/feedback":
                return self._create_feedback(body)
            if path == "/api/notes":
                return self._create_note(body)
            if path == "/api/import-session":
                return self._import_session(body)
            self.send_error(HTTPStatus.NOT_FOUND, "Not found")
        except KeyError as e:
            _json_response(self, 404, {"error": str(e)})
        except ValueError as e:
            _json_response(self, 400, {"error": str(e)})
        except Exception as e:
            _json_response(self, 500, {"error": str(e)})

    def do_PUT(self):  # noqa: N802
        path, _ = self._route()
        try:
            body = _read_json(self)
            if path.startswith("/api/players/"):
                player_id = path[len("/api/players/"):]
                return self._update_player(player_id, body)
            self.send_error(HTTPStatus.NOT_FOUND, "Not found")
        except KeyError as e:
            _json_response(self, 404, {"error": str(e)})
        except ValueError as e:
            _json_response(self, 400, {"error": str(e)})
        except Exception as e:
            _json_response(self, 500, {"error": str(e)})

    def do_PATCH(self):  # noqa: N802
        path, _ = self._route()
        try:
            body = _read_json(self)
            if path.startswith("/api/feedback/"):
                fid = path[len("/api/feedback/"):]
                return self._patch_feedback(fid, body)
            self.send_error(HTTPStatus.NOT_FOUND, "Not found")
        except KeyError as e:
            _json_response(self, 404, {"error": str(e)})
        except ValueError as e:
            _json_response(self, 400, {"error": str(e)})
        except Exception as e:
            _json_response(self, 500, {"error": str(e)})

    def do_DELETE(self):  # noqa: N802
        path, _ = self._route()
        try:
            if "/members/" in path and path.startswith("/api/groups/"):
                # /api/groups/<gid>/members/<pid>
                rest = path[len("/api/groups/"):]
                group_id, _, player_id = rest.partition("/members/")
                if not group_id or not player_id:
                    raise ValueError("Invalid member path")
                return self._remove_group_member(group_id, player_id)
            self.send_error(HTTPStatus.NOT_FOUND, "Not found")
        except ValueError as e:
            _json_response(self, 400, {"error": str(e)})
        except Exception as e:
            _json_response(self, 500, {"error": str(e)})

    # --- handlers ---

    def _get_players(self):
        with connect(DEFAULT_DB) as conn:
            init_db(conn)
            players = rows_to_dicts(conn.execute("SELECT * FROM players ORDER BY display_name").fetchall())
        _json_response(self, 200, {"players": players})

    def _get_roster(self):
        with connect(DEFAULT_DB) as conn:
            init_db(conn)
            players = rows_to_dicts(conn.execute("SELECT * FROM players ORDER BY display_name").fetchall())
            out = []
            for p in players:
                groups = rows_to_dicts(conn.execute(
                    "SELECT g.* FROM groups g JOIN group_members gm ON gm.group_id=g.id WHERE gm.player_id=? ORDER BY g.name",
                    (p["id"],),
                ).fetchall())
                latest = row_to_dict(conn.execute(
                    """SELECT * FROM sessions WHERE player_id=? ORDER BY COALESCE(started_at, imported_at) DESC, imported_at DESC LIMIT 1""",
                    (p["id"],),
                ).fetchone())
                session_count = conn.execute("SELECT COUNT(*) c FROM sessions WHERE player_id=?", (p["id"],)).fetchone()["c"]
                out.append({**p, "groups": groups, "latest_session": latest, "session_count": session_count})
        _json_response(self, 200, {"roster": out})

    def _create_player(self, body):
        name = (body.get("display_name") or "").strip()
        if not name:
            raise ValueError("display_name is required")
        now = utc_now_iso()
        pid = body.get("id") or new_id("plr")
        with connect(DEFAULT_DB) as conn:
            init_db(conn)
            conn.execute(
                """INSERT INTO players (id,display_name,external_ref,age_range,gender,dominant_hand,primary_sport,body_weight_kg,injury_history_note,pro_enabled,created_at,updated_at)
                   VALUES (?,?,?,?,?,?,?,?,?,?,?,?)""",
                (
                    pid, name, body.get("external_ref"), body.get("age_range"), body.get("gender"),
                    body.get("dominant_hand"), body.get("primary_sport"), _safe_float(body.get("body_weight_kg")),
                    body.get("injury_history_note"), 1 if body.get("pro_enabled") else 0, now, now,
                ),
            )
            conn.commit()
            player = row_to_dict(conn.execute("SELECT * FROM players WHERE id=?", (pid,)).fetchone())
        _json_response(self, 201, {"player": player})

    def _update_player(self, player_id, body):
        with connect(DEFAULT_DB) as conn:
            init_db(conn)
            existing = row_to_dict(conn.execute("SELECT * FROM players WHERE id=?", (player_id,)).fetchone())
            if not existing:
                raise KeyError("player not found")
            fields = {
                "display_name": body.get("display_name", existing["display_name"]),
                "external_ref": body.get("external_ref", existing["external_ref"]),
                "age_range": body.get("age_range", existing["age_range"]),
                "gender": body.get("gender", existing["gender"]),
                "dominant_hand": body.get("dominant_hand", existing["dominant_hand"]),
                "primary_sport": body.get("primary_sport", existing["primary_sport"]),
                "body_weight_kg": _safe_float(body.get("body_weight_kg"), existing["body_weight_kg"]) if "body_weight_kg" in body else existing["body_weight_kg"],
                "injury_history_note": body.get("injury_history_note", existing["injury_history_note"]),
                "pro_enabled": (1 if body.get("pro_enabled") else 0) if "pro_enabled" in body else existing["pro_enabled"],
                "updated_at": utc_now_iso(),
            }
            conn.execute(
                """UPDATE players SET display_name=?,external_ref=?,age_range=?,gender=?,dominant_hand=?,primary_sport=?,body_weight_kg=?,injury_history_note=?,pro_enabled=?,updated_at=? WHERE id=?""",
                (fields["display_name"], fields["external_ref"], fields["age_range"], fields["gender"], fields["dominant_hand"], fields["primary_sport"], fields["body_weight_kg"], fields["injury_history_note"], fields["pro_enabled"], fields["updated_at"], player_id),
            )
            conn.commit()
            player = row_to_dict(conn.execute("SELECT * FROM players WHERE id=?", (player_id,)).fetchone())
        _json_response(self, 200, {"player": player})

    def _get_groups(self):
        with connect(DEFAULT_DB) as conn:
            init_db(conn)
            groups = rows_to_dicts(conn.execute("SELECT * FROM groups ORDER BY name").fetchall())
            out = []
            for g in groups:
                members = rows_to_dicts(conn.execute(
                    """SELECT p.*, gm.joined_at, gm.role FROM players p JOIN group_members gm ON gm.player_id=p.id WHERE gm.group_id=? ORDER BY p.display_name""",
                    (g["id"],),
                ).fetchall())
                out.append({**g, "members": members, "member_count": len(members)})
        _json_response(self, 200, {"groups": out})

    def _create_group(self, body):
        name = (body.get("name") or "").strip()
        if not name:
            raise ValueError("name is required")
        now = utc_now_iso()
        gid = body.get("id") or new_id("grp")
        with connect(DEFAULT_DB) as conn:
            init_db(conn)
            conn.execute(
                """INSERT INTO groups (id,coach_id,name,sport,focus,schedule,created_at,updated_at) VALUES (?,?,?,?,?,?,?,?)""",
                (gid, body.get("coach_id"), name, body.get("sport") or "mixed", body.get("focus"), body.get("schedule"), now, now),
            )
            conn.commit()
            group = row_to_dict(conn.execute("SELECT * FROM groups WHERE id=?", (gid,)).fetchone())
        _json_response(self, 201, {"group": group})

    def _add_group_member(self, group_id, body):
        player_id = body.get("player_id")
        if not player_id:
            raise ValueError("player_id is required")
        with connect(DEFAULT_DB) as conn:
            init_db(conn)
            if not conn.execute("SELECT 1 FROM groups WHERE id=?", (group_id,)).fetchone():
                raise KeyError("group not found")
            if not conn.execute("SELECT 1 FROM players WHERE id=?", (player_id,)).fetchone():
                raise KeyError("player not found")
            conn.execute(
                """INSERT OR IGNORE INTO group_members (group_id,player_id,role,joined_at) VALUES (?,?,?,?)""",
                (group_id, player_id, body.get("role") or "athlete", utc_now_iso()),
            )
            conn.commit()
        _json_response(self, 200, {"ok": True})

    def _remove_group_member(self, group_id, player_id):
        with connect(DEFAULT_DB) as conn:
            init_db(conn)
            conn.execute("DELETE FROM group_members WHERE group_id=? AND player_id=?", (group_id, player_id))
            conn.commit()
        _json_response(self, 200, {"ok": True})

    def _get_feedback(self, qs):
        player_id = (qs.get("player_id") or [None])[0]
        group_id = (qs.get("group_id") or [None])[0]
        with connect(DEFAULT_DB) as conn:
            init_db(conn)
            q = "SELECT * FROM coach_feedback WHERE 1=1"
            args = []
            if player_id:
                q += " AND player_id=?"
                args.append(player_id)
            if group_id:
                q += " AND group_id=?"
                args.append(group_id)
            q += " ORDER BY created_at DESC LIMIT 200"
            feedback = rows_to_dicts(conn.execute(q, args).fetchall())
        _json_response(self, 200, {"feedback": feedback})

    def _create_feedback(self, body):
        target_type = body.get("target_type")
        if target_type not in ("player", "group"):
            raise ValueError("target_type must be 'player' or 'group'")
        title = (body.get("title") or "").strip()
        message = (body.get("message") or "").strip()
        if not title or not message:
            raise ValueError("title and message are required")
        category = body.get("category") or "technique"
        priority = body.get("priority") or "routine"
        if category not in ("technique", "injury_prevention", "nutrition", "strategy"):
            raise ValueError("invalid category")
        if priority not in ("routine", "focus", "urgent"):
            raise ValueError("invalid priority")
        now = utc_now_iso()
        fid = body.get("id") or new_id("fb")
        with connect(DEFAULT_DB) as conn:
            init_db(conn)
            conn.execute(
                """INSERT INTO coach_feedback (id,coach_id,target_type,player_id,group_id,category,priority,title,message,action_protocol,status,created_at,updated_at)
                   VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?)""",
                (fid, body.get("coach_id"), target_type, body.get("player_id"), body.get("group_id"), category, priority, title, message, body.get("action_protocol"), body.get("status") or "active", now, now),
            )
            conn.commit()
            row = row_to_dict(conn.execute("SELECT * FROM coach_feedback WHERE id=?", (fid,)).fetchone())
        _json_response(self, 201, {"feedback": row})

    def _patch_feedback(self, fid, body):
        with connect(DEFAULT_DB) as conn:
            init_db(conn)
            existing = row_to_dict(conn.execute("SELECT * FROM coach_feedback WHERE id=?", (fid,)).fetchone())
            if not existing:
                raise KeyError("feedback not found")
            status = body.get("status", existing["status"])
            if status not in ("active", "completed"):
                raise ValueError("invalid status")
            conn.execute("UPDATE coach_feedback SET status=?, updated_at=? WHERE id=?", (status, utc_now_iso(), fid))
            conn.commit()
            row = row_to_dict(conn.execute("SELECT * FROM coach_feedback WHERE id=?", (fid,)).fetchone())
        _json_response(self, 200, {"feedback": row})

    def _get_notes(self, qs):
        player_id = (qs.get("player_id") or [None])[0]
        if not player_id:
            raise ValueError("player_id is required")
        with connect(DEFAULT_DB) as conn:
            init_db(conn)
            notes = rows_to_dicts(conn.execute("SELECT * FROM player_notes WHERE player_id=? ORDER BY created_at DESC LIMIT 200", (player_id,)).fetchall())
        _json_response(self, 200, {"notes": notes})

    def _create_note(self, body):
        player_id = body.get("player_id")
        note = (body.get("note") or "").strip()
        if not player_id or not note:
            raise ValueError("player_id and note are required")
        nid = new_id("note")
        now = utc_now_iso()
        with connect(DEFAULT_DB) as conn:
            init_db(conn)
            if not conn.execute("SELECT 1 FROM players WHERE id=?", (player_id,)).fetchone():
                raise KeyError("player not found")
            conn.execute("INSERT INTO player_notes (id,player_id,coach_id,note,created_at) VALUES (?,?,?,?,?)",
                         (nid, player_id, body.get("coach_id"), note, now))
            conn.commit()
            row = row_to_dict(conn.execute("SELECT * FROM player_notes WHERE id=?", (nid,)).fetchone())
        _json_response(self, 201, {"note": row})

    def _get_sessions(self, qs):
        player_id = (qs.get("player_id") or [None])[0]
        with connect(DEFAULT_DB) as conn:
            init_db(conn)
            if player_id:
                sessions = rows_to_dicts(conn.execute("SELECT * FROM sessions WHERE player_id=? ORDER BY COALESCE(started_at, imported_at) DESC", (player_id,)).fetchall())
            else:
                sessions = rows_to_dicts(conn.execute("SELECT * FROM sessions ORDER BY imported_at DESC LIMIT 500").fetchall())
        _json_response(self, 200, {"sessions": sessions})

    def _import_session(self, body):
        # body can be the export JSON directly or {payload:..., player_id:..., source_file:...}
        payload = body.get("payload") if isinstance(body.get("payload"), dict) else body
        player_id = body.get("player_id")
        source_file = body.get("source_file")
        with connect(DEFAULT_DB) as conn:
            init_db(conn)
            row = import_session_export_payload(conn, payload, source_file=source_file, player_id=player_id)
        _json_response(self, 200, {"session": row, "imported": True})

    def _get_player_dashboard(self, player_id):
        with connect(DEFAULT_DB) as conn:
            init_db(conn)
            data = load_player_dashboard(conn, player_id)
        _json_response(self, 200, data)


def run():
    port = int(os.environ.get("PORT", "8787"))
    db_path = Path(os.environ.get("COACH_DB_PATH", str(DEFAULT_DB)))
    with connect(db_path) as conn:
        init_db(conn)
    server = ThreadingHTTPServer(("127.0.0.1", port), Handler)
    print(f"Coach dashboard running at http://127.0.0.1:{port}")
    print(f"DB: {db_path}")
    print("No dummy seed data loaded. Create players/groups or import real session exports.")
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        server.server_close()


if __name__ == "__main__":
    run()
