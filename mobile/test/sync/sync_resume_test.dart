import 'package:flutter_test/flutter_test.dart';
import 'package:paddle_mobile/sync/sync_resume.dart';

void main() {
  group('eventDedupeKey', () {
    test('matches (device_id, session_id, event_sequence)', () {
      expect(
        eventDedupeKey(deviceId: 'devA', sessionId: 'sess1', eventSeq: 42),
        'devA:sess1:42',
      );
    });
  });

  group('chunkDedupeKey', () {
    test('matches (device_id, session_id, chunk_index)', () {
      expect(
        chunkDedupeKey(deviceId: 'devA', sessionId: 'sess1', chunkIndex: 3),
        'devA:sess1:3',
      );
    });
  });

  group('SyncResumeCursor', () {
    test('firstMissingChunkIndex starts at 0', () {
      const cursor = SyncResumeCursor(deviceId: 'd', sessionId: 's');
      expect(cursor.firstMissingChunkIndex(totalChunks: 5), 0);
      expect(cursor.firstMissingChunkIndex(), 0);
    });

    test('markVerified advances contiguous cursor', () {
      const cursor = SyncResumeCursor(deviceId: 'd', sessionId: 's');
      final c1 = cursor.markVerified(0);
      expect(c1.nextChunkIndex, 1);
      expect(c1.verifiedChunkIndices, contains(0));

      final c2 = c1.markVerified(1);
      expect(c2.nextChunkIndex, 2);
    });

    test('markVerified fills gaps but next waits for contiguous', () {
      const cursor = SyncResumeCursor(deviceId: 'd', sessionId: 's');
      final c1 = cursor.markVerified(1); // gap at 0
      expect(c1.nextChunkIndex, 0);
      expect(c1.verifiedChunkIndices.contains(1), isTrue);

      final c2 = c1.markVerified(0);
      expect(c2.nextChunkIndex, 2);
    });

    test('isComplete checks all chunks', () {
      final cursor = const SyncResumeCursor(deviceId: 'd', sessionId: 's')
          .markVerified(0)
          .markVerified(1);
      expect(cursor.isComplete(2), isTrue);
      expect(cursor.isComplete(3), isFalse);
    });
  });
}
