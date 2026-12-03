import 'dart:typed_data';

import 'package:flutter/material.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:paddle_mobile/data/repositories/in_memory_session_repository.dart';
import 'package:paddle_mobile/domain/entities/candidate_event.dart';
import 'package:paddle_mobile/domain/entities/raw_sync_artifact.dart';
import 'package:paddle_mobile/domain/entities/session.dart';
import 'package:paddle_mobile/domain/repositories/sync_artifact_repository.dart';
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
      expect(find.textContaining('Sync state: committed'), findsOneWidget);
      expect(find.byKey(const Key('pending-validation-banner')), findsOneWidget);
      expect(find.byKey(const Key('pending-validation-label')), findsOneWidget);
      expect(find.byKey(const Key('no-ml-claims-label')), findsOneWidget);
      expect(find.textContaining('No ML claims'), findsOneWidget);
      expect(find.textContaining('Pending validation'), findsWidgets);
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
      expect(find.textContaining('session-report-skeleton-v1'), findsWidgets);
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
      expect(find.textContaining('Artifact status: not found'), findsOneWidget);
      expect(find.byKey(const Key('pending-validation-banner')), findsOneWidget);
    });
  });
}
