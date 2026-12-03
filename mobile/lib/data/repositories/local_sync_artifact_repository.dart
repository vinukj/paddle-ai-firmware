import '../../domain/entities/raw_sync_artifact.dart';
import '../../domain/repositories/sync_artifact_repository.dart';

/// Drift/SQLite-ready local persistence stub for raw sync artifacts.
///
/// No Drift/SQLite packages are added yet. Raw bytes should be stored in
/// app-managed file storage; this repository persists immutable references/digests.
/// See `mobile/docs/drift_sqlite_persistence.md`.
///
/// Planned invariants:
/// - Durable commit before device ACK (artifact row + session/event rows).
/// - Immutable verified bytes: write temp file, flush/finalize, then atomically
///   promote; never mutate in place.
/// - `chunkBitmap`/resume fields are design stubs until full chunk tracking lands.
class LocalSyncArtifactRepository implements SyncArtifactRepository {
  /// Design-stub schema sketch for raw artifact references.
  static const String rawSyncArtifactsTableSchemaSketch = '''
CREATE TABLE raw_sync_artifacts (
  session_uuid TEXT NOT NULL PRIMARY KEY,
  path_or_blob_ref TEXT NOT NULL,
  byte_length INTEGER NOT NULL,
  content_digest TEXT NOT NULL,
  chunk_bitmap TEXT,
  verified_at_ms INTEGER,
  committed_at_ms INTEGER,
  created_at_ms INTEGER NOT NULL,
  updated_at_ms INTEGER NOT NULL
);
''';

  @override
  Future<void> deleteArtifact(String sessionUuid) async {
    // TODO(M1): delete row + optional orphaned file cleanup in transaction/safe steps.
    throw UnimplementedError(
      'Local DB not implemented; select Drift/SQLite stack after spike.',
    );
  }

  @override
  Future<RawSyncArtifact?> getArtifact(String sessionUuid) async {
    // TODO(M1): Drift query by session_uuid; map timestamps to DateTime.
    throw UnimplementedError(
      'Local DB not implemented; select Drift/SQLite stack after spike.',
    );
  }

  @override
  Future<List<RawSyncArtifact>> listArtifacts() async {
    // TODO(M1): Drift query ordered by committed_at_ms DESC.
    throw UnimplementedError(
      'Local DB not implemented; select Drift/SQLite stack after spike.',
    );
  }

  @override
  Future<void> saveArtifact(RawSyncArtifact artifact) async {
    // TODO(M1): upsert artifact ref after durable file finalization.
    throw UnimplementedError(
      'Local DB not implemented; select Drift/SQLite stack after spike.',
    );
  }
}
