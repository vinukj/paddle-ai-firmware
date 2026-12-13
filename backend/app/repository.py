import sqlite3
import uuid
from typing import Any

from .db import json_dumps, row_to_dict, utc_now


def _now() -> str:
    return utc_now()


def upsert_player(conn: sqlite3.Connection, data: dict[str, Any]) -> dict[str, Any]:
    now = _now()
    player_id = data["player_id"]
    conn.execute(
        """
        INSERT INTO players (player_id, display_name, email, handedness, notes, created_at, updated_at)
        VALUES (?, ?, ?, ?, ?, ?, ?)
        ON CONFLICT(player_id) DO UPDATE SET
            display_name=COALESCE(excluded.display_name, players.display_name),
            email=COALESCE(excluded.email, players.email),
            handedness=COALESCE(excluded.handedness, players.handedness),
            notes=COALESCE(excluded.notes, players.notes),
            updated_at=excluded.updated_at
        """,
        (
            player_id,
            data.get("display_name"),
            data.get("email"),
            data.get("handedness"),
            data.get("notes"),
            now,
            now,
        ),
    )
    conn.commit()
    return get_player(conn, player_id)  # type: ignore[return-value]


def get_player(conn: sqlite3.Connection, player_id: str) -> dict[str, Any] | None:
    row = conn.execute("SELECT * FROM players WHERE player_id = ?", (player_id,)).fetchone()
    return row_to_dict(row)


def upsert_device(conn: sqlite3.Connection, data: dict[str, Any]) -> dict[str, Any]:
    now = _now()
    device_id = data["device_id"]
    conn.execute(
        """
        INSERT INTO devices (device_id, player_id, hardware_model, firmware_version, status, last_seen_at, metadata_json, created_at, updated_at)
        VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)
        ON CONFLICT(device_id) DO UPDATE SET
            player_id=COALESCE(excluded.player_id, devices.player_id),
            hardware_model=COALESCE(excluded.hardware_model, devices.hardware_model),
            firmware_version=COALESCE(excluded.firmware_version, devices.firmware_version),
            status=COALESCE(excluded.status, devices.status),
            last_seen_at=COALESCE(excluded.last_seen_at, devices.last_seen_at),
            metadata_json=COALESCE(excluded.metadata_json, devices.metadata_json),
            updated_at=excluded.updated_at
        """,
        (
            device_id,
            data.get("player_id"),
            data.get("hardware_model"),
            data.get("firmware_version"),
            data.get("status"),
            data.get("last_seen_at"),
            json_dumps(data.get("metadata")),
            now,
            now,
        ),
    )
    conn.commit()
    return get_device(conn, device_id)  # type: ignore[return-value]


def get_device(conn: sqlite3.Connection, device_id: str) -> dict[str, Any] | None:
    row = conn.execute("SELECT * FROM devices WHERE device_id = ?", (device_id,)).fetchone()
    return row_to_dict(row)


def upsert_calibration(conn: sqlite3.Connection, data: dict[str, Any]) -> dict[str, Any]:
    now = _now()
    calibration_id = data["calibration_id"]
    conn.execute(
        """
        INSERT INTO racket_calibrations (
            calibration_id, device_id, player_id, racket_profile, axis_map_id,
            calibration_status, calibrated_at, notes, metadata_json, created_at, updated_at
        ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
        ON CONFLICT(calibration_id) DO UPDATE SET
            device_id=COALESCE(excluded.device_id, racket_calibrations.device_id),
            player_id=COALESCE(excluded.player_id, racket_calibrations.player_id),
            racket_profile=COALESCE(excluded.racket_profile, racket_calibrations.racket_profile),
            axis_map_id=COALESCE(excluded.axis_map_id, racket_calibrations.axis_map_id),
            calibration_status=COALESCE(excluded.calibration_status, racket_calibrations.calibration_status),
            calibrated_at=COALESCE(excluded.calibrated_at, racket_calibrations.calibrated_at),
            notes=COALESCE(excluded.notes, racket_calibrations.notes),
            metadata_json=COALESCE(excluded.metadata_json, racket_calibrations.metadata_json),
            updated_at=excluded.updated_at
        """,
        (
            calibration_id,
            data.get("device_id"),
            data.get("player_id"),
            data.get("racket_profile"),
            data.get("axis_map_id"),
            data.get("calibration_status"),
            data.get("calibrated_at"),
            data.get("notes"),
            json_dumps(data.get("metadata")),
            now,
            now,
        ),
    )
    conn.commit()
    return get_calibration(conn, calibration_id)  # type: ignore[return-value]


def get_calibration(conn: sqlite3.Connection, calibration_id: str) -> dict[str, Any] | None:
    row = conn.execute("SELECT * FROM racket_calibrations WHERE calibration_id = ?", (calibration_id,)).fetchone()
    return row_to_dict(row)


