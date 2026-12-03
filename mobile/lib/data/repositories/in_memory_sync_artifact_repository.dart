import '../../domain/entities/raw_sync_artifact.dart';
import '../../domain/repositories/sync_artifact_repository.dart';

/// Simple in-memory [SyncArtifactRepository] for tests and local scaffolding.
///
/// TODO(M1): replace with transactional SQLite/file-backed implementation.
class InMemorySyncArtifactRepository implements SyncArtifactRepository {
  final Map<String, RawSyncArtifact> _artifactsBySession =
      <String, RawSyncArtifact>{};

  @override
  Future<void> saveArtifact(RawSyncArtifact artifact) async {
    _artifactsBySession[artifact.sessionUuid] = artifact;
  }

  @override
  Future<RawSyncArtifact?> getArtifact(String sessionUuid) async {
    return _artifactsBySession[sessionUuid];
  }

  @override
  Future<List<RawSyncArtifact>> listArtifacts() async {
    final artifacts = _artifactsBySession.values.toList()
      ..sort((a, b) => a.sessionUuid.compareTo(b.sessionUuid));
    return List<RawSyncArtifact>.unmodifiable(artifacts);
  }

  @override
  Future<void> deleteArtifact(String sessionUuid) async {
    _artifactsBySession.remove(sessionUuid);
  }
}
