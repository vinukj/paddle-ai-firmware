import 'dart:typed_data';

import 'package:flutter/material.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:paddle_mobile/analysis/session_report.dart';
import 'package:paddle_mobile/data/repositories/in_memory_session_repository.dart';
import 'package:paddle_mobile/data/repositories/in_memory_sync_artifact_repository.dart';
import 'package:paddle_mobile/domain/entities/candidate_event.dart';
import 'package:paddle_mobile/domain/entities/raw_sync_artifact.dart';
import 'package:paddle_mobile/domain/entities/session.dart';
import 'package:paddle_mobile/domain/repositories/sync_artifact_repository.dart';
import 'package:paddle_mobile/export/session_export_models.dart';
import 'package:paddle_mobile/export/session_export_service.dart';
import 'package:paddle_mobile/presentation/screens/debug_ble_sync_demo_screen.dart';
import 'package:paddle_mobile/presentation/screens/session_report_screen.dart';

Session _session(String uuid) {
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
    syncState: SessionSyncState.committed,
  );
}

CandidateEvent _event(int seq, {bool crcOk = true, int qualityFlags = 0}) {
  return CandidateEvent(
    deviceId: 'dev-1',
    sessionUuid: 's1',
    eventSeq: seq,
    startMs: seq * 100,
    durationMs: 50,
    schemaVersion: 0,
    qualityFlags: qualityFlags,
    crcOk: crcOk,
    rawBytes: Uint8List.fromList(<int>[seq]),
  );
}

class _ThrowingSyncArtifactRepository implements SyncArtifactRepository {
  @override
  Future<void> deleteArtifact(String sessionUuid) async {}

  @override
  Future<RawSyncArtifact?> getArtifact(String sessionUuid) async {
    throw StateError('artifact missing');
  }

  @override
  Future<List<RawSyncArtifact>> listArtifacts() async => <RawSyncArtifact>[];

  @override
  Future<void> saveArtifact(RawSyncArtifact artifact) async {}
}

class _FakeSessionExportService implements SessionExportService {
  SessionReport? lastReport;
  SessionExportBundle? bundle;