def ensure_device(conn: sqlite3.Connection, device_id: str) -> None:
    # Minimal placeholder row so FK constraints allow real ingest before explicit device registration.
    # Only identity + timestamps are set; no dummy domain data.
    now = _now()
    conn.execute(
        """
        INSERT INTO devices (device_id, created_at, updated_at)
        VALUES (?, ?, ?)
        ON CONFLICT(device_id) DO NOTHING
        """,
        (device_id, now, now),
    )


def ensure_player(conn: sqlite3.Connection, player_id: str) -> None:
    # Identity-only placeholder when ingest references a real player_id before registration.
    now = _now()
    conn.execute(
        """
        INSERT INTO players (player_id, created_at, updated_at)
        VALUES (?, ?, ?)
        ON CONFLICT(player_id) DO NOTHING
        """,
        (player_id, now, now),
    )


def ensure_calibration(conn: sqlite3.Connection, calibration_id: str, device_id: str | None = None, player_id: str | None = None) -> None:
    # Identity-only placeholder when ingest references a real calibration_id before registration.
    now = _now()
    conn.execute(
        """
        INSERT INTO racket_calibrations (calibration_id, device_id, player_id, created_at, updated_at)
        VALUES (?, ?, ?, ?, ?)
        ON CONFLICT(calibration_id) DO NOTHING
        """,
        (calibration_id, device_id, player_id, now, now),
    )


def upsert_session(conn: sqlite3.Connection, data: dict[str, Any]) -> dict[str, Any]:
    now = _now()
    device_id = data["device_id"]
    session_id = data["session_id"]
    ensure_device(conn, device_id)
    conn.execute(
        """
        INSERT INTO sessions (
            session_id, device_id, player_id, calibration_id, sport,
            start_mono_ms, end_mono_ms, wall_clock_anchor,
            firmware_version, protocol_version, schema_version,
            event_count, expected_bytes, digest, integrity_status,
            overflow_incomplete_flags_json, sensor_config_json, quality_summary_json,
            source, created_at, updated_at
        ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
        ON CONFLICT(device_id, session_id) DO UPDATE SET
            player_id=COALESCE(excluded.player_id, sessions.player_id),
            calibration_id=COALESCE(excluded.calibration_id, sessions.calibration_id),
            sport=COALESCE(excluded.sport, sessions.sport),
            start_mono_ms=COALESCE(excluded.start_mono_ms, sessions.start_mono_ms),
            end_mono_ms=COALESCE(excluded.end_mono_ms, sessions.end_mono_ms),
            wall_clock_anchor=COALESCE(excluded.wall_clock_anchor, sessions.wall_clock_anchor),
            firmware_version=COALESCE(excluded.firmware_version, sessions.firmware_version),
            protocol_version=COALESCE(excluded.protocol_version, sessions.protocol_version),
            schema_version=COALESCE(excluded.schema_version, sessions.schema_version),
            event_count=COALESCE(excluded.event_count, sessions.event_count),
            expected_bytes=COALESCE(excluded.expected_bytes, sessions.expected_bytes),
            digest=COALESCE(excluded.digest, sessions.digest),
            integrity_status=COALESCE(excluded.integrity_status, sessions.integrity_status),
            overflow_incomplete_flags_json=COALESCE(excluded.overflow_incomplete_flags_json, sessions.overflow_incomplete_flags_json),
            sensor_config_json=COALESCE(excluded.sensor_config_json, sessions.sensor_config_json),
            quality_summary_json=COALESCE(excluded.quality_summary_json, sessions.quality_summary_json),
            source=COALESCE(excluded.source, sessions.source),
            updated_at=excluded.updated_at
        """,
        (
            session_id,
            device_id,
            data.get("player_id"),
            data.get("calibration_id"),
            data.get("sport"),
            data.get("start_mono_ms"),
            data.get("end_mono_ms"),
            data.get("wall_clock_anchor"),
            data.get("firmware_version"),
            data.get("protocol_version"),
            data.get("schema_version"),
            data.get("event_count"),
            data.get("expected_bytes"),
            data.get("digest"),
            data.get("integrity_status"),
            json_dumps(data.get("overflow_incomplete_flags")),
            json_dumps(data.get("sensor_config")),
            json_dumps(data.get("quality_summary")),
            data.get("source"),
            now,
            now,
        ),
    )
    conn.commit()
    return get_session(conn, device_id, session_id)  # type: ignore[return-value]


def get_session(conn: sqlite3.Connection, device_id: str, session_id: str) -> dict[str, Any] | None:
    row = conn.execute(
        "SELECT * FROM sessions WHERE device_id = ? AND session_id = ?",
        (device_id, session_id),
    ).fetchone()
    return row_to_dict(row)


def list_sessions(
    conn: sqlite3.Connection,
    device_id: str | None = None,
    player_id: str | None = None,
    limit: int = 100,
) -> list[dict[str, Any]]:
    clauses = []
    params: list[Any] = []
    if device_id:
        clauses.append("device_id = ?")
        params.append(device_id)
    if player_id:
        clauses.append("player_id = ?")
        params.append(player_id)
    where = ("WHERE " + " AND ".join(clauses)) if clauses else ""
    params.append(max(1, min(limit, 500)))
    rows = conn.execute(
        f"SELECT * FROM sessions {where} ORDER BY created_at DESC LIMIT ?",
        params,
    ).fetchall()
    return [row_to_dict(r) for r in rows]  # type: ignore[misc]


