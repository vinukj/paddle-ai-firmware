import 'dart:io';
import 'dart:typed_data';
import 'package:flutter/material.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:paddle_mobile/data/repositories/in_memory_session_repository.dart';
import 'package:paddle_mobile/data/repositories/in_memory_sync_artifact_repository.dart';
import 'package:paddle_mobile/domain/entities/raw_sync_artifact.dart';
import 'package:paddle_mobile/domain/entities/session.dart';
import 'package:paddle_mobile/sync/sync_chunk.dart';
import 'package:paddle_mobile/sync/sync_transport.dart';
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

class _FailOnceSyncTransport extends MockSyncTransport {
  _FailOnceSyncTransport({required super.deviceId});

  bool failNextFetch = true;

  @override
  Future<ChunkPayload> fetchChunk(ChunkRequest request) async {
    if (failNextFetch) {
      failNextFetch = false;
      throw StateError('simulated sync failure');
    }
    return super.fetchChunk(request);
  }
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

      expect(find.text('No local sessions yet. Capture live or sync from device.'), findsOneWidget);
    });

    testWidgets('shows empty state when no repository is provided (no seeded demo data)',
        (tester) async {
      // Ensure default local store dir is clean so this test is deterministic.
      final base = Directory('${Directory.systemTemp.path}/paddle_mobile_local_store');
      if (base.existsSync()) {
        base.deleteSync(recursive: true);
      }
      addTearDown(() {
        if (base.existsSync()) {
          base.deleteSync(recursive: true);
        }
      });

      await tester.pumpWidget(
        const MaterialApp(home: SyncCenterScreen()),
      );
      await tester.pumpAndSettle();

      expect(
        find.text('No local sessions yet. Capture live or sync from device.'),
        findsOneWidget,
      );
      expect(find.text('Session session-001'), findsNothing);
      expect(find.text('Session session-002'), findsNothing);
    });

    testWidgets('shows artifact and commit status clearly for sessions',
        (tester) async {
      final repo = InMemorySessionRepository();
      final artifactRepo = InMemorySyncArtifactRepository();
      await repo.saveCommittedSession(
        _session(uuid: 's-committed', syncState: SessionSyncState.committed),
      );
      await artifactRepo.saveArtifact(
        RawSyncArtifact(
          sessionUuid: 's-committed',
          pathOrBlobRef: 'demo/s-committed.bin',
          byteLength: 123,
          contentDigest: 'sha256:s-committed',
          verifiedAt: DateTime.utc(2026, 1, 1),
          committedAt: DateTime.utc(2026, 1, 1, 0, 1),
        ),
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
          home: SyncCenterScreen(
            sessionRepository: repo,
            syncArtifactRepository: artifactRepo,
          ),
        ),
      );
      await tester.pumpAndSettle();

      expect(find.textContaining('Artifact status:'), findsWidgets);
      expect(find.textContaining('Commit status:'), findsWidgets);
      expect(find.textContaining('Committed artifact present'), findsOneWidget);
      expect(
        find.textContaining('Durably committed (artifact+session)'),
        findsOneWidget,
      );
      await tester.dragUntilVisible(
        find.text('Session s-transferred'),
        find.byType(ListView),
        const Offset(0, -300),
      );
      await tester.pumpAndSettle();
      expect(find.textContaining('No artifact'), findsOneWidget);
      expect(find.textContaining('Not committed'), findsOneWidget);
    });

    testWidgets('navigates to Session Detail from session card', (tester) async {
      final repo = InMemorySessionRepository();
      final artifactRepo = InMemorySyncArtifactRepository();
      await repo.saveCommittedSession(
        _session(uuid: 's-detail', syncState: SessionSyncState.committed),
      );

      await tester.pumpWidget(
        MaterialApp(
          home: SyncCenterScreen(
            sessionRepository: repo,
            syncArtifactRepository: artifactRepo,
          ),
        ),
      );
      await tester.pumpAndSettle();

      final detailsButton = find.descendant(
        of: find.byKey(const ValueKey<String>('session-s-detail')),
        matching: find.widgetWithText(OutlinedButton, 'View details'),
      );
      expect(detailsButton, findsOneWidget);

      await tester.tap(detailsButton);
      await tester.pumpAndSettle();

      expect(find.text('Session Detail'), findsOneWidget);
      expect(find.byKey(const Key('session-detail-metadata-card')), findsOneWidget);
      expect(find.text('Session UUID: s-detail'), findsOneWidget);
      await tester.dragUntilVisible(
        find.byKey(const Key('session-detail-artifact-card')),
        find.byType(ListView),
        const Offset(0, -250),
      );
      await tester.pumpAndSettle();
      expect(find.byKey(const Key('session-detail-artifact-card')), findsOneWidget);
    });
  });

  group('SyncCenterScreen sync wiring', () {
    testWidgets('runs demo sync through injected mock transport and orchestrator dependencies',
        (tester) async {
      final repo = InMemorySessionRepository();
      final artifactRepo = InMemorySyncArtifactRepository();
      await repo.saveCommittedSession(
        _session(
          uuid: 's-transfer',
          syncState: SessionSyncState.transferred,
          integrityStatus: 'transferred',
        ),
      );

      final transport = MockSyncTransport(deviceId: 'dev-1')
        ..setSessionArtifactAsChunks(
          's-transfer',
          artifactBytes: Uint8List.fromList(List<int>.generate(128, (i) => i)),
          chunkSize: 64,
        );

      await tester.pumpWidget(
        MaterialApp(
          home: SyncCenterScreen(
            sessionRepository: repo,
            syncArtifactRepository: artifactRepo,
            syncTransport: transport,
            syncDeviceId: 'dev-1',
          ),
        ),
      );
      await tester.pumpAndSettle();

      expect(find.text('Session s-transfer'), findsOneWidget);
      final syncButton = find.descendant(
        of: find.byKey(const ValueKey<String>('session-s-transfer')),
        matching: find.widgetWithText(OutlinedButton, 'Sync session'),
      );
      expect(syncButton, findsOneWidget);

      await tester.tap(syncButton);
      await tester.pump();
      await tester.pumpAndSettle();

      final updated = await repo.getSession('s-transfer');
      expect(updated, isNotNull);
      expect(updated!.syncState, SessionSyncState.committed);
      expect(updated.integrityStatus, 'verified');
      expect(find.textContaining('Committed'), findsWidgets);
      expect(find.byKey(const Key('sync-status-card')), findsOneWidget);
      expect(transport.ackedSessions, contains('s-transfer'));

      final artifact = await artifactRepo.getArtifact('s-transfer');
      expect(artifact, isNotNull);
      expect(artifact!.sessionUuid, 's-transfer');
      expect(artifact.byteLength, 128);
      expect(artifact.committedAt, isNotNull);
      expect(artifact.verifiedAt, isNotNull);

      final reportButton = find.descendant(
        of: find.byKey(const ValueKey<String>('session-s-transfer')),
        matching: find.widgetWithText(OutlinedButton, 'View report'),
      );
      await tester.dragUntilVisible(
        reportButton,
        find.byType(ListView),
        const Offset(0, -300),
      );
      await tester.pumpAndSettle();
      await tester.tap(reportButton);
      await tester.pumpAndSettle();

      expect(find.text('Session Report'), findsOneWidget);
      expect(find.byKey(const Key('pending-validation-banner')), findsOneWidget);
      await tester.dragUntilVisible(
        find.textContaining('Sync state: committed'),
        find.byType(ListView),
        const Offset(0, -200),
      );
      await tester.pumpAndSettle();
      expect(find.textContaining('Sync state: committed'), findsOneWidget);
    });

    testWidgets('shows clear failure and retry state when sync fails', (tester) async {
      final repo = InMemorySessionRepository();
      final artifactRepo = InMemorySyncArtifactRepository();
      await repo.saveCommittedSession(
        _session(
          uuid: 's-fail',
          syncState: SessionSyncState.transferred,
          integrityStatus: 'transferred',
        ),
      );

      final transport = _FailOnceSyncTransport(deviceId: 'dev-1')
        ..setSessionArtifactAsChunks(
          's-fail',
          artifactBytes: Uint8List.fromList(List<int>.generate(128, (i) => i)),
          chunkSize: 64,
        );

      await tester.pumpWidget(
        MaterialApp(
          home: SyncCenterScreen(
            sessionRepository: repo,
            syncArtifactRepository: artifactRepo,
            syncTransport: transport,
            syncDeviceId: 'dev-1',
          ),
        ),
      );
      await tester.pumpAndSettle();

      final syncButton = find.descendant(
        of: find.byKey(const ValueKey<String>('session-s-fail')),
        matching: find.widgetWithText(OutlinedButton, 'Sync session'),
      );
      expect(syncButton, findsOneWidget);

      await tester.tap(syncButton);
      await tester.pumpAndSettle();

      expect(find.byKey(const Key('sync-status-card')), findsOneWidget);
      expect(find.textContaining('Sync failed for s-fail'), findsOneWidget);
      expect(find.byKey(const Key('sync-failure-message')), findsOneWidget);
      expect(find.byKey(const Key('sync-retry-button')), findsOneWidget);
      expect(find.textContaining('Failed (retry available)'), findsOneWidget);
      expect(find.textContaining('Last error:'), findsOneWidget);

      final retryButton = find.byKey(const Key('sync-retry-button'));
      await tester.tap(retryButton);
      await tester.pumpAndSettle();

      final updated = await repo.getSession('s-fail');
      expect(updated, isNotNull);
      expect(updated!.syncState, SessionSyncState.committed);
      expect(find.textContaining('Synced s-fail'), findsOneWidget);
      expect(find.byKey(const Key('sync-retry-button')), findsNothing);
    });
  });

  group('SyncCenterScreen local artifact cleanup', () {
    testWidgets('blocks local artifact cleanup when session is not durably committed',
        (tester) async {
      final repo = InMemorySessionRepository();
      final artifactRepo = InMemorySyncArtifactRepository();
      await repo.saveCommittedSession(
        _session(
          uuid: 's-transferred',
          syncState: SessionSyncState.transferred,
          integrityStatus: 'transferred',
        ),
      );
      await artifactRepo.saveArtifact(
        RawSyncArtifact(
          sessionUuid: 's-transferred',
          pathOrBlobRef: 'demo/s-transferred.bin',
          byteLength: 64,
          contentDigest: 'sha256:s-transferred',
        ),
      );

      await tester.pumpWidget(
        MaterialApp(
          home: SyncCenterScreen(
            sessionRepository: repo,
            syncArtifactRepository: artifactRepo,
          ),
        ),
      );
      await tester.pumpAndSettle();

      final deleteButton = tester.widget<OutlinedButton>(
        find.byKey(const Key('delete-local-artifact-s-transferred')),
      );
      expect(deleteButton.onPressed, isNull);
      expect(
        find.byKey(const Key('local-artifact-cleanup-blocked-s-transferred')),
        findsOneWidget,
      );
      expect(
        find.textContaining('not verified/committed'),
        findsOneWidget,
      );
      expect(await artifactRepo.getArtifact('s-transferred'), isNotNull);
    });

    testWidgets('deletes local artifact after confirmation when session is committed',
        (tester) async {
      final repo = InMemorySessionRepository();
      final artifactRepo = InMemorySyncArtifactRepository();
      await repo.saveCommittedSession(
        _session(uuid: 's-committed', syncState: SessionSyncState.committed),
      );
      await artifactRepo.saveArtifact(
        RawSyncArtifact(
          sessionUuid: 's-committed',
          pathOrBlobRef: 'demo/s-committed.bin',
          byteLength: 128,
          contentDigest: 'sha256:s-committed',
          verifiedAt: DateTime.utc(2026, 1, 1),
          committedAt: DateTime.utc(2026, 1, 1, 0, 1),
        ),
      );

      await tester.pumpWidget(
        MaterialApp(
          home: SyncCenterScreen(
            sessionRepository: repo,
            syncArtifactRepository: artifactRepo,
          ),
        ),
      );
      await tester.pumpAndSettle();

      expect(
        find.byKey(const Key('local-artifact-cleanup-hint-s-committed')),
        findsOneWidget,
      );

      await tester.dragUntilVisible(
        find.byKey(const Key('delete-local-artifact-s-committed')),
        find.byType(ListView),
        const Offset(0, -250),
      );
      await tester.pumpAndSettle();
      await tester.tap(
        find.byKey(const Key('delete-local-artifact-s-committed')),
      );
      await tester.pumpAndSettle();

      expect(
        find.byKey(const Key('delete-local-artifact-dialog-s-committed')),
        findsOneWidget,
      );
      await tester.tap(
        find.byKey(const Key('confirm-delete-local-artifact-s-committed')),
      );
      await tester.pumpAndSettle();

      expect(await artifactRepo.getArtifact('s-committed'), isNull);
      expect(
        find.text('Deleted local artifact for s-committed.'),
        findsOneWidget,
      );
      expect(
        find.byKey(const Key('delete-local-artifact-s-committed')),
        findsNothing,
      );
    });

    testWidgets('does not delete local artifact when confirmation is cancelled',
        (tester) async {
      final repo = InMemorySessionRepository();
      final artifactRepo = InMemorySyncArtifactRepository();
      await repo.saveCommittedSession(
        _session(uuid: 's-committed', syncState: SessionSyncState.committed),
      );
      await artifactRepo.saveArtifact(
        RawSyncArtifact(
          sessionUuid: 's-committed',
          pathOrBlobRef: 'demo/s-committed.bin',
          byteLength: 128,
          contentDigest: 'sha256:s-committed',
          committedAt: DateTime.utc(2026, 1, 1),
        ),
      );

      await tester.pumpWidget(
        MaterialApp(
          home: SyncCenterScreen(
            sessionRepository: repo,
            syncArtifactRepository: artifactRepo,
          ),
        ),
      );
      await tester.pumpAndSettle();

      await tester.dragUntilVisible(
        find.byKey(const Key('delete-local-artifact-s-committed')),
        find.byType(ListView),
        const Offset(0, -250),
      );
      await tester.pumpAndSettle();
      await tester.tap(
        find.byKey(const Key('delete-local-artifact-s-committed')),
      );
      await tester.pumpAndSettle();
      await tester.tap(find.text('Cancel'));
      await tester.pumpAndSettle();

      expect(await artifactRepo.getArtifact('s-committed'), isNotNull);
    });
  });
}
