import 'package:flutter/material.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:paddle_mobile/data/repositories/in_memory_session_repository.dart';
import 'package:paddle_mobile/domain/entities/session.dart';
import 'package:paddle_mobile/presentation/screens/sync_center_screen.dart';

Session _session({
  required String uuid,
  required SessionSyncState syncState,
  String integrityStatus = 'ok',
}) {
  return Session(
    sessionUuid: uuid,
    deviceId: 'dev-1',
    playerId: 'player-1',
    setupId: 'setup-1',
    sport: 'padel',
    startMonoMs: 1000,
    endMonoMs: 2000,
    firmwareVersion: '0.1.0',
    protocolVersion: 'v0-draft',
    schemaVersion: 0,
    eventCount: 10,
    expectedBytes: 1024,
    digest: 'digest-$uuid',
    integrityStatus: integrityStatus,
    syncState: syncState,
  );
}

void main() {
  group('SyncCenterScreen', () {
    testWidgets('renders sessions and sync states from persistence boundary',
        (tester) async {
      final repo = InMemorySessionRepository();
      await repo.saveCommittedSession(
        _session(uuid: 's-committed', syncState: SessionSyncState.committed),
      );
      await repo.saveCommittedSession(
        _session(
          uuid: 's-transferred',
          syncState: SessionSyncState.transferred,
          integrityStatus: 'transferred',
        ),
      );

      await tester.pumpWidget(
        MaterialApp(
          home: SyncCenterScreen(sessionRepository: repo),
        ),
      );
      await tester.pumpAndSettle();

      expect(find.text('Sync Center'), findsOneWidget);
      expect(find.text('Session s-committed'), findsOneWidget);
      expect(find.text('Session s-transferred'), findsOneWidget);
      expect(find.textContaining('Committed'), findsWidgets);
      expect(find.textContaining('Transferred'), findsWidgets);
      expect(
        find.textContaining('verified durable commit and ACK'),
        findsWidgets,
      );
    });

    testWidgets('shows empty state when repository has no sessions',
        (tester) async {
      final repo = InMemorySessionRepository();

      await tester.pumpWidget(
        MaterialApp(
          home: SyncCenterScreen(sessionRepository: repo),
        ),
      );
      await tester.pumpAndSettle();

      expect(find.text('No sessions found. Sync from a paired device.'), findsOneWidget);
    });

    testWidgets('shows seeded demo sessions when no repository is provided',
        (tester) async {
      await tester.pumpWidget(
        const MaterialApp(home: SyncCenterScreen()),
      );
      await tester.pumpAndSettle();

      expect(find.text('Session session-001'), findsOneWidget);
      expect(find.text('Session session-002'), findsOneWidget);
    });
  });
}
