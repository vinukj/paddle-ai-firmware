import 'package:flutter/material.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:paddle_mobile/analysis/session_report.dart';
import 'package:paddle_mobile/data/repositories/in_memory_session_repository.dart';
import 'package:paddle_mobile/data/repositories/in_memory_sync_artifact_repository.dart';
import 'package:paddle_mobile/domain/entities/raw_sync_artifact.dart';
import 'package:paddle_mobile/domain/entities/session.dart';
import 'package:paddle_mobile/domain/repositories/sync_artifact_repository.dart';
import 'package:paddle_mobile/export/session_export_models.dart';
import 'package:paddle_mobile/export/session_export_service.dart';
import 'package:paddle_mobile/presentation/screens/debug_ble_sync_demo_screen.dart';
import 'package:paddle_mobile/presentation/screens/session_detail_screen.dart';

Session _session(String uuid, {SessionSyncState syncState = SessionSyncState.committed}) {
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
    eventCount: 2,
    expectedBytes: 512,
    digest: 'digest-$uuid',
    integrityStatus: 'verified',
    syncState: syncState,
  );
}

class _ThrowingSyncArtifactRepository implements SyncArtifactRepository {
  @override
  Future<void> deleteArtifact(String sessionUuid) async {}

  @override
  Future<RawSyncArtifact?> getArtifact(String sessionUuid) async {
    throw StateError('artifact read failure');
  }

  @override
  Future<List<RawSyncArtifact>> listArtifacts() async => <RawSyncArtifact>[];

  @override
  Future<void> saveArtifact(RawSyncArtifact artifact) async {}
}

class _FakeSessionExportService implements SessionExportService {
  SessionReport? lastReport;

  @override
  Future<SessionExportBundle> prepareSessionExport(SessionReport report) async {
    lastReport = report;
    return SessionExportBundle(
      sessionUuid: report.session.sessionUuid,
      outputDirectoryPath: '/tmp/paddle-export/${report.session.sessionUuid}',
      metadata: SessionExportMetadata(
        formatVersion: 'session-export-v1',
        sessionUuid: report.session.sessionUuid,
        createdAtIso8601: '2026-01-02T03:04:05.000Z',
        privacyLabels: const <ExportPrivacyLabel>[
          ExportPrivacyLabel.localOnlyNoCloudUpload,
          ExportPrivacyLabel.containsSessionMetadata,
          ExportPrivacyLabel.reviewBeforeSharing,
        ],
        reportIncluded: true,
        artifactMetadataIncluded: report.rawSyncArtifact != null,
        rawArtifactBytesIncluded: false,
        parsedDraftSessionFileSummaryIncluded: false,
        artifactPresent: report.rawSyncArtifact != null,
        artifactByteLength: report.rawSyncArtifact?.byteLength,
        artifactContentDigest: report.rawSyncArtifact?.contentDigest,
      ),
      files: const <SessionExportFile>[
        SessionExportFile(
          kind: 'export_metadata',
          path: '/tmp/paddle-export/s1/export_metadata.json',
          byteLength: 10,
        ),
      ],
    );
  }
}

