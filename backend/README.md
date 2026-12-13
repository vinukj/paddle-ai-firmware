# Paddle Backend (v0)

Portable backend for the Paddle device data path. This service stores **real uploaded data only** (no dummy/synthetic domain records). It is designed so the mobile app / tooling can ingest verified session artifacts and event observations into a queryable store.

## What this is

- **DB:** SQLite (file-based, portable). Schema/migrations are written in plain SQL with Postgres-compatible naming/types where practical.
- **API:** small Python HTTP API using stdlib (`http.server` + `sqlite3`) — no external dependencies required.
- **Scope:** players, devices, racket calibrations, sessions, session summaries, candidate events, event feature metrics, feedback corrections, sync state/artifacts, and ingest idempotency.

## Run

From the repo root:

```bash
# run tests
python -m unittest discover -s backend/tests -v

# start server (default: 127.0.0.1:8000, db: backend/paddle_backend.db)
python backend/run.py

# or
cd backend && python -m app.server
```

Environment variables:

- `PADDLE_BACKEND_HOST` (default `127.0.0.1`)
- `PADDLE_BACKEND_PORT` (default `8000`)
- `PADDLE_BACKEND_DB` (default `backend/paddle_backend.db`)

## API contract (v0)

All requests/responses are JSON. Errors return:

```json
{"ok": false, "error": "bad_request|not_found|...", "details": {...}}
```

### Health

- `GET /health`
  - 200: `{"ok": true, "service": "paddle-backend", "db": "..."}`

### Players / Devices / Calibrations (upsert)

- `POST /v1/players` (or `PUT`)
  - body: `{"player_id": "...", "display_name"?: "...", "email"?: "...", "handedness"?: "...", "notes"?: "..."}`
  - 200: `{"ok": true, "player": {...}}`

- `POST /v1/devices`
  - body: `{"device_id": "...", "player_id"?: "...", "hardware_model"?: "...", "firmware_version"?: "...", "status"?: "...", "last_seen_at"?: "...", "metadata"?: {...}}`
  - 200: `{"ok": true, "device": {...}}`

- `POST /v1/calibrations`
  - body: `{"calibration_id": "...", "device_id"?: "...", "player_id"?: "...", "racket_profile"?: "...", "axis_map_id"?: 1, "calibration_status"?: "...", "calibrated_at"?: "...", "notes"?: "...", "metadata"?: {...}}`
  - 200: `{"ok": true, "calibration": {...}}`

Read endpoints:
- `GET /v1/players/{player_id}`
- `GET /v1/devices/{device_id}`
- `GET /v1/calibrations/{calibration_id}`

### Ingest session summary + events (idempotent)

- `POST /v1/ingest/session`
  - Required: `device_id`, `session_id`
  - Optional request-level idempotency key: header `X-Idempotency-Key` or body `idempotency_key`.
  - Body:

```json
{
  "device_id": "dev-001",
  "session_id": "sess-uuid-or-id",
  "player_id": "player-1",
  "calibration_id": "cal-1",
  "source": "ble_sync",
  "session": {
    "sport": "padel",
    "start_mono_ms": 1000,
    "end_mono_ms": 5000,
    "wall_clock_anchor": "2026-12-13T10:00:00Z",
    "firmware_version": "fw-0.1.0",
    "protocol_version": "v0",
    "schema_version": 0,
    "event_count": 2,
    "expected_bytes": 256,
    "digest": "...",
    "integrity_status": "verified",
    "overflow_incomplete_flags": [],
    "sensor_config": {},
    "quality_summary": {}
  },
  "summary": {
    "summary_version": "s0",
    "total_events": 2,
    "valid_events": 2,
    "invalid_events": 0,
    "session_duration_ms": 4000,
    "metrics": {"max_swing_speed": 12.3}
  },
  "events": [
    {
      "event_seq": 1,
      "t_start_ms": 1100,
      "duration_ms": 120,
      "schema_version": 0,
      "event_flags": 0,
      "quality_flags": 0,
      "crc_ok": true,
      "raw_bytes_b64": "...",
      "raw_bytes_len": 64,
      "decoded_features": {"peak_gyro_z": 420},
      "feature_metrics": [
        {
          "metric_name": "peak_gyro_z",
          "metric_value_num": 420,
          "unit": "dps",
          "evidence_class": "measured",
          "formula_or_model_version": "v0"
        }
      ]
    }
  ],
  "sync_state": {"state": "committed", "bytes_received": 256},
  "artifact": {"artifact_type": "raw_session_file", "path_or_blob_ref": "...", "byte_length": 256, "content_digest": "..."}
}
```

  - 200:

