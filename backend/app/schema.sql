-- Paddle backend schema (v0, portable SQLite/Postgres-lite)
-- Portability notes:
-- - Use TEXT for UUID/IDs and ISO-8601 UTC timestamps (SQLite has no native timestamptz/uuid).
--   Postgres migration: TEXT -> UUID where appropriate, created_at/updated_at TEXT -> TIMESTAMPTZ.
-- - Use INTEGER for integer counts/seq/ms, REAL/DOUBLE PRECISION for numeric metrics.
-- - JSON payloads stored as TEXT (JSON1 in SQLite). Postgres migration: TEXT -> JSONB.
-- - Booleans stored as INTEGER 0/1 in SQLite. Postgres migration: INTEGER -> BOOLEAN.
-- - No AUTOINCREMENT; primary keys are real IDs from clients/devices or natural composite keys.
-- - All domain columns nullable unless the field is required for identity/idempotency.

PRAGMA foreign_keys = ON;

CREATE TABLE IF NOT EXISTS schema_migrations (
    version TEXT PRIMARY KEY,
    applied_at TEXT NOT NULL
);

CREATE TABLE IF NOT EXISTS players (
    player_id TEXT PRIMARY KEY,
    display_name TEXT,
    email TEXT,
    handedness TEXT,
    notes TEXT,
    created_at TEXT NOT NULL,
    updated_at TEXT NOT NULL
);

CREATE TABLE IF NOT EXISTS devices (
    device_id TEXT PRIMARY KEY,
    player_id TEXT REFERENCES players(player_id) ON DELETE SET NULL,
    hardware_model TEXT,
    firmware_version TEXT,
    status TEXT,
    last_seen_at TEXT,
    metadata_json TEXT,
    created_at TEXT NOT NULL,
    updated_at TEXT NOT NULL
);

CREATE TABLE IF NOT EXISTS racket_calibrations (
    calibration_id TEXT PRIMARY KEY,
    device_id TEXT REFERENCES devices(device_id) ON DELETE SET NULL,
    player_id TEXT REFERENCES players(player_id) ON DELETE SET NULL,
    racket_profile TEXT,
    axis_map_id INTEGER,
    calibration_status TEXT,
    calibrated_at TEXT,
    notes TEXT,
    metadata_json TEXT,
    created_at TEXT NOT NULL,
    updated_at TEXT NOT NULL
);

CREATE TABLE IF NOT EXISTS sessions (
    session_id TEXT NOT NULL, -- device_session_uuid
    device_id TEXT NOT NULL REFERENCES devices(device_id) ON DELETE CASCADE,
    player_id TEXT REFERENCES players(player_id) ON DELETE SET NULL,
    calibration_id TEXT REFERENCES racket_calibrations(calibration_id) ON DELETE SET NULL,
    sport TEXT,
    start_mono_ms INTEGER,
    end_mono_ms INTEGER,
    wall_clock_anchor TEXT,
    firmware_version TEXT,
    protocol_version TEXT,
    schema_version INTEGER,
    event_count INTEGER,
    expected_bytes INTEGER,
    digest TEXT,
    integrity_status TEXT,
    overflow_incomplete_flags_json TEXT,
    sensor_config_json TEXT,
    quality_summary_json TEXT,
    source TEXT, -- e.g. 'ble_sync','upload' (real reported source)
    created_at TEXT NOT NULL,
    updated_at TEXT NOT NULL,
    PRIMARY KEY (device_id, session_id)
);

CREATE TABLE IF NOT EXISTS session_summaries (
    device_id TEXT NOT NULL,
    session_id TEXT NOT NULL,
    player_id TEXT REFERENCES players(player_id) ON DELETE SET NULL,
    summary_version TEXT,
    total_events INTEGER,
    valid_events INTEGER,
    invalid_events INTEGER,
    session_duration_ms INTEGER,
    active_play_duration_ms INTEGER,
    avg_intensity REAL,
    peak_intensity REAL,
    metrics_json TEXT, -- real uploaded summary metrics payload (no invented values)
    computed_at TEXT,
    source TEXT,
    created_at TEXT NOT NULL,
    updated_at TEXT NOT NULL,
    PRIMARY KEY (device_id, session_id),
    FOREIGN KEY (device_id, session_id) REFERENCES sessions(device_id, session_id) ON DELETE CASCADE
);