void main() {
  group('SessionDetailScreen', () {
    testWidgets('renders committed session metadata and draft/no-ML labels',
        (tester) async {
      final repo = InMemorySessionRepository();
      await repo.saveCommittedSession(_session('s1'));

      await tester.pumpWidget(
        MaterialApp(
          home: SessionDetailScreen(
            sessionUuid: 's1',
            sessionRepository: repo,
          ),
        ),
      );
      await tester.pumpAndSettle();

      expect(find.text('Session Detail'), findsOneWidget);
      expect(find.byKey(const Key('session-detail-draft-banner')), findsOneWidget);
      expect(find.byKey(const Key('session-detail-draft-label')), findsOneWidget);
      expect(find.byKey(const Key('session-detail-no-ml-label')), findsOneWidget);
      expect(find.textContaining('No ML claims'), findsWidgets);
      expect(find.textContaining('DRAFT/TBD/NOT FINAL'), findsWidgets);

      expect(find.byKey(const Key('session-detail-metadata-card')), findsOneWidget);
      expect(find.text('Session UUID: s1'), findsOneWidget);
      expect(find.text('Device ID: dev-1'), findsOneWidget);
      expect(find.text('Sync state: committed'), findsOneWidget);
      expect(find.text('Integrity status: verified'), findsOneWidget);
      expect(find.text('Event count: 2'), findsOneWidget);
    });

    testWidgets('shows raw sync artifact presence when artifact is missing',
        (tester) async {
      final repo = InMemorySessionRepository();
      final artifactRepo = InMemorySyncArtifactRepository();
      await repo.saveCommittedSession(_session('s1'));

      await tester.pumpWidget(
        MaterialApp(
          home: SessionDetailScreen(
            sessionUuid: 's1',
            sessionRepository: repo,
            syncArtifactRepository: artifactRepo,
          ),
        ),
      );
      await tester.pumpAndSettle();

      await tester.dragUntilVisible(
        find.byKey(const Key('session-detail-artifact-card')),
        find.byType(ListView),
        const Offset(0, -250),
      );
      await tester.pumpAndSettle();

      expect(find.byKey(const Key('session-detail-artifact-card')), findsOneWidget);
      expect(find.byKey(const Key('session-detail-artifact-present')), findsOneWidget);
      expect(find.text('Artifact present: no'), findsOneWidget);
      expect(find.byKey(const Key('session-detail-artifact-status')), findsOneWidget);
      expect(find.text('Artifact status: not found'), findsOneWidget);
    });

    testWidgets('shows raw sync artifact presence and metadata when artifact exists',
        (tester) async {
      final repo = InMemorySessionRepository();
      final artifactRepo = InMemorySyncArtifactRepository();
      await repo.saveCommittedSession(_session('s1'));
      await artifactRepo.saveArtifact(
        RawSyncArtifact(
          sessionUuid: 's1',
          pathOrBlobRef: 'demo/s1.bin',
          byteLength: 123,
          contentDigest: 'sha256:s1',
          verifiedAt: DateTime.utc(2026, 1, 1),
          committedAt: DateTime.utc(2026, 1, 1, 0, 1),
        ),
      );

      await tester.pumpWidget(
        MaterialApp(
          home: SessionDetailScreen(
            sessionUuid: 's1',
            sessionRepository: repo,
            syncArtifactRepository: artifactRepo,
          ),
        ),
      );
      await tester.pumpAndSettle();

      await tester.dragUntilVisible(
        find.byKey(const Key('session-detail-artifact-card')),
        find.byType(ListView),
        const Offset(0, -250),
      );
      await tester.pumpAndSettle();

      expect(find.text('Artifact present: yes'), findsOneWidget);
      expect(find.text('Artifact status: present'), findsOneWidget);
      expect(find.text('Path/ref: demo/s1.bin'), findsOneWidget);
      expect(find.text('Byte length: 123'), findsOneWidget);
      expect(find.text('Content digest: sha256:s1'), findsOneWidget);
      expect(
        find.byKey(const Key('session-detail-artifact-raw-bytes-available')),
        findsOneWidget,
      );
      expect(find.text('Raw bytes available: no'), findsOneWidget);
      expect(
        find.byKey(const Key('session-detail-parsed-summary-card')),
        findsNothing,
      );
    });

    testWidgets(
        'shows parsed draft session-file summary and event counts when artifact bytes are available',
        (tester) async {
      final repo = InMemorySessionRepository();
      final artifactRepo = InMemorySyncArtifactRepository();
      await repo.saveCommittedSession(_session('s1'));

      final bytes = sessionFileV0ExampleBytes();
      await artifactRepo.saveArtifact(
        RawSyncArtifact(
          sessionUuid: 's1',
          pathOrBlobRef: 'demo/s1.bin',
          byteLength: bytes.length,
          contentDigest: 'draft-golden-session-file-v0',
          committedAt: DateTime.utc(2026, 1, 1),
          rawBytes: bytes,
        ),
      );

      await tester.pumpWidget(
        MaterialApp(
          home: SessionDetailScreen(
            sessionUuid: 's1',
            sessionRepository: repo,
            syncArtifactRepository: artifactRepo,
          ),
        ),
      );
      await tester.pumpAndSettle();

      await tester.dragUntilVisible(
        find.byKey(const Key('session-detail-parsed-summary-card')),
        find.byType(ListView),
        const Offset(0, -250),
      );
      await tester.pumpAndSettle();

      expect(
        find.byKey(const Key('session-detail-parsed-summary-card')),
        findsOneWidget,
      );
      expect(
        find.byKey(const Key('session-detail-parsed-summary-label')),
        findsOneWidget,
      );
      expect(find.textContaining('DRAFT/TBD/NOT FINAL'), findsWidgets);
      expect(find.textContaining('No ML claims'), findsWidgets);
      expect(find.text('Raw bytes available: yes'), findsOneWidget);

      expect(
        tester
            .widget<Text>(find.byKey(const Key('session-detail-parsed-session-uuid')))
            .data,
        'Session UUID: $kSessionFileV0ExampleSessionUuid',
      );
      expect(
        tester
            .widget<Text>(find.byKey(const Key('session-detail-parsed-event-count')))
            .data,
        'Parsed event count: 1',
      );
      expect(
        tester
            .widget<Text>(
              find.byKey(const Key('session-detail-parsed-header-event-count')),
            )
            .data,
        'Header event count: 1',
      );
      expect(
        tester
            .widget<Text>(
              find.byKey(const Key('session-detail-parsed-trailer-event-count')),
            )
            .data,
        'Trailer final event count: 1',
      );
      expect(
        tester
            .widget<Text>(
              find.byKey(const Key('session-detail-parsed-checkpoint-count')),
            )
            .data,
        'Checkpoint count: 1',
      );
    });

    testWidgets('shows not found for missing session', (tester) async {
      final repo = InMemorySessionRepository();

      await tester.pumpWidget(
        MaterialApp(
          home: SessionDetailScreen(
            sessionUuid: 'missing',
            sessionRepository: repo,
          ),
        ),
      );
      await tester.pumpAndSettle();

      expect(find.byKey(const Key('session-detail-not-found')), findsOneWidget);
    });

    testWidgets('handles unreadable artifact gracefully', (tester) async {
      final repo = InMemorySessionRepository();
      await repo.saveCommittedSession(_session('s1'));

      await tester.pumpWidget(
        MaterialApp(
          home: SessionDetailScreen(
            sessionUuid: 's1',
            sessionRepository: repo,
            syncArtifactRepository: _ThrowingSyncArtifactRepository(),
          ),
        ),
      );
      await tester.pumpAndSettle();

      expect(find.text('Session Detail'), findsOneWidget);
      expect(find.byKey(const Key('session-detail-metadata-card')), findsOneWidget);

      await tester.dragUntilVisible(
        find.byKey(const Key('session-detail-artifact-card')),
        find.byType(ListView),
        const Offset(0, -250),
      );
      await tester.pumpAndSettle();

      expect(find.text('Artifact present: no'), findsOneWidget);
      expect(find.text('Artifact status: not found'), findsOneWidget);
    });

    testWidgets('blocks local artifact cleanup when session sync state is unsafe',
        (tester) async {
      final repo = InMemorySessionRepository();
      final artifactRepo = InMemorySyncArtifactRepository();
      await repo.saveCommittedSession(
        _session('s1', syncState: SessionSyncState.transferred),
      );
      await artifactRepo.saveArtifact(
        RawSyncArtifact(
          sessionUuid: 's1',
          pathOrBlobRef: 'demo/s1.bin',
          byteLength: 123,
          contentDigest: 'sha256:s1',
        ),
      );

      await tester.pumpWidget(
        MaterialApp(
          home: SessionDetailScreen(
            sessionUuid: 's1',
            sessionRepository: repo,
            syncArtifactRepository: artifactRepo,
          ),
        ),
      );
      await tester.pumpAndSettle();

      await tester.dragUntilVisible(
        find.byKey(const Key('session-detail-delete-local-artifact')),
        find.byType(ListView),
        const Offset(0, -250),
      );
      await tester.pumpAndSettle();

      final button = tester.widget<OutlinedButton>(
        find.byKey(const Key('session-detail-delete-local-artifact')),
      );
      expect(button.onPressed, isNull);
      expect(
        find.byKey(const Key('session-detail-local-artifact-cleanup-blocked')),
        findsOneWidget,
      );
      expect(await artifactRepo.getArtifact('s1'), isNotNull);
    });

    testWidgets('deletes local artifact from detail screen after confirmation when allowed',
        (tester) async {
      final repo = InMemorySessionRepository();
      final artifactRepo = InMemorySyncArtifactRepository();
      await repo.saveCommittedSession(
        _session('s1', syncState: SessionSyncState.committed),
      );
      await artifactRepo.saveArtifact(
        RawSyncArtifact(
          sessionUuid: 's1',
          pathOrBlobRef: 'demo/s1.bin',
          byteLength: 123,
          contentDigest: 'sha256:s1',
          committedAt: DateTime.utc(2026, 1, 1),
        ),
      );

      await tester.pumpWidget(
        MaterialApp(
          home: SessionDetailScreen(
            sessionUuid: 's1',
            sessionRepository: repo,
            syncArtifactRepository: artifactRepo,
          ),
        ),
      );
      await tester.pumpAndSettle();

      await tester.dragUntilVisible(
        find.byKey(const Key('session-detail-delete-local-artifact')),
        find.byType(ListView),
        const Offset(0, -250),
      );
      await tester.pumpAndSettle();

      await tester.tap(
        find.byKey(const Key('session-detail-delete-local-artifact')),
      );
      await tester.pumpAndSettle();

      expect(
        find.byKey(const Key('session-detail-delete-local-artifact-dialog')),
        findsOneWidget,
      );
      await tester.tap(
        find.byKey(const Key('session-detail-confirm-delete-local-artifact')),
      );
      await tester.pumpAndSettle();

      expect(await artifactRepo.getArtifact('s1'), isNull);
      expect(find.text('Deleted local artifact for s1.'), findsOneWidget);

      await tester.dragUntilVisible(
        find.byKey(const Key('session-detail-artifact-card')),
        find.byType(ListView),
        const Offset(0, -250),
      );
      await tester.pumpAndSettle();

      expect(find.text('Artifact present: no'), findsOneWidget);
      expect(
        find.byKey(const Key('session-detail-delete-local-artifact')),
        findsNothing,
      );
    });

    testWidgets('prepares local export and shows privacy labels', (tester) async {
      final repo = InMemorySessionRepository();
      final exportService = _FakeSessionExportService();
      await repo.saveCommittedSession(_session('s1'));

      await tester.pumpWidget(
        MaterialApp(
          home: SessionDetailScreen(
            sessionUuid: 's1',
            sessionRepository: repo,
            exportService: exportService,
          ),
        ),
      );
      await tester.pumpAndSettle();

      expect(find.byKey(const Key('session-detail-export-button')), findsOneWidget);
      await tester.tap(find.byKey(const Key('session-detail-export-button')));
      await tester.pumpAndSettle();

      expect(exportService.lastReport, isNotNull);
      expect(exportService.lastReport!.session.sessionUuid, 's1');
      expect(find.byKey(const Key('session-detail-export-dialog')), findsOneWidget);
      expect(
        find.byKey(const Key('session-detail-export-no-cloud-label')),
        findsOneWidget,
      );
      expect(find.textContaining('No cloud upload'), findsWidgets);
      expect(find.textContaining('Local-only export'), findsWidgets);
      expect(
        find.byKey(const Key('session-detail-export-output-path')),
        findsOneWidget,
      );
      expect(
        find.text('Output path: /tmp/paddle-export/s1'),
        findsOneWidget,
      );
      expect(
        find.byKey(const Key('session-detail-export-privacy-labels')),
        findsOneWidget,
      );
      expect(find.textContaining('Local-only export'), findsWidgets);
    });
  });
}