```json
{
  "ok": true,
  "device_id": "dev-001",
  "session_id": "sess-uuid-or-id",
  "events_received": 2,
  "events_inserted": 2,
  "events_updated": 0,
  "summary_stored": true,
  "session": {...},
  "summary": {...}
}
```

**Idempotency guarantees:**
- `candidate_events` primary key is `(device_id, session_id, event_seq)`. Re-ingesting the same event does not create duplicates (UPSERT by natural key).
- Session/summary are UPSERTed by `(device_id, session_id)`.
- Optional `X-Idempotency-Key` stores the response for `(scope, device_id, session_id, key)` and returns the cached response on repeat (`idempotent_replay: true`). Natural event-level idempotency is the primary correctness guarantee.

### List/get sessions and events

- `GET /v1/sessions?device_id=...&player_id=...&limit=100`
  - 200: `{"ok": true, "sessions": [...]}`

- `GET /v1/sessions/{device_id}/{session_id}`
  - 200: `{"ok": true, "session": {...}, "summary": {...}|null}`

- `GET /v1/sessions/{device_id}/{session_id}/events`
  - 200: `{"ok": true, "device_id": "...", "session_id": "...", "count": N, "events": [...]}` (ordered by `event_seq`)

### Feedback corrections

- `POST /v1/sessions/{device_id}/{session_id}/feedback`
  - body: `{"correction_type": "label_correction|false_positive|missed_event|quality_note|...", "event_seq"?: 1, "player_id"?: "...", "original_label"?: "...", "corrected_label"?: "...", "confidence"?: 0.9, "notes"?: "...", "metadata"?: {...}, "source"?: "user"}`
  - 201: `{"ok": true, "feedback": {...}}`

- `GET /v1/sessions/{device_id}/{session_id}/feedback`
  - 200: `{"ok": true, "feedback": [...]}`

### Sync state (optional)

- `POST /v1/sessions/{device_id}/{session_id}/sync-state`
  - body: `{"state": "discovered|transferring|transferred|verified|committed|deleted|failed", ...}`
  - 200: `{"ok": true, "sync_state": {...}}`

## Schema / portability notes

Schema source: `backend/app/schema.sql`. Runtime DB: SQLite (`sqlite3` stdlib).

Portability decisions (SQLite now, Postgres later):
- **IDs/UUIDs:** stored as `TEXT` (client/device-provided IDs like `device_session_uuid`). Postgres: can migrate to `UUID` where format is guaranteed.
- **Timestamps:** stored as ISO-8601 UTC `TEXT` (`...Z`). Postgres: `TIMESTAMPTZ`.
- **JSON:** stored as `TEXT` (`json.dumps`) for portability; SQLite JSON1 can query it. Postgres: `JSONB`.
- **Booleans:** `INTEGER` 0/1 (`crc_ok`). Postgres: `BOOLEAN`.
- **Numeric metrics:** `REAL` for measurements. Postgres: `DOUBLE PRECISION`/`NUMERIC` as needed.
- **No autoincrement domain IDs:** domain identity comes from real device/client IDs and natural keys.
- **Migrations:** simple SQL script applied via `executescript`; `schema_migrations` records applied versions. For production Postgres, replace with a migration tool but keep the same logical schema.
- **FKs:** enabled (`PRAGMA foreign_keys=ON`). Ingest ensures identity rows for referenced device/player/calibration IDs so real out-of-order uploads do not fail FK checks; only identity + timestamps are inserted (no dummy domain data).

## Data integrity / "real data only" rules

- The API stores only fields provided by the caller/device/app; missing fields remain `NULL`.
- No synthetic/dummy domain rows are generated.
- `candidate_events.raw_bytes_b64` is stored only when uploaded.
- Event-level dedupe/idempotency uses the real natural key `(device_id, session_id, event_seq)`.
- Feedback corrections are stored as user-provided records; they do not overwrite source event bytes.

## Tests

```bash
python -m unittest discover -s backend/tests -v
```

Covers: schema table creation, player/device/calibration upsert, idempotent session+event ingest (no duplicates on repeat), session/event listing, feedback correction storage, and a basic HTTP API smoke test.
