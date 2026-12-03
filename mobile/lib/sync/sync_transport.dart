/// Transport abstraction for sync (mockable/stubbed).
///
/// BLE is an interface/stub here; real implementation comes after hardware spike.
library;

import 'dart:async';

import 'sync_chunk.dart';

/// Abstract transport used by sync orchestration.
///
/// TODO(M2): replace with BLE-backed implementation behind BleSyncService.
abstract interface class SyncTransport {
  /// Lists available session IDs on device (stubbed).
  Future<List<String>> listRemoteSessionIds({required String deviceId});

  /// Requests a chunk payload from device.
  Future<ChunkPayload> fetchChunk(ChunkRequest request);

  /// Sends device ACK for a committed session (phone -> device).
  Future<void> sendCommitAck({
    required String deviceId,
    required String sessionId,
  });

  /// Requests device to delete session copy (only after ACK/commit policy enforced by caller).
  Future<void> requestDeleteRemoteSession({
    required String deviceId,
    required String sessionId,
  });
}

/// Simple in-memory mock transport for tests and scaffolding.
class MockSyncTransport implements SyncTransport {
  MockSyncTransport({
    required this.deviceId,
    Map<String, List<ChunkPayload>>? sessionChunks,
  }) : _sessionChunks = sessionChunks ?? <String, List<ChunkPayload>>{};

  final String deviceId;
  final Map<String, List<ChunkPayload>> _sessionChunks;

  final List<String> _ackedSessions = <String>[];
  final List<String> _deletedSessions = <String>[];

  List<String> get ackedSessions => List.unmodifiable(_ackedSessions);
  List<String> get deletedSessions => List.unmodifiable(_deletedSessions);

  void setChunksForSession(String sessionId, List<ChunkPayload> chunks) {
    _sessionChunks[sessionId] = chunks;
  }

  @override
  Future<List<String>> listRemoteSessionIds({required String deviceId}) async {
    if (deviceId != this.deviceId) return <String>[];
    return _sessionChunks.keys.toList()..sort();
  }

  @override
  Future<ChunkPayload> fetchChunk(ChunkRequest request) async {
    final chunks = _sessionChunks[request.sessionId];
    if (chunks == null || request.chunkIndex < 0 || request.chunkIndex >= chunks.length) {
      throw StateError('MockSyncTransport: no chunk for ${request.id}');
    }
    return chunks[request.chunkIndex];
  }

  @override
  Future<void> sendCommitAck({required String deviceId, required String sessionId}) async {
    if (deviceId != this.deviceId) {
      throw StateError('MockSyncTransport: unknown device $deviceId');
    }
    _ackedSessions.add(sessionId);
  }

  @override
  Future<void> requestDeleteRemoteSession({
    required String deviceId,
    required String sessionId,
  }) async {
    if (deviceId != this.deviceId) {
      throw StateError('MockSyncTransport: unknown device $deviceId');
    }
    _deletedSessions.add(sessionId);
  }
}