  @override
  Future<SessionExportBundle> prepareSessionExport(SessionReport report) async {
    lastReport = report;
    return bundle ??
        SessionExportBundle(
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
  group('SessionReportScreen', () {
    testWidgets('renders deterministic report skeleton with pending validation label',
        (tester) async {
      final repo = InMemorySessionRepository();
      await repo.saveCommittedSession(_session('s1'));
      await repo.saveCandidateEvents(<CandidateEvent>[
        _event(1),
        _event(2, qualityFlags: 1),
      ]);

      await tester.pumpWidget(
        MaterialApp(
          home: SessionReportScreen(
            sessionUuid: 's1',
            sessionRepository: repo,
          ),
        ),
      );
      await tester.pumpAndSettle();

      expect(find.text('Session Report'), findsOneWidget);
      expect(find.byKey(const Key('pending-validation-banner')), findsOneWidget);
      expect(find.byKey(const Key('pending-validation-label')), findsOneWidget);
      expect(find.byKey(const Key('no-ml-claims-label')), findsOneWidget);
      expect(find.textContaining('No ML claims'), findsOneWidget);
      expect(find.textContaining('Pending validation'), findsWidgets);
      await tester.dragUntilVisible(
        find.textContaining('Sync state: committed'),
        find.byType(ListView),
        const Offset(0, -200),
      );
      await tester.pumpAndSettle();
      expect(find.textContaining('Sync state: committed'), findsOneWidget);
      await tester.dragUntilVisible(
        find.text('Deterministic counts'),
        find.byType(ListView),
        const Offset(0, -200),
      );
      await tester.pumpAndSettle();
      expect(find.text('Candidate events: 2'), findsOneWidget);
      expect(find.text('CRC-OK events: 2'), findsOneWidget);
      expect(find.text('Quality-flagged events: 1'), findsOneWidget);
      await tester.dragUntilVisible(
        find.text('Metrics (deterministic)'),
        find.byType(ListView),
        const Offset(0, -200),
      );
      await tester.pumpAndSettle();
      expect(find.textContaining('sample: 2/'), findsWidgets);
    });

    testWidgets('shows not found for missing session', (tester) async {
      final repo = InMemorySessionRepository();

      await tester.pumpWidget(
        MaterialApp(
          home: SessionReportScreen(
            sessionUuid: 'missing',
            sessionRepository: repo,
          ),
        ),
      );
      await tester.pumpAndSettle();

      expect(find.text('Session not found.'), findsOneWidget);
    });

    testWidgets('handles missing/unreadable artifact gracefully', (tester) async {
      final repo = InMemorySessionRepository();
      await repo.saveCommittedSession(_session('s1'));
      await repo.saveCandidateEvents(<CandidateEvent>[_event(1)]);

      await tester.pumpWidget(
        MaterialApp(
          home: SessionReportScreen(
            sessionUuid: 's1',
            sessionRepository: repo,
            syncArtifactRepository: _ThrowingSyncArtifactRepository(),
          ),
        ),
      );
      await tester.pumpAndSettle();

      expect(find.text('Session Report'), findsOneWidget);
      expect(find.byKey(const Key('pending-validation-banner')), findsOneWidget);
      await tester.dragUntilVisible(
        find.byKey(const Key('raw-sync-artifact-card')),
        find.byType(ListView),
        const Offset(0, -200),
      );
      await tester.pumpAndSettle();
      expect(find.textContaining('Artifact status: not found'), findsOneWidget);
    });

    testWidgets('shows parsed session-file summary when raw sync artifact is available',
        (tester) async {
      final repo = InMemorySessionRepository();
      final artifactRepo = InMemorySyncArtifactRepository();
      await repo.saveCommittedSession(_session('s1'));
      await repo.saveCandidateEvents(<CandidateEvent>[_event(1)]);

      final bytes = sessionFileV0ExampleBytes();
      await artifactRepo.saveArtifact(
        RawSyncArtifact(
          sessionUuid: 's1',
          pathOrBlobRef: 'debug/s1.bin',
          byteLength: bytes.length,
          contentDigest: 'draft-golden-session-file-v0',
          committedAt: DateTime.utc(2026, 1, 1),
          rawBytes: bytes,
        ),
      );

      await tester.pumpWidget(
        MaterialApp(
          home: SessionReportScreen(
            sessionUuid: 's1',
            sessionRepository: repo,
            syncArtifactRepository: artifactRepo,
          ),
        ),
      );
      await tester.pumpAndSettle();

      await tester.dragUntilVisible(
        find.byKey(const Key('raw-sync-artifact-card')),
        find.byType(ListView),
        const Offset(0, -200),
      );
      await tester.pumpAndSettle();
      expect(find.byKey(const Key('raw-sync-artifact-card')), findsOneWidget);
      expect(find.textContaining('Artifact status: present'), findsOneWidget);

      await tester.dragUntilVisible(
        find.byKey(const Key('parsed-session-file-summary-card')),
        find.byType(ListView),
        const Offset(0, -200),
      );
      await tester.pumpAndSettle();

      expect(
        find.byKey(const Key('parsed-session-file-summary-card')),
        findsOneWidget,
      );
      expect(
        find.byKey(const Key('parsed-session-file-summary-label')),
        findsOneWidget,
      );
      expect(
        find.textContaining('DRAFT/TBD/NOT FINAL'),
        findsWidgets,
      );
      expect(
        tester
            .widget<Text>(
              find.byKey(const Key('parsed-session-file-session-uuid')),
            )
            .data,
        'Session UUID: $kSessionFileV0ExampleSessionUuid',
      );
      expect(
        tester
            .widget<Text>(find.byKey(const Key('parsed-session-file-event-count')))
            .data,
        'Parsed event count: 1',
      );
      expect(
        tester
            .widget<Text>(
              find.byKey(const Key('parsed-session-file-header-event-count')),
            )
            .data,
        'Header event count: 1',
      );
      expect(
        tester
            .widget<Text>(
              find.byKey(const Key('parsed-session-file-trailer-event-count')),
            )
            .data,
        'Trailer final event count: 1',
      );
      expect(
        tester
            .widget<Text>(
              find.byKey(const Key('parsed-session-file-checkpoint-count')),
            )
            .data,
        'Checkpoint count: 1',
      );
      expect(
        tester
            .widget<Text>(
              find.byKey(
                const Key('parsed-session-file-all-frame-payload-crc-valid'),
              ),
            )
            .data,
        'All frame payload CRCs valid: yes',
      );
    });

    testWidgets(
        'does not show parsed session-file summary when raw artifact has no bytes',
        (tester) async {
      final repo = InMemorySessionRepository();
      final artifactRepo = InMemorySyncArtifactRepository();
      await repo.saveCommittedSession(_session('s1'));
      await repo.saveCandidateEvents(<CandidateEvent>[_event(1)]);

      await artifactRepo.saveArtifact(
        RawSyncArtifact(
          sessionUuid: 's1',
          pathOrBlobRef: 'debug/s1.bin',
          byteLength: 322,
          contentDigest: 'digest',
          committedAt: DateTime.utc(2026, 1, 1),
          rawBytes: null,
        ),
      );

      await tester.pumpWidget(
        MaterialApp(
          home: SessionReportScreen(
            sessionUuid: 's1',
            sessionRepository: repo,
            syncArtifactRepository: artifactRepo,
          ),
        ),
      );
      await tester.pumpAndSettle();

      await tester.dragUntilVisible(
        find.byKey(const Key('raw-sync-artifact-card')),
        find.byType(ListView),
        const Offset(0, -200),
      );
      await tester.pumpAndSettle();
      expect(find.textContaining('Artifact status: present'), findsOneWidget);
      expect(
        find.byKey(const Key('parsed-session-file-summary-card')),
        findsNothing,
      );
    });

    testWidgets('prepares local export and shows privacy labels', (tester) async {
      final repo = InMemorySessionRepository();
      await repo.saveCommittedSession(_session('s1'));
      await repo.saveCandidateEvents(<CandidateEvent>[_event(1)]);
      final exportService = _FakeSessionExportService();

      await tester.pumpWidget(
        MaterialApp(
          home: SessionReportScreen(
            sessionUuid: 's1',
            sessionRepository: repo,
            exportService: exportService,
          ),
        ),
      );
      await tester.pumpAndSettle();

      expect(find.byKey(const Key('session-report-export-button')), findsOneWidget);
      await tester.tap(find.byKey(const Key('session-report-export-button')));
      await tester.pumpAndSettle();

      expect(exportService.lastReport, isNotNull);
      expect(exportService.lastReport!.session.sessionUuid, 's1');
      expect(find.byKey(const Key('session-report-export-dialog')), findsOneWidget);
      expect(
        find.byKey(const Key('session-report-export-no-cloud-label')),
        findsOneWidget,
      );
      expect(find.textContaining('No cloud upload'), findsWidgets);
      expect(find.textContaining('Local-only export'), findsWidgets);
      expect(
        find.byKey(const Key('session-report-export-output-path')),
        findsOneWidget,
      );
      expect(
        find.text('Output path: /tmp/paddle-export/s1'),
        findsOneWidget,
      );
      expect(
        find.byKey(const Key('session-report-export-privacy-labels')),
        findsOneWidget,
      );
      expect(find.textContaining('Local-only export'), findsWidgets);
      expect(
        find.byKey(const Key('session-report-export-parsed-summary-status')),
        findsOneWidget,
      );
      expect(
        find.text('Parsed draft session-file summary: Not included'),
        findsOneWidget,
      );
      expect(
        find.byKey(const Key('session-report-export-files')),
        findsOneWidget,
      );
      expect(find.textContaining('export_metadata'), findsOneWidget);
    });

    testWidgets(
        'shows parsed draft session-file summary included status in export dialog',
        (tester) async {
      final repo = InMemorySessionRepository();
      final artifactRepo = InMemorySyncArtifactRepository();
      await repo.saveCommittedSession(_session('s1'));
      await repo.saveCandidateEvents(<CandidateEvent>[_event(1)]);

      final bytes = sessionFileV0ExampleBytes();
      await artifactRepo.saveArtifact(
        RawSyncArtifact(
          sessionUuid: 's1',
          pathOrBlobRef: 'debug/s1.bin',
          byteLength: bytes.length,
          contentDigest: 'draft-golden-session-file-v0',
          committedAt: DateTime.utc(2026, 1, 1),
          rawBytes: bytes,
        ),
      );

      final exportService = _FakeSessionExportService()
        ..bundle = SessionExportBundle(
          sessionUuid: 's1',
          outputDirectoryPath: '/tmp/paddle-export/s1',
          metadata: SessionExportMetadata(
            formatVersion: 'session-export-v1',
            sessionUuid: 's1',
            createdAtIso8601: '2026-01-02T03:04:05.000Z',
            privacyLabels: const <ExportPrivacyLabel>[
              ExportPrivacyLabel.localOnlyNoCloudUpload,
              ExportPrivacyLabel.containsSessionMetadata,
              ExportPrivacyLabel.containsRawArtifactMetadata,
              ExportPrivacyLabel.containsParsedDraftSessionFileSummary,
              ExportPrivacyLabel.reviewBeforeSharing,
            ],
            reportIncluded: true,
            artifactMetadataIncluded: true,
            rawArtifactBytesIncluded: false,
            parsedDraftSessionFileSummaryIncluded: true,
            artifactPresent: true,
            artifactByteLength: bytes.length,
            artifactContentDigest: 'draft-golden-session-file-v0',
          ),
          files: const <SessionExportFile>[
            SessionExportFile(
              kind: 'export_metadata',
              path: '/tmp/paddle-export/s1/export_metadata.json',
              byteLength: 10,
            ),
            SessionExportFile(
              kind: 'session_report_summary',
              path: '/tmp/paddle-export/s1/session_report_summary.json',
              byteLength: 20,
            ),
            SessionExportFile(
              kind: 'parsed_draft_session_file_summary',
              path:
                  '/tmp/paddle-export/s1/parsed_draft_session_file_summary.json',
              byteLength: 30,
            ),
          ],
        );

      await tester.pumpWidget(
        MaterialApp(
          home: SessionReportScreen(
            sessionUuid: 's1',
            sessionRepository: repo,
            syncArtifactRepository: artifactRepo,
            exportService: exportService,
          ),
        ),
      );
      await tester.pumpAndSettle();

      await tester.tap(find.byKey(const Key('session-report-export-button')));
      await tester.pumpAndSettle();

      expect(find.byKey(const Key('session-report-export-dialog')), findsOneWidget);
      expect(
        find.text('Parsed draft session-file summary: Included'),
        findsOneWidget,
      );
      expect(
        find.byKey(const Key('session-report-export-parsed-summary-status')),
        findsOneWidget,
      );
      expect(
        find.textContaining('parsed_draft_session_file_summary'),
        findsOneWidget,
      );
      expect(
        find.textContaining(
          'Contains parsed draft/TBD session-file summary',
        ),
        findsOneWidget,
      );
    });
  });
}
