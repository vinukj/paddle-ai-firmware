/// Transport abstraction for sync (mockable/stubbed).
///
/// BLE is an interface/stub here; real implementation comes after hardware spike.
library;

import 'dart:async';
import 'dart:typed_data';

import 'ble_transport.dart';
import 'sync_chunk.dart';

/// Transport used by sync orchestration.
///
/// This is the BLE-backed transport boundary (no unvalidated BLE package).
/// Real GATT implementations will satisfy [BleTransport]; mocks/stubs are used
/// for tests and protocol wiring.
abstract interface class SyncTransport implements BleTransport {
  /// Lists available session IDs on device.
  @override
  Future<List<String>> listRemoteSessionIds({required String deviceId});

  /// Requests a chunk payload from device.
  @override
  Future<ChunkPayload> fetchChunk(ChunkRequest request);

  /// Sends device ACK for a committed session (phone -> device).
  @override
  Future<void> sendCommitAck({
    required String deviceId,
    required String sessionId,
  });

  /// Requests device to delete session copy (only after ACK/commit policy enforced by caller).
  @override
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
  final Map<String, int> _fetchCountsByChunkKey = <String, int>{};

  List<String> get ackedSessions => List.unmodifiable(_ackedSessions);
  List<String> get deletedSessions => List.unmodifiable(_deletedSessions);
  Map<String, int> get fetchCountsByChunkKey =>
      Map<String, int>.unmodifiable(_fetchCountsByChunkKey);

  int fetchCountFor(String sessionId, int chunkIndex) =>
      _fetchCountsByChunkKey['$sessionId:$chunkIndex'] ?? 0;

  void setChunksForSession(String sessionId, List<ChunkPayload> chunks) {
    _sessionChunks[sessionId] = chunks;
  }

  /// Chunks a raw session artifact into fixed-size [ChunkPayload]s and serves
  /// them for [sessionId]. Useful for mock end-to-end sync against draft
  /// protocol golden artifacts.
  void setSessionArtifactAsChunks(
    String sessionId, {
    required Uint8List artifactBytes,
    int chunkSize = 64,
  }) {
    if (chunkSize <= 0) {
      throw ArgumentError.value(chunkSize, 'chunkSize', 'must be > 0');
    }
    final chunks = <ChunkPayload>[];
    for (var offset = 0; offset < artifactBytes.length; offset += chunkSize) {
      final end = (offset + chunkSize < artifactBytes.length)
          ? offset + chunkSize
          : artifactBytes.length;
      final data = Uint8List.sublistView(artifactBytes, offset, end);
      final chunkIndex = chunks.length;
      chunks.add(
        ChunkPayload(
          id: SyncChunkId(
            deviceId: deviceId,
            sessionId: sessionId,
            chunkIndex: chunkIndex,
          ),
          offsetBytes: offset,
          lengthBytes: data.length,
          data: Uint8List.fromList(data),
          isLast: end == artifactBytes.length,
        ),
      );
    }
    _sessionChunks[sessionId] = chunks;
  }

  List<ChunkPayload> chunksForSession(String sessionId) =>
      List<ChunkPayload>.unmodifiable(
        _sessionChunks[sessionId] ?? const <ChunkPayload>[],
      );

  @override
  Future<List<String>> listRemoteSessionIds({required String deviceId}) async {
    if (deviceId != this.deviceId) return <String>[];
    return _sessionChunks.keys.toList()..sort();
  }

  @override
  Future<ChunkPayload> fetchChunk(ChunkRequest request) async {
    final chunks = _sessionChunks[request.sessionId];
    if (chunks == null ||
        request.chunkIndex < 0 ||
        request.chunkIndex >= chunks.length) {
      throw StateError('MockSyncTransport: no chunk for ${request.id}');
    }
    final key = '${request.sessionId}:${request.chunkIndex}';
    _fetchCountsByChunkKey[key] = (_fetchCountsByChunkKey[key] ?? 0) + 1;
    return chunks[request.chunkIndex];
  }

  @override
  Future<void> sendCommitAck({
    required String deviceId,
    required String sessionId,
  }) async {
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