CREATE TABLE IF NOT EXISTS candidate_events (
    device_id TEXT NOT NULL,
    session_id TEXT NOT NULL,
    event_seq INTEGER NOT NULL,
    schema_version INTEGER,
    t_start_ms INTEGER,
    duration_ms INTEGER,
    event_flags INTEGER,
    quality_flags INTEGER,
    crc_ok INTEGER, -- 0/1/null when unknown
    raw_bytes_b64 TEXT, -- optional; store only if uploaded
    raw_bytes_len INTEGER,
    decoded_features_json TEXT,
    source TEXT,
    created_at TEXT NOT NULL,
    updated_at TEXT NOT NULL,
    PRIMARY KEY (device_id, session_id, event_seq),
    FOREIGN KEY (device_id, session_id) REFERENCES sessions(device_id, session_id) ON DELETE CASCADE
);

CREATE TABLE IF NOT EXISTS event_feature_metrics (
    device_id TEXT NOT NULL,
    session_id TEXT NOT NULL,
    event_seq INTEGER NOT NULL,
    metric_name TEXT NOT NULL,
    metric_value_num REAL,
    metric_value_text TEXT,
    unit TEXT,
    evidence_class TEXT, -- measured/proxy/model when provided
    formula_or_model_version TEXT,
    source TEXT,
    created_at TEXT NOT NULL,
    updated_at TEXT NOT NULL,
    PRIMARY KEY (device_id, session_id, event_seq, metric_name),
    FOREIGN KEY (device_id, session_id, event_seq)
        REFERENCES candidate_events(device_id, session_id, event_seq) ON DELETE CASCADE
);

CREATE TABLE IF NOT EXISTS feedback_corrections (
    correction_id TEXT PRIMARY KEY,
    device_id TEXT NOT NULL,
    session_id TEXT NOT NULL,
    event_seq INTEGER, -- nullable for session-level feedback
    player_id TEXT REFERENCES players(player_id) ON DELETE SET NULL,
    correction_type TEXT NOT NULL, -- e.g. label_correction,false_positive,missed_event,quality_note
    original_label TEXT,
    corrected_label TEXT,
    confidence REAL,
    notes TEXT,
    metadata_json TEXT,
    source TEXT,
    created_at TEXT NOT NULL,
    updated_at TEXT NOT NULL,
    FOREIGN KEY (device_id, session_id) REFERENCES sessions(device_id, session_id) ON DELETE CASCADE
);

CREATE TABLE IF NOT EXISTS sync_artifacts (
    artifact_id TEXT PRIMARY KEY,
    device_id TEXT NOT NULL,
    session_id TEXT NOT NULL,
    artifact_type TEXT NOT NULL, -- e.g. raw_session_file,chunk_bitmap,manifest
    path_or_blob_ref TEXT,
    byte_length INTEGER,
    content_digest TEXT,
    chunk_bitmap TEXT,
    verified_at TEXT,
    committed_at TEXT,
    metadata_json TEXT,
    created_at TEXT NOT NULL,
    updated_at TEXT NOT NULL,
    FOREIGN KEY (device_id, session_id) REFERENCES sessions(device_id, session_id) ON DELETE CASCADE
);

CREATE TABLE IF NOT EXISTS sync_state (
    device_id TEXT NOT NULL,
    session_id TEXT NOT NULL,
    state TEXT NOT NULL, -- discovered/transferring/transferred/verified/committed/deleted/failed
    last_chunk_index INTEGER,
    next_expected_chunk INTEGER,
    bytes_received INTEGER,
    last_error TEXT,
    metadata_json TEXT,
    updated_at TEXT NOT NULL,
    created_at TEXT NOT NULL,
    PRIMARY KEY (device_id, session_id),
    FOREIGN KEY (device_id, session_id) REFERENCES sessions(device_id, session_id) ON DELETE CASCADE
);

CREATE TABLE IF NOT EXISTS api_ingest_idempotency (
    idempotency_scope TEXT NOT NULL, -- e.g. 'session_ingest'
    device_id TEXT NOT NULL,
    session_id TEXT NOT NULL,
    idempotency_key TEXT NOT NULL, -- caller-supplied key or derived natural key
    request_hash TEXT,
    response_status INTEGER,
    response_body_json TEXT,
    created_at TEXT NOT NULL,
    PRIMARY KEY (idempotency_scope, device_id, session_id, idempotency_key)
);

CREATE INDEX IF NOT EXISTS idx_devices_player_id ON devices(player_id);
CREATE INDEX IF NOT EXISTS idx_sessions_player_id ON sessions(player_id);
CREATE INDEX IF NOT EXISTS idx_sessions_device_start ON sessions(device_id, start_mono_ms);
CREATE INDEX IF NOT EXISTS idx_events_session_start ON candidate_events(device_id, session_id, t_start_ms);
CREATE INDEX IF NOT EXISTS idx_feedback_session ON feedback_corrections(device_id, session_id);
CREATE INDEX IF NOT EXISTS idx_sync_artifacts_session ON sync_artifacts(device_id, session_id);
