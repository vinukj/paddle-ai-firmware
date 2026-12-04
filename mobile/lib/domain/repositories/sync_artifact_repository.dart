import '../entities/raw_sync_artifact.dart';
import '../entities/session.dart';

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

/// Whether a local raw sync artifact may be safely deleted.
///
/// Allowed only when the session is durably committed locally (`committed` or
/// `deleted`, where "deleted" means the device copy was deleted after ACK and
/// the local commit record is retained). Deleting a local raw artifact is
/// irreversible and removes the source of truth for reprocessing, so it must
/// not happen while sync/commit integrity still depends on the artifact.
bool canCleanupLocalSyncArtifact(SessionSyncState syncState) {
  return switch (syncState) {
    SessionSyncState.committed || SessionSyncState.deleted => true,
    SessionSyncState.discovered ||
    SessionSyncState.transferring ||
    SessionSyncState.transferred ||
    SessionSyncState.verified ||
    SessionSyncState.failed =>
      false,
  };
}

/// User-facing reason why local artifact cleanup is blocked.
String localSyncArtifactCleanupBlockedReason(SessionSyncState syncState) {
  return switch (syncState) {
    SessionSyncState.committed || SessionSyncState.deleted =>
      'Local artifact can be cleaned up.',
    SessionSyncState.discovered =>
      'Cannot delete local artifact: session is only discovered, not committed.',
    SessionSyncState.transferring =>
      'Cannot delete local artifact: session is still transferring.',
    SessionSyncState.transferred =>
      'Cannot delete local artifact: session is transferred but not verified/committed.',
    SessionSyncState.verified =>
      'Cannot delete local artifact: session is verified but not durably committed.',
    SessionSyncState.failed =>
      'Cannot delete local artifact: session sync failed before durable commit.',
  };
}
