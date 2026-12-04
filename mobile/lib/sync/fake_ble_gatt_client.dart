import 'dart:typed_data';

import 'ble_gatt_client.dart';
import 'sync_chunk.dart';

/// Fake [BleGattClient] for debug/demo and tests.
///
/// Serves session index and data chunks in-memory and records transfer-control
/// commands. Use with [BleGattTransportAdapter] for integration tests or the
/// debug BLE sync demo screen.
class FakeBleGattClient implements BleGattClient {
  FakeBleGattClient({required this.deviceId});

  final String deviceId;

  final Map<String, List<BleGattSessionIndexEntry>> _sessionIndex =
      <String, List<BleGattSessionIndexEntry>>{};
  final Map<String, List<ChunkPayload>> _sessionChunks =
      <String, List<ChunkPayload>>{};
  final List<BleGattTransferCommand> transferCommands =
      <BleGattTransferCommand>[];
  final Map<String, int> fetchCountsByChunkKey = <String, int>{};

  /// Optional status override by (op, sessionId). When null, returns ok.
  final Map<String, BleGattStatus> statusOverrides = <String, BleGattStatus>{};

  /// Optional hook to simulate errors on readDataChunk.
  Future<BleGattDataChunk> Function({
    required String deviceId,
    required String sessionId,
    required int chunkIndex,
  })? onReadDataChunk;

  void addSessionIndexEntry(String deviceId, BleGattSessionIndexEntry entry) {
    _sessionIndex
        .putIfAbsent(deviceId, () => <BleGattSessionIndexEntry>[])
        .add(entry);
  }

  void setChunksForSession(String sessionId, List<ChunkPayload> chunks) {
    _sessionChunks[sessionId] = chunks;
  }

  /// Chunks a raw artifact into [ChunkPayload]s and exposes them.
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

  int fetchCountFor(String sessionId, int chunkIndex) =>
      fetchCountsByChunkKey['$sessionId:$chunkIndex'] ?? 0;

  @override
  Future<List<BleGattSessionIndexEntry>> readSessionIndex({
    required String deviceId,
  }) async {
    if (deviceId != this.deviceId) return const <BleGattSessionIndexEntry>[];
    final entries = _sessionIndex[deviceId] ?? <BleGattSessionIndexEntry>[];
    if (entries.isNotEmpty) return List<BleGattSessionIndexEntry>.from(entries);
    // Convenience: derive index from configured chunks if not explicitly set.
    return _sessionChunks.keys
        .map((id) => BleGattSessionIndexEntry(sessionId: id))
        .toList();
  }

  @override
  Future<BleGattStatus> writeTransferControl(
    BleGattTransferCommand command,
  ) async {
    transferCommands.add(command);
    final key = '${command.op.name}:${command.sessionId}';
    return statusOverrides[key] ??
        const BleGattStatus(code: BleGattStatusCode.ok);
  }

  @override
  Future<BleGattDataChunk> readDataChunk({
    required String deviceId,
    required String sessionId,
    required int chunkIndex,
  }) async {
    if (onReadDataChunk != null) {
      return onReadDataChunk!(
        deviceId: deviceId,
        sessionId: sessionId,
        chunkIndex: chunkIndex,
      );
    }
    if (deviceId != this.deviceId) {
      throw StateError('FakeBleGattClient: unknown device $deviceId');
    }
    final chunks = _sessionChunks[sessionId];
    if (chunks == null || chunkIndex < 0 || chunkIndex >= chunks.length) {
      throw StateError(
        'FakeBleGattClient: no chunk for $deviceId:$sessionId:$chunkIndex',
      );
    }
    final key = '$sessionId:$chunkIndex';
    fetchCountsByChunkKey[key] = (fetchCountsByChunkKey[key] ?? 0) + 1;
    final payload = chunks[chunkIndex];
    return BleGattDataChunk(
      deviceId: deviceId,
      sessionId: sessionId,
      chunkIndex: chunkIndex,
      offsetBytes: payload.offsetBytes,
      lengthBytes: payload.lengthBytes,
      payload: Uint8List.fromList(payload.data),
      chunkCrc: payload.chunkCrc,
      isLast: payload.isLast,
    );
  }
}
