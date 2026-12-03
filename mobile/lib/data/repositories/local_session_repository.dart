import '../../domain/entities/candidate_event.dart';
import '../../domain/entities/session.dart';
import '../../domain/repositories/session_repository.dart';

/// Drift/SQLite-ready local persistence stub for committed sessions/events.
///
/// No Drift/SQLite packages are added yet. This class documents the intended
/// schema and transaction boundaries for the post-spike implementation.
/// See `mobile/docs/drift_sqlite_persistence.md`.
///
/// Planned tables:
/// - `sessions`: committed session metadata keyed by `session_uuid`.
/// - `candidate_events`: immutable decoded events keyed by
///   `(device_id, session_uuid, event_seq)`.
///
/// Planned invariants:
/// - Dedupe candidate events by `(device_id, session_uuid, event_seq)`.
/// - Keep raw bytes immutable; analysis rows are recomputable.
/// - Save committed session metadata in the same durable commit boundary as
///   raw artifact refs before device ACK.
class LocalSessionRepository implements SessionRepository {
  /// Design-stub schema sketch for Drift/SQLite migration planning.
  static const String sessionsTableSchemaSketch = '''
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
''';

  /// Design-stub schema sketch for immutable candidate events.
  static const String candidateEventsTableSchemaSketch = '''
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
  PRIMARY KEY (device_id, session_uuid, event_seq)
);
''';

  @override
  Future<Session?> getSession(String sessionUuid) async {
    // TODO(M1): Drift query: SELECT * FROM sessions WHERE session_uuid = ?.
    throw UnimplementedError(
      'Local DB not implemented; select Drift/SQLite stack after spike.',
    );
  }

  @override
  Future<List<CandidateEvent>> listCandidateEvents(String sessionUuid) async {
    // TODO(M1): Drift query ordered by event_seq ASC; map row to CandidateEvent.
    throw UnimplementedError(
      'Local DB not implemented; select Drift/SQLite stack after spike.',
    );
  }

  @override
  Future<List<Session>> listSessions() async {
    // TODO(M1): Drift query ordered by start_mono_ms DESC/session_uuid.
    throw UnimplementedError(
      'Local DB not implemented; select Drift/SQLite stack after spike.',
    );
  }

  @override
  Future<void> saveCandidateEvents(List<CandidateEvent> events) async {
    // TODO(M1): transactional batch insert with ON CONFLICT DO NOTHING on dedupe key.
    throw UnimplementedError(
      'Local DB not implemented; select Drift/SQLite stack after spike.',
    );
  }

  @override
  Future<void> saveCommittedSession(Session session) async {
    // TODO(M1): transactional upsert into sessions; part of durable commit boundary.
    throw UnimplementedError(
      'Local DB not implemented; select Drift/SQLite stack after spike.',
    );
  }
}
