# Drift/SQLite Persistence Design Notes (MVP)

Status: **design stub only**. No Drift/SQLite packages are added in this MVP.
This document captures the intended local persistence shape so the current
in-memory repositories can be replaced by a transactional Drift/SQLite
implementation after the DB spike.

## Goals

- Preserve **raw sync artifacts / verified bytes** as the source of truth.
- Keep **committed session metadata** and **decoded candidate events** queryable.
- Support idempotent sync resume, dedupe, and recomputable analysis.
- Make commit boundaries explicit: durable local commit before device ACK/delete.

## Non-goals (now)

- No new packages (`drift`, `sqlite3_flutter_libs`, etc.) yet.
- No migrations executed at runtime yet.
- No background isolate/database tuning yet.
- No ML/model persistence.

## Repository boundaries (keep)

- `SessionRepository` - committed session metadata + decoded candidate events.
- `SyncArtifactRepository` - immutable raw sync artifact refs/digests.
- `SessionSyncOrchestrator` - owns sync flow; persistence remains behind repos.

UI reads through repositories/report builders. UI must not issue raw SQL.

## Suggested Drift/SQLite table sketch

> SQL below is a design sketch, not an executed migration. Final schema should
> be validated during the DB spike and frozen with migration tests.

### `sessions`

Stores committed session metadata. One row per `session_uuid`.

```sql
CREATE TABLE sessions (
  session_uuid TEXT NOT NULL PRIMARY KEY,
  device_id TEXT NOT NULL,
  player_id TEXT NOT NULL,
  setup_id TEXT NOT NULL,
  sport TEXT NOT NULL,
  start_mono_ms INTEGER NOT NULL,
  end_mono_ms INTEGER,
  wall_clock_anchor_ms INTEGER,
  firmware_version TEXT NOT NULL,
  protocol_version TEXT NOT NULL,
  schema_version INTEGER NOT NULL,
  event_count INTEGER NOT NULL,
  expected_bytes INTEGER NOT NULL,
  digest TEXT NOT NULL,
  integrity_status TEXT NOT NULL,
  sync_state TEXT NOT NULL,
  overflow_incomplete_flags_json TEXT NOT NULL DEFAULT '[]',
  sensor_config_json TEXT NOT NULL DEFAULT '{}',
  quality_summary_json TEXT NOT NULL DEFAULT '{}',
  created_at_ms INTEGER NOT NULL,
  updated_at_ms INTEGER NOT NULL
);

CREATE INDEX idx_sessions_device_start
  ON sessions(device_id, start_mono_ms DESC);
CREATE INDEX idx_sessions_sync_state
  ON sessions(sync_state, updated_at_ms DESC);
```

### `raw_sync_artifacts`

Stores immutable raw artifact references and commit/verify metadata. Raw bytes
should live in app-managed file storage; DB stores path/ref + digest.

```sql
CREATE TABLE raw_sync_artifacts (
  session_uuid TEXT NOT NULL PRIMARY KEY,
  path_or_blob_ref TEXT NOT NULL,
  byte_length INTEGER NOT NULL,
  content_digest TEXT NOT NULL,
  chunk_bitmap TEXT,
  verified_at_ms INTEGER,
  committed_at_ms INTEGER,
  created_at_ms INTEGER NOT NULL,
  updated_at_ms INTEGER NOT NULL,
  FOREIGN KEY (session_uuid) REFERENCES sessions(session_uuid) ON DELETE CASCADE
);

CREATE INDEX idx_artifacts_committed_at
  ON raw_sync_artifacts(committed_at_ms DESC);
```

### `candidate_events`

Stores immutable decoded candidate events. Dedup key should be
`(device_id, session_uuid, event_seq)`.

```sql
CREATE TABLE candidate_events (
  device_id TEXT NOT NULL,
  session_uuid TEXT NOT NULL,
  event_seq INTEGER NOT NULL,
  start_ms INTEGER NOT NULL,
  duration_ms INTEGER NOT NULL,
  schema_version INTEGER NOT NULL,
  quality_flags INTEGER NOT NULL,
  crc_ok INTEGER NOT NULL,
  raw_bytes BLOB NOT NULL,
  decoded_features_json TEXT NOT NULL DEFAULT '{}',
  created_at_ms INTEGER NOT NULL,
  PRIMARY KEY (device_id, session_uuid, event_seq),
  FOREIGN KEY (session_uuid) REFERENCES sessions(session_uuid) ON DELETE CASCADE
);

CREATE INDEX idx_candidate_events_session_seq
  ON candidate_events(session_uuid, event_seq ASC);
```

### `sync_resume_cursors` (optional/future)

For resumable transfer state across app restarts.

```sql
CREATE TABLE sync_resume_cursors (
  device_id TEXT NOT NULL,
  session_uuid TEXT NOT NULL,
  last_verified_chunk INTEGER NOT NULL DEFAULT -1,
  verified_bitmap_or_ranges TEXT,
  expected_total_chunks INTEGER,
  updated_at_ms INTEGER NOT NULL,
  PRIMARY KEY (device_id, session_uuid)
);
```

## Transaction / commit rules

- **Verify before commit**: chunk/session verification completes before local
  commit transaction.
- **Durable commit before ACK**: session metadata, candidate events, and raw
  artifact ref are committed atomically (or with a clearly recoverable
  two-phase file+DB protocol) before sending device ACK.
- **No delete before ACK**: device copy deletion only after synced/ACKed state.
- **Idempotent writes**: `saveCandidateEvents` should ignore duplicates by
  dedupe key; artifact/session saves should be upsert-safe.
- **Raw bytes immutable**: do not mutate raw artifact bytes in place; write temp
  file, fsync/flush as supported, then atomically rename/finalize.

## Drift mapping notes

When adding Drift:

- Use `drift` tables/classes mirroring the schema sketch above.
- Keep repository interfaces unchanged where possible.
- Add mapper layer between Drift row classes and domain entities.
- Store JSON/map fields as text columns (`jsonEncode`/`jsonDecode`) initially;
  normalize later only if needed.
- Use Drift transactions for commit: artifact row + session row + event batch.
- Add migration tests from schema v1 onward; never edit applied migrations.

## Read paths for MVP UI

- **Sync Center**: `SessionRepository.listSessions()` + optionally
  `SyncArtifactRepository.listArtifacts()`/`getArtifact()` for artifact/commit
  status.
- **Session Report**: `SessionRepository.getSession()`,
  `SessionRepository.listCandidateEvents()`, and optional
  `SyncArtifactRepository.getArtifact()`; report builder remains deterministic
  and makes no ML claims.

## Testing strategy after spike

- Repository contract tests run against in-memory and Drift implementations.
- Migration tests for every schema version.
- Transaction rollback tests (partial commit must not ACK/delete).
- Dedupe/idempotency tests for repeated sync.
- Corrupt/missing artifact tests: report should surface caveats, not crash.
