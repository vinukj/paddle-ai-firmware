import 'dart:typed_data';

import 'package:flutter_test/flutter_test.dart';
import 'package:paddle_mobile/sync/sync_chunk.dart';

void main() {
  group('SyncChunkId', () {
    test('dedupeKey is stable', () {
      const id = SyncChunkId(deviceId: 'd1', sessionId: 's1', chunkIndex: 2);
      expect(id.dedupeKey, 'd1:s1:2');
    });
  });

  group('ChunkPayload', () {
    test('toRequest preserves identity', () {
      final payload = ChunkPayload(
        id: const SyncChunkId(deviceId: 'd1', sessionId: 's1', chunkIndex: 0),
        offsetBytes: 0,
        lengthBytes: 10,
        data: Uint8List.fromList(List<int>.filled(10, 1)),
        isLast: true,
      );
      final req = payload.toRequest();
      expect(req.deviceId, 'd1');
      expect(req.sessionId, 's1');
      expect(req.chunkIndex, 0);
      expect(req.lengthBytes, 10);
    });
  });
}
