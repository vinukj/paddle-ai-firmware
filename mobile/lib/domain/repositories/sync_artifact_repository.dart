import '../entities/raw_sync_artifact.dart';

/// Persistence boundary for raw sync artifacts (§6, §7).
///
/// Implementations store immutable bytes references/digests for verified
/// sessions. Raw bytes remain the source of truth for reprocessing.
abstract interface class SyncArtifactRepository {
  Future<void> saveArtifact(RawSyncArtifact artifact);
  Future<RawSyncArtifact?> getArtifact(String sessionUuid);
  Future<List<RawSyncArtifact>> listArtifacts();
  Future<void> deleteArtifact(String sessionUuid);
}
