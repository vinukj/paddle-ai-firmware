import 'package:flutter_test/flutter_test.dart';
import 'package:paddle_mobile/domain/entities/session.dart';
import 'package:paddle_mobile/domain/repositories/sync_artifact_repository.dart';

void main() {
  group('local sync artifact cleanup safety guards', () {
    test('allows cleanup only for committed or deleted session sync states', () {
      expect(
        canCleanupLocalSyncArtifact(SessionSyncState.committed),
        isTrue,
      );
      expect(
        canCleanupLocalSyncArtifact(SessionSyncState.deleted),
        isTrue,
      );

      expect(
        canCleanupLocalSyncArtifact(SessionSyncState.discovered),
        isFalse,
      );
      expect(
        canCleanupLocalSyncArtifact(SessionSyncState.transferring),
        isFalse,
      );
      expect(
        canCleanupLocalSyncArtifact(SessionSyncState.transferred),
        isFalse,
      );
      expect(
        canCleanupLocalSyncArtifact(SessionSyncState.verified),
        isFalse,
      );
      expect(
        canCleanupLocalSyncArtifact(SessionSyncState.failed),
        isFalse,
      );
    });

    test('provides clear blocked reasons for unsafe states', () {
      expect(
        localSyncArtifactCleanupBlockedReason(SessionSyncState.transferred),
        contains('not verified/committed'),
      );
      expect(
        localSyncArtifactCleanupBlockedReason(SessionSyncState.verified),
        contains('not durably committed'),
      );
      expect(
        localSyncArtifactCleanupBlockedReason(SessionSyncState.failed),
        contains('failed before durable commit'),
      );
      expect(
        localSyncArtifactCleanupBlockedReason(SessionSyncState.committed),
        contains('can be cleaned up'),
      );
    });
  });
}