def upsert_session_summary(conn: sqlite3.Connection, data: dict[str, Any]) -> dict[str, Any]:
    now = _now()
    device_id = data["device_id"]
    session_id = data["session_id"]
    conn.execute(
        """
        INSERT INTO session_summaries (
            device_id, session_id, player_id, summary_version, total_events, valid_events,
            invalid_events, session_duration_ms, active_play_duration_ms, avg_intensity,
            peak_intensity, metrics_json, computed_at, source, created_at, updated_at
        ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
        ON CONFLICT(device_id, session_id) DO UPDATE SET
            player_id=COALESCE(excluded.player_id, session_summaries.player_id),
            summary_version=COALESCE(excluded.summary_version, session_summaries.summary_version),
            total_events=COALESCE(excluded.total_events, session_summaries.total_events),
            valid_events=COALESCE(excluded.valid_events, session_summaries.valid_events),
            invalid_events=COALESCE(excluded.invalid_events, session_summaries.invalid_events),
            session_duration_ms=COALESCE(excluded.session_duration_ms, session_summaries.session_duration_ms),
            active_play_duration_ms=COALESCE(excluded.active_play_duration_ms, session_summaries.active_play_duration_ms),
            avg_intensity=COALESCE(excluded.avg_intensity, session_summaries.avg_intensity),
            peak_intensity=COALESCE(excluded.peak_intensity, session_summaries.peak_intensity),
            metrics_json=COALESCE(excluded.metrics_json, session_summaries.metrics_json),
            computed_at=COALESCE(excluded.computed_at, session_summaries.computed_at),
            source=COALESCE(excluded.source, session_summaries.source),
            updated_at=excluded.updated_at
        """,
        (
            device_id,
            session_id,
            data.get("player_id"),
            data.get("summary_version"),
            data.get("total_events"),
            data.get("valid_events"),
            data.get("invalid_events"),
            data.get("session_duration_ms"),
            data.get("active_play_duration_ms"),
            data.get("avg_intensity"),
            data.get("peak_intensity"),
            json_dumps(data.get("metrics")),
            data.get("computed_at"),
            data.get("source"),
            now,
            now,
        ),
    )
    conn.commit()
    row = conn.execute(
        "SELECT * FROM session_summaries WHERE device_id = ? AND session_id = ?",
        (device_id, session_id),
    ).fetchone()
    return row_to_dict(row)  # type: ignore[return-value]


def get_session_summary(conn: sqlite3.Connection, device_id: str, session_id: str) -> dict[str, Any] | None:
    row = conn.execute(
        "SELECT * FROM session_summaries WHERE device_id = ? AND session_id = ?",
        (device_id, session_id),
    ).fetchone()
    return row_to_dict(row)


def upsert_candidate_event(conn: sqlite3.Connection, data: dict[str, Any]) -> dict[str, Any]:
    now = _now()
    device_id = data["device_id"]
    session_id = data["session_id"]
    event_seq = data["event_seq"]
    conn.execute(
        """
        INSERT INTO candidate_events (
            device_id, session_id, event_seq, schema_version, t_start_ms, duration_ms,
            event_flags, quality_flags, crc_ok, raw_bytes_b64, raw_bytes_len,
            decoded_features_json, source, created_at, updated_at
        ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
        ON CONFLICT(device_id, session_id, event_seq) DO UPDATE SET
            schema_version=COALESCE(excluded.schema_version, candidate_events.schema_version),
            t_start_ms=COALESCE(excluded.t_start_ms, candidate_events.t_start_ms),
            duration_ms=COALESCE(excluded.duration_ms, candidate_events.duration_ms),
            event_flags=COALESCE(excluded.event_flags, candidate_events.event_flags),
            quality_flags=COALESCE(excluded.quality_flags, candidate_events.quality_flags),
            crc_ok=COALESCE(excluded.crc_ok, candidate_events.crc_ok),
            raw_bytes_b64=COALESCE(excluded.raw_bytes_b64, candidate_events.raw_bytes_b64),
            raw_bytes_len=COALESCE(excluded.raw_bytes_len, candidate_events.raw_bytes_len),
            decoded_features_json=COALESCE(excluded.decoded_features_json, candidate_events.decoded_features_json),
            source=COALESCE(excluded.source, candidate_events.source),
            updated_at=excluded.updated_at
        """,
        (
            device_id,
            session_id,
            event_seq,
            data.get("schema_version"),
            data.get("t_start_ms"),
            data.get("duration_ms"),
            data.get("event_flags"),
            data.get("quality_flags"),
            data.get("crc_ok"),
            data.get("raw_bytes_b64"),
            data.get("raw_bytes_len"),
            json_dumps(data.get("decoded_features")),
            data.get("source"),
            now,
            now,
        ),
    )
    # Optional per-event feature metrics (normalized). Only store metrics provided.
    for m in data.get("feature_metrics") or []:
        upsert_event_feature_metric(conn, {
            "device_id": device_id,
            "session_id": session_id,
            "event_seq": event_seq,
            "metric_name": m["metric_name"],
            "metric_value_num": m.get("metric_value_num"),
            "metric_value_text": m.get("metric_value_text"),
            "unit": m.get("unit"),
            "evidence_class": m.get("evidence_class"),
            "formula_or_model_version": m.get("formula_or_model_version"),
            "source": m.get("source") or data.get("source"),
        }, commit=False)
    conn.commit()
    return get_event(conn, device_id, session_id, event_seq)  # type: ignore[return-value]


