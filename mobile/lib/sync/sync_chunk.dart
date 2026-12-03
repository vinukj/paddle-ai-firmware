/// Chunk/packet models for BLE sync (draft/protocol-concept wiring).
///
/// Grounded in docs/paddle.md §6 and docs/plans/flutter-mvp-plan.md §5,6.
/// These are concrete-but-stubbed types; exact wire encoding is not frozen.
library;

import 'dart:typed_data';

/// Identifies a chunk transfer for a specific device/session.
class SyncChunkId {
  const SyncChunkId({
    required this.deviceId,
    required this.sessionId,
    required this.chunkIndex,
  });

  final String deviceId;
  final String sessionId;
  final int chunkIndex;

  String get dedupeKey => '$deviceId:$sessionId:$chunkIndex';

  @override
  String toString() => 'SyncChunkId(deviceId: $deviceId, sessionId: $sessionId, chunkIndex: $chunkIndex)';

  @override
  bool operator ==(Object other) =>
      other is SyncChunkId &&
      other.deviceId == deviceId &&
      other.sessionId == sessionId &&
      other.chunkIndex == chunkIndex;

  @override
  int get hashCode => Object.hash(deviceId, sessionId, chunkIndex);
}

/// A requested chunk range (resume-friendly).
class ChunkRequest {
  const ChunkRequest({
    required this.deviceId,
    required this.sessionId,
    required this.chunkIndex,
    required this.offsetBytes,
    required this.lengthBytes,
  });

  final String deviceId;
  final String sessionId;
  final int chunkIndex;
  final int offsetBytes;
  final int lengthBytes;

  SyncChunkId get id => SyncChunkId(deviceId: deviceId, sessionId: sessionId, chunkIndex: chunkIndex);
}

/// Chunk payload transferred from device (stubbed).
class ChunkPayload {
  const ChunkPayload({
    required this.id,
    required this.offsetBytes,
    required this.lengthBytes,
    required this.data,
    this.chunkCrc,
    this.isLast = false,
  });

  final SyncChunkId id;
  final int offsetBytes;
  final int lengthBytes;
  final Uint8List data;
  final int? chunkCrc; // draft/optional; placeholder verification may be used
  final bool isLast;

  ChunkRequest toRequest() => ChunkRequest(
        deviceId: id.deviceId,
        sessionId: id.sessionId,
        chunkIndex: id.chunkIndex,
        offsetBytes: offsetBytes,
        lengthBytes: lengthBytes,
      );
}

/// Result of verifying a chunk (per-chunk CRC/length/offset checks).
class ChunkVerifyResult {
  const ChunkVerifyResult({
    required this.id,
    required this.ok,
    this.reason,
  });

  final SyncChunkId id;
  final bool ok;
  final String? reason;
}
