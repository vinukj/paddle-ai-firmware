/// Placeholder for local raw/debug file storage.
///
/// TODO(M1): store optional debug windows as files referenced from DB.
/// Normal mode must not persist raw audio; debug capture is explicit opt-in.
class LocalEventStore {
  const LocalEventStore();

  Future<void> writeRawSyncArtifact({
    required String sessionUuid,
    required List<int> bytes,
  }) async {
    // TODO(M1): write to temp file, fsync/commit, then atomically finalize.
    throw UnimplementedError('Raw sync artifact storage not implemented.');
  }
}
