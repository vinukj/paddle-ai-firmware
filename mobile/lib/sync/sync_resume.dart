/// Resume cursor and dedupe helpers for sync (draft/protocol-concept wiring).
///
/// Grounded in docs/paddle.md §6 and docs/plans/flutter-mvp-plan.md §5:
/// - idempotent resume: request first missing chunk/record
/// - dedupe by (device_id, session_id, event_sequence)
library;

/// Resume cursor for chunked transfer (simple index-based model).
///
/// TODO(M2): persist cursor per (deviceId, sessionId). Consider bitmap/interval
/// representation for large sessions; current model assumes contiguous progress.
class SyncResumeCursor {
  const SyncResumeCursor({
    required this.deviceId,
    required this.sessionId,
    this.nextChunkIndex = 0,
    this.verifiedChunkIndices = const <int>{},
  });

  final String deviceId;
  final String sessionId;
  final int nextChunkIndex;
  final Set<int> verifiedChunkIndices;

  /// Returns the first missing chunk index given [totalChunks] (if known).
  /// If [totalChunks] is null, returns [nextChunkIndex].
  int firstMissingChunkIndex({int? totalChunks}) {
    if (totalChunks == null) return nextChunkIndex;
    for (var i = 0; i < totalChunks; i++) {
      if (!verifiedChunkIndices.contains(i)) return i;
    }
    return totalChunks;
  }

  /// Advances cursor by marking [chunkIndex] verified and moving next if contiguous.
  SyncResumeCursor markVerified(int chunkIndex) {
    final updated = Set<int>.from(verifiedChunkIndices)..add(chunkIndex);
    var next = nextChunkIndex;
    // Move forward while contiguous
    while (updated.contains(next)) {
      next++;
    }
    return SyncResumeCursor(
      deviceId: deviceId,
      sessionId: sessionId,
      nextChunkIndex: next,
      verifiedChunkIndices: updated,
    );
  }

  /// Whether all chunks in [0, totalChunks) are verified.
  bool isComplete(int totalChunks) {
    if (totalChunks <= 0) return true;
    for (var i = 0; i < totalChunks; i++) {
      if (!verifiedChunkIndices.contains(i)) return false;
    }
    return true;
  }
}

/// Builds a dedupe key for a decoded candidate event: (device_id, session_id, event_sequence).
String eventDedupeKey({
  required String deviceId,
  required String sessionId,
  required int eventSeq,
}) {
  return '$deviceId:$sessionId:$eventSeq';
}

/// Builds a dedupe key for a sync chunk: (device_id, session_id, chunk_index).
String chunkDedupeKey({
  required String deviceId,
  required String sessionId,
  required int chunkIndex,
}) {
  return '$deviceId:$sessionId:$chunkIndex';
}