def upsert_event_feature_metric(conn: sqlite3.Connection, data: dict[str, Any], commit: bool = True) -> None:
    now = _now()
    conn.execute(
        """
        INSERT INTO event_feature_metrics (
            device_id, session_id, event_seq, metric_name, metric_value_num, metric_value_text,
            unit, evidence_class, formula_or_model_version, source, created_at, updated_at
        ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
        ON CONFLICT(device_id, session_id, event_seq, metric_name) DO UPDATE SET
            metric_value_num=COALESCE(excluded.metric_value_num, event_feature_metrics.metric_value_num),
            metric_value_text=COALESCE(excluded.metric_value_text, event_feature_metrics.metric_value_text),
            unit=COALESCE(excluded.unit, event_feature_metrics.unit),
            evidence_class=COALESCE(excluded.evidence_class, event_feature_metrics.evidence_class),
            formula_or_model_version=COALESCE(excluded.formula_or_model_version, event_feature_metrics.formula_or_model_version),
            source=COALESCE(excluded.source, event_feature_metrics.source),
            updated_at=excluded.updated_at
        """,
        (
            data["device_id"],
            data["session_id"],
            data["event_seq"],
            data["metric_name"],
            data.get("metric_value_num"),
            data.get("metric_value_text"),
            data.get("unit"),
            data.get("evidence_class"),
            data.get("formula_or_model_version"),
            data.get("source"),
            now,
            now,
        ),
    )
    if commit:
        conn.commit()


def get_event(conn: sqlite3.Connection, device_id: str, session_id: str, event_seq: int) -> dict[str, Any] | None:
    row = conn.execute(
        "SELECT * FROM candidate_events WHERE device_id = ? AND session_id = ? AND event_seq = ?",
        (device_id, session_id, event_seq),
    ).fetchone()
    if row is None:
        return None
    event = row_to_dict(row)
    metrics = conn.execute(
        """
        SELECT metric_name, metric_value_num, metric_value_text, unit, evidence_class, formula_or_model_version, source
        FROM event_feature_metrics
        WHERE device_id = ? AND session_id = ? AND event_seq = ?
        ORDER BY metric_name
        """,
        (device_id, session_id, event_seq),
    ).fetchall()
    event["feature_metrics"] = [row_to_dict(m) for m in metrics]
    return event


def list_events(conn: sqlite3.Connection, device_id: str, session_id: str) -> list[dict[str, Any]]:
    rows = conn.execute(
        """
        SELECT * FROM candidate_events
        WHERE device_id = ? AND session_id = ?
        ORDER BY event_seq ASC
        """,
        (device_id, session_id),
    ).fetchall()
    events = []
    for r in rows:
        ev = row_to_dict(r)
        metrics = conn.execute(
            """
            SELECT metric_name, metric_value_num, metric_value_text, unit, evidence_class, formula_or_model_version, source
            FROM event_feature_metrics
            WHERE device_id = ? AND session_id = ? AND event_seq = ?
            ORDER BY metric_name
            """,
            (device_id, session_id, ev["event_seq"]),
        ).fetchall()
        ev["feature_metrics"] = [row_to_dict(m) for m in metrics]
        events.append(ev)
    return events


def create_feedback_correction(conn: sqlite3.Connection, data: dict[str, Any]) -> dict[str, Any]:
    now = _now()
    correction_id = data.get("correction_id") or str(uuid.uuid4())
    if data.get("player_id"):
        ensure_player(conn, data["player_id"])
    conn.execute(
        """
        INSERT INTO feedback_corrections (
            correction_id, device_id, session_id, event_seq, player_id, correction_type,
            original_label, corrected_label, confidence, notes, metadata_json, source,
            created_at, updated_at
        ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
        """,
        (
            correction_id,
            data["device_id"],
            data["session_id"],
            data.get("event_seq"),
            data.get("player_id"),
            data["correction_type"],
            data.get("original_label"),
            data.get("corrected_label"),
            data.get("confidence"),
            data.get("notes"),
            json_dumps(data.get("metadata")),
            data.get("source"),
            now,
            now,
        ),
    )
    conn.commit()
    row = conn.execute("SELECT * FROM feedback_corrections WHERE correction_id = ?", (correction_id,)).fetchone()
    return row_to_dict(row)  # type: ignore[return-value]


