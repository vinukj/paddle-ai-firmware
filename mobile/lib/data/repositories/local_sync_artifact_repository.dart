import '../../domain/entities/raw_sync_artifact.dart';
import '../../domain/repositories/sync_artifact_repository.dart';

/// Local persistence implementation placeholder for sync artifacts.
///
/// TODO(M1): implement with selected SQLite/file stack after spike.
/// Requirements: durable commit before ACK, immutable verified bytes,
/// atomic finalize of temp files.
class LocalSyncArtifactRepository implements SyncArtifactRepository {
  @override
  Future<void> deleteArtifact(String sessionUuid) async {
    throw UnimplementedError('Local sync artifact DB not implemented; select DB after spike.');
  }

  @override
  Future<RawSyncArtifact?> getArtifact(String sessionUuid) async {
    throw UnimplementedError('Local sync artifact DB not implemented; select DB after spike.');
  }

  @override
  Future<List<RawSyncArtifact>> listArtifacts() async {
    throw UnimplementedError('Local sync artifact DB not implemented; select DB after spike.');
  }

  @override
  Future<void> saveArtifact(RawSyncArtifact artifact) async {
    throw UnimplementedError('Local sync artifact DB not implemented; select DB after spike.');
  }
}