def list_feedback_corrections(conn: sqlite3.Connection, device_id: str, session_id: str) -> list[dict[str, Any]]:
    rows = conn.execute(
        """
        SELECT * FROM feedback_corrections
        WHERE device_id = ? AND session_id = ?
        ORDER BY created_at DESC
        """,
        (device_id, session_id),
    ).fetchall()
    return [row_to_dict(r) for r in rows]  # type: ignore[misc]


def upsert_sync_state(conn: sqlite3.Connection, data: dict[str, Any]) -> dict[str, Any]:
    now = _now()
    conn.execute(
        """
        INSERT INTO sync_state (
            device_id, session_id, state, last_chunk_index, next_expected_chunk,
            bytes_received, last_error, metadata_json, updated_at, created_at
        ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
        ON CONFLICT(device_id, session_id) DO UPDATE SET
            state=excluded.state,
            last_chunk_index=COALESCE(excluded.last_chunk_index, sync_state.last_chunk_index),
            next_expected_chunk=COALESCE(excluded.next_expected_chunk, sync_state.next_expected_chunk),
            bytes_received=COALESCE(excluded.bytes_received, sync_state.bytes_received),
            last_error=excluded.last_error,
            metadata_json=COALESCE(excluded.metadata_json, sync_state.metadata_json),
            updated_at=excluded.updated_at
        """,
        (
            data["device_id"],
            data["session_id"],
            data["state"],
            data.get("last_chunk_index"),
            data.get("next_expected_chunk"),
            data.get("bytes_received"),
            data.get("last_error"),
            json_dumps(data.get("metadata")),
            now,
            now,
        ),
    )
    conn.commit()
    row = conn.execute(
        "SELECT * FROM sync_state WHERE device_id = ? AND session_id = ?",
        (data["device_id"], data["session_id"]),
    ).fetchone()
    return row_to_dict(row)  # type: ignore[return-value]


def upsert_sync_artifact(conn: sqlite3.Connection, data: dict[str, Any]) -> dict[str, Any]:
    now = _now()
    artifact_id = data.get("artifact_id") or str(uuid.uuid4())
    conn.execute(
        """
        INSERT INTO sync_artifacts (
            artifact_id, device_id, session_id, artifact_type, path_or_blob_ref,
            byte_length, content_digest, chunk_bitmap, verified_at, committed_at,
            metadata_json, created_at, updated_at
        ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
        ON CONFLICT(artifact_id) DO UPDATE SET
            artifact_type=excluded.artifact_type,
            path_or_blob_ref=COALESCE(excluded.path_or_blob_ref, sync_artifacts.path_or_blob_ref),
            byte_length=COALESCE(excluded.byte_length, sync_artifacts.byte_length),
            content_digest=COALESCE(excluded.content_digest, sync_artifacts.content_digest),
            chunk_bitmap=COALESCE(excluded.chunk_bitmap, sync_artifacts.chunk_bitmap),
            verified_at=COALESCE(excluded.verified_at, sync_artifacts.verified_at),
            committed_at=COALESCE(excluded.committed_at, sync_artifacts.committed_at),
            metadata_json=COALESCE(excluded.metadata_json, sync_artifacts.metadata_json),
            updated_at=excluded.updated_at
        """,
        (
            artifact_id,
            data["device_id"],
            data["session_id"],
            data["artifact_type"],
            data.get("path_or_blob_ref"),
            data.get("byte_length"),
            data.get("content_digest"),
            data.get("chunk_bitmap"),
            data.get("verified_at"),
            data.get("committed_at"),
            json_dumps(data.get("metadata")),
            now,
            now,
        ),
    )
    conn.commit()
    row = conn.execute("SELECT * FROM sync_artifacts WHERE artifact_id = ?", (artifact_id,)).fetchone()
    return row_to_dict(row)  # type: ignore[return-value]


def get_ingest_idempotency(conn: sqlite3.Connection, scope: str, device_id: str, session_id: str, key: str) -> dict[str, Any] | None:
    row = conn.execute(
        """
        SELECT * FROM api_ingest_idempotency
        WHERE idempotency_scope = ? AND device_id = ? AND session_id = ? AND idempotency_key = ?
        """,
        (scope, device_id, session_id, key),
    ).fetchone()
    return row_to_dict(row)


def store_ingest_idempotency(conn: sqlite3.Connection, scope: str, device_id: str, session_id: str, key: str, request_hash: str | None, status: int, body: dict[str, Any]) -> None:
    conn.execute(
        """
        INSERT OR REPLACE INTO api_ingest_idempotency
            (idempotency_scope, device_id, session_id, idempotency_key, request_hash, response_status, response_body_json, created_at)
        VALUES (?, ?, ?, ?, ?, ?, ?, ?)
        """,
        (scope, device_id, session_id, key, request_hash, status, json_dumps(body), _now()),
    )
    conn.commit()


def ingest_session_bundle(conn: sqlite3.Connection, payload: dict[str, Any]) -> dict[str, Any]:
    """
    Idempotent ingest of a session summary + events.
    Idempotency: candidate_events PK is (device_id, session_id, event_seq).
    Repeating the same event does not create duplicates (upsert).
    Optional request-level idempotency key is handled by caller via api_ingest_idempotency.
    """
    device_id = payload["device_id"]
    session_id = payload["session_id"]
    now = _now()
    events = payload.get("events") or []
    summary = payload.get("summary")
    session_meta = payload.get("session") or {}

    # Normalize session metadata: top-level keys act as fallbacks.
    session_data = {
        "device_id": device_id,
        "session_id": session_id,
        "player_id": payload.get("player_id") or session_meta.get("player_id"),
        "calibration_id": payload.get("calibration_id") or session_meta.get("calibration_id"),
        "sport": payload.get("sport") or session_meta.get("sport"),
        "start_mono_ms": session_meta.get("start_mono_ms", payload.get("start_mono_ms")),
        "end_mono_ms": session_meta.get("end_mono_ms", payload.get("end_mono_ms")),
        "wall_clock_anchor": session_meta.get("wall_clock_anchor", payload.get("wall_clock_anchor")),
        "firmware_version": session_meta.get("firmware_version", payload.get("firmware_version")),
        "protocol_version": session_meta.get("protocol_version", payload.get("protocol_version")),
        "schema_version": session_meta.get("schema_version", payload.get("schema_version")),
        "event_count": session_meta.get("event_count", payload.get("event_count", len(events) if events else None)),
        "expected_bytes": session_meta.get("expected_bytes", payload.get("expected_bytes")),
        "digest": session_meta.get("digest", payload.get("digest")),
        "integrity_status": session_meta.get("integrity_status", payload.get("integrity_status")),
        "overflow_incomplete_flags": session_meta.get("overflow_incomplete_flags", payload.get("overflow_incomplete_flags")),
        "sensor_config": session_meta.get("sensor_config", payload.get("sensor_config")),
        "quality_summary": session_meta.get("quality_summary", payload.get("quality_summary")),
        "source": payload.get("source") or session_meta.get("source"),
    }

    try:
        conn.execute("BEGIN")
        # Ensure referenced identity rows exist (identity only; no dummy domain data).
        conn.execute(
            "INSERT INTO devices (device_id, created_at, updated_at) VALUES (?, ?, ?) ON CONFLICT(device_id) DO NOTHING",
            (device_id, now, now),
        )
        if session_data.get("player_id"):
            conn.execute(
                "INSERT INTO players (player_id, created_at, updated_at) VALUES (?, ?, ?) ON CONFLICT(player_id) DO NOTHING",
                (session_data["player_id"], now, now),
            )
        if session_data.get("calibration_id"):
            conn.execute(
                "INSERT INTO racket_calibrations (calibration_id, device_id, player_id, created_at, updated_at) VALUES (?, ?, ?, ?, ?) ON CONFLICT(calibration_id) DO NOTHING",
                (session_data["calibration_id"], device_id, session_data.get("player_id"), now, now),
            )
        # Upsert session
        conn.execute(
            """
            INSERT INTO sessions (
                session_id, device_id, player_id, calibration_id, sport,
                start_mono_ms, end_mono_ms, wall_clock_anchor,
                firmware_version, protocol_version, schema_version,
                event_count, expected_bytes, digest, integrity_status,
                overflow_incomplete_flags_json, sensor_config_json, quality_summary_json,
                source, created_at, updated_at
            ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
            ON CONFLICT(device_id, session_id) DO UPDATE SET
                player_id=COALESCE(excluded.player_id, sessions.player_id),
                calibration_id=COALESCE(excluded.calibration_id, sessions.calibration_id),
                sport=COALESCE(excluded.sport, sessions.sport),
                start_mono_ms=COALESCE(excluded.start_mono_ms, sessions.start_mono_ms),
                end_mono_ms=COALESCE(excluded.end_mono_ms, sessions.end_mono_ms),
                wall_clock_anchor=COALESCE(excluded.wall_clock_anchor, sessions.wall_clock_anchor),
                firmware_version=COALESCE(excluded.firmware_version, sessions.firmware_version),
                protocol_version=COALESCE(excluded.protocol_version, sessions.protocol_version),
                schema_version=COALESCE(excluded.schema_version, sessions.schema_version),
                event_count=COALESCE(excluded.event_count, sessions.event_count),
                expected_bytes=COALESCE(excluded.expected_bytes, sessions.expected_bytes),
                digest=COALESCE(excluded.digest, sessions.digest),
                integrity_status=COALESCE(excluded.integrity_status, sessions.integrity_status),
                overflow_incomplete_flags_json=COALESCE(excluded.overflow_incomplete_flags_json, sessions.overflow_incomplete_flags_json),
                sensor_config_json=COALESCE(excluded.sensor_config_json, sessions.sensor_config_json),
                quality_summary_json=COALESCE(excluded.quality_summary_json, sessions.quality_summary_json),
                source=COALESCE(excluded.source, sessions.source),
                updated_at=excluded.updated_at
            """,
            (
                session_id, device_id,
                session_data["player_id"], session_data["calibration_id"], session_data["sport"],
                session_data["start_mono_ms"], session_data["end_mono_ms"], session_data["wall_clock_anchor"],
                session_data["firmware_version"], session_data["protocol_version"], session_data["schema_version"],
                session_data["event_count"], session_data["expected_bytes"], session_data["digest"], session_data["integrity_status"],
                json_dumps(session_data["overflow_incomplete_flags"]), json_dumps(session_data["sensor_config"]), json_dumps(session_data["quality_summary"]),
                session_data["source"], now, now,
            ),
        )

        if summary is not None:
            summary_player_id = summary.get("player_id", session_data["player_id"])
            if summary_player_id and summary_player_id != session_data.get("player_id"):
                conn.execute(
                    "INSERT INTO players (player_id, created_at, updated_at) VALUES (?, ?, ?) ON CONFLICT(player_id) DO NOTHING",
                    (summary_player_id, now, now),
                )
            conn.execute(
                """
                INSERT INTO session_summaries (
                    device_id, session_id, player_id, summary_version, total_events, valid_events,
                    invalid_events, session_duration_ms, active_play_duration_ms, avg_intensity,
                    peak_intensity, metrics_json, computed_at, source, created_at, updated_at
                ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
                ON CONFLICT(device_id, session_id) DO UPDATE SET
                    player_id=COALESCE(excluded.player_id, session_summaries.player_id),
                    summary_version=COALESCE(excluded.summary_version, session_summaries.summary_version),
                    total_events=COALESCE(excluded.total_events, session_summaries.total_events),
                    valid_events=COALESCE(excluded.valid_events, session_summaries.valid_events),
                    invalid_events=COALESCE(excluded.invalid_events, session_summaries.invalid_events),
                    session_duration_ms=COALESCE(excluded.session_duration_ms, session_summaries.session_duration_ms),
                    active_play_duration_ms=COALESCE(excluded.active_play_duration_ms, session_summaries.active_play_duration_ms),
                    avg_intensity=COALESCE(excluded.avg_intensity, session_summaries.avg_intensity),
                    peak_intensity=COALESCE(excluded.peak_intensity, session_summaries.peak_intensity),
                    metrics_json=COALESCE(excluded.metrics_json, session_summaries.metrics_json),
                    computed_at=COALESCE(excluded.computed_at, session_summaries.computed_at),
                    source=COALESCE(excluded.source, session_summaries.source),
                    updated_at=excluded.updated_at
                """,
                (
                    device_id, session_id,
                    summary.get("player_id", session_data["player_id"]),
                    summary.get("summary_version"),
                    summary.get("total_events"),
                    summary.get("valid_events"),
                    summary.get("invalid_events"),
                    summary.get("session_duration_ms"),
                    summary.get("active_play_duration_ms"),
                    summary.get("avg_intensity"),
                    summary.get("peak_intensity"),
                    json_dumps(summary.get("metrics")),
                    summary.get("computed_at"),
                    summary.get("source", session_data["source"]),
                    now, now,
                ),
            )

        events_inserted = 0
        events_updated = 0
        for ev in events:
            event_seq = ev["event_seq"]
            existing = conn.execute(
                "SELECT 1 FROM candidate_events WHERE device_id=? AND session_id=? AND event_seq=?",
                (device_id, session_id, event_seq),
            ).fetchone()
            conn.execute(
                """
                INSERT INTO candidate_events (
                    device_id, session_id, event_seq, schema_version, t_start_ms, duration_ms,
                    event_flags, quality_flags, crc_ok, raw_bytes_b64, raw_bytes_len,
                    decoded_features_json, source, created_at, updated_at
                ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
                ON CONFLICT(device_id, session_id, event_seq) DO UPDATE SET
                    schema_version=COALESCE(excluded.schema_version, candidate_events.schema_version),
                    t_start_ms=COALESCE(excluded.t_start_ms, candidate_events.t_start_ms),
                    duration_ms=COALESCE(excluded.duration_ms, candidate_events.duration_ms),
                    event_flags=COALESCE(excluded.event_flags, candidate_events.event_flags),
                    quality_flags=COALESCE(excluded.quality_flags, candidate_events.quality_flags),
                    crc_ok=COALESCE(excluded.crc_ok, candidate_events.crc_ok),
                    raw_bytes_b64=COALESCE(excluded.raw_bytes_b64, candidate_events.raw_bytes_b64),
                    raw_bytes_len=COALESCE(excluded.raw_bytes_len, candidate_events.raw_bytes_len),
                    decoded_features_json=COALESCE(excluded.decoded_features_json, candidate_events.decoded_features_json),
                    source=COALESCE(excluded.source, candidate_events.source),
                    updated_at=excluded.updated_at
                """,
                (
                    device_id, session_id, event_seq,
                    ev.get("schema_version"),
                    ev.get("t_start_ms"),
                    ev.get("duration_ms"),
                    ev.get("event_flags"),
                    ev.get("quality_flags"),
                    ev.get("crc_ok"),
                    ev.get("raw_bytes_b64"),
                    ev.get("raw_bytes_len"),
                    json_dumps(ev.get("decoded_features")),
                    ev.get("source", session_data["source"]),
                    now, now,
                ),
            )
            if existing:
                events_updated += 1
            else:
                events_inserted += 1

            for m in ev.get("feature_metrics") or []:
                conn.execute(
                    """
                    INSERT INTO event_feature_metrics (
                        device_id, session_id, event_seq, metric_name, metric_value_num, metric_value_text,
                        unit, evidence_class, formula_or_model_version, source, created_at, updated_at
                    ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
                    ON CONFLICT(device_id, session_id, event_seq, metric_name) DO UPDATE SET
                        metric_value_num=COALESCE(excluded.metric_value_num, event_feature_metrics.metric_value_num),
                        metric_value_text=COALESCE(excluded.metric_value_text, event_feature_metrics.metric_value_text),
                        unit=COALESCE(excluded.unit, event_feature_metrics.unit),
                        evidence_class=COALESCE(excluded.evidence_class, event_feature_metrics.evidence_class),
                        formula_or_model_version=COALESCE(excluded.formula_or_model_version, event_feature_metrics.formula_or_model_version),
                        source=COALESCE(excluded.source, event_feature_metrics.source),
                        updated_at=excluded.updated_at
                    """,
                    (
                        device_id, session_id, event_seq,
                        m["metric_name"],
                        m.get("metric_value_num"),
                        m.get("metric_value_text"),
                        m.get("unit"),
                        m.get("evidence_class"),
                        m.get("formula_or_model_version"),
                        m.get("source", ev.get("source", session_data["source"])),
                        now, now,
                    ),
                )

        # Optional sync state / artifact from ingest payload (real reported state only).
        if payload.get("sync_state"):
            ss = payload["sync_state"]
            conn.execute(
                """
                INSERT INTO sync_state (
                    device_id, session_id, state, last_chunk_index, next_expected_chunk,
                    bytes_received, last_error, metadata_json, updated_at, created_at
                ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
                ON CONFLICT(device_id, session_id) DO UPDATE SET
                    state=excluded.state,
                    last_chunk_index=COALESCE(excluded.last_chunk_index, sync_state.last_chunk_index),
                    next_expected_chunk=COALESCE(excluded.next_expected_chunk, sync_state.next_expected_chunk),
                    bytes_received=COALESCE(excluded.bytes_received, sync_state.bytes_received),
                    last_error=excluded.last_error,
                    metadata_json=COALESCE(excluded.metadata_json, sync_state.metadata_json),
                    updated_at=excluded.updated_at
                """,
                (
                    device_id, session_id,
                    ss["state"],
                    ss.get("last_chunk_index"),
                    ss.get("next_expected_chunk"),
                    ss.get("bytes_received"),
                    ss.get("last_error"),
                    json_dumps(ss.get("metadata")),
                    now, now,
                ),
            )
        if payload.get("artifact"):
            art = payload["artifact"]
            artifact_id = art.get("artifact_id") or str(uuid.uuid4())
            conn.execute(
                """
                INSERT INTO sync_artifacts (
                    artifact_id, device_id, session_id, artifact_type, path_or_blob_ref,
                    byte_length, content_digest, chunk_bitmap, verified_at, committed_at,
                    metadata_json, created_at, updated_at
                ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
                ON CONFLICT(artifact_id) DO UPDATE SET
                    artifact_type=excluded.artifact_type,
                    path_or_blob_ref=COALESCE(excluded.path_or_blob_ref, sync_artifacts.path_or_blob_ref),
                    byte_length=COALESCE(excluded.byte_length, sync_artifacts.byte_length),
                    content_digest=COALESCE(excluded.content_digest, sync_artifacts.content_digest),
                    chunk_bitmap=COALESCE(excluded.chunk_bitmap, sync_artifacts.chunk_bitmap),
                    verified_at=COALESCE(excluded.verified_at, sync_artifacts.verified_at),
                    committed_at=COALESCE(excluded.committed_at, sync_artifacts.committed_at),
                    metadata_json=COALESCE(excluded.metadata_json, sync_artifacts.metadata_json),
                    updated_at=excluded.updated_at
                """,
                (
                    artifact_id, device_id, session_id,
                    art["artifact_type"],
                    art.get("path_or_blob_ref"),
                    art.get("byte_length"),
                    art.get("content_digest"),
                    art.get("chunk_bitmap"),
                    art.get("verified_at"),
                    art.get("committed_at"),
                    json_dumps(art.get("metadata")),
                    now, now,
                ),
            )

        conn.commit()
    except Exception:
        conn.rollback()
        raise

    session_row = get_session(conn, device_id, session_id)
    summary_row = get_session_summary(conn, device_id, session_id)
    return {
        "ok": True,
        "device_id": device_id,
        "session_id": session_id,
        "events_received": len(events),
        "events_inserted": events_inserted,
        "events_updated": events_updated,
        "summary_stored": summary_row is not None,
        "session": session_row,
        "summary": summary_row,
    }
