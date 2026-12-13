import 'dart:typed_data';

import 'package:flutter_test/flutter_test.dart';
import 'package:paddle_mobile/analysis/session_report_builder.dart';
import 'package:paddle_mobile/data/repositories/in_memory_session_repository.dart';
import 'package:paddle_mobile/data/repositories/in_memory_sync_artifact_repository.dart';
import 'package:paddle_mobile/domain/entities/candidate_event.dart';
import 'package:paddle_mobile/domain/entities/raw_sync_artifact.dart';
import 'package:paddle_mobile/domain/entities/session.dart';
import 'package:paddle_mobile/domain/entities/session_metric.dart';
import 'package:paddle_mobile/domain/repositories/sync_artifact_repository.dart';

Session _session({
  String uuid = 's1',
  SessionSyncState syncState = SessionSyncState.committed,
  String integrityStatus = 'verified',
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
    eventCount: 3,
    expectedBytes: 1024,
    digest: 'digest',
    integrityStatus: integrityStatus,
    syncState: syncState,
  );
}

CandidateEvent _event({
  required int seq,
  bool crcOk = true,
  int qualityFlags = 0,
}) {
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
    throw StateError('artifact store unavailable');
  }

  @override
  Future<List<RawSyncArtifact>> listArtifacts() async => <RawSyncArtifact>[];

  @override
  Future<void> saveArtifact(RawSyncArtifact artifact) async {}
}

void main() {
  group('SessionReportBuilder', () {
    test('builds deterministic skeleton from committed session and events', () async {
      final repo = InMemorySessionRepository();
      await repo.saveCommittedSession(_session());
      await repo.saveCandidateEvents(<CandidateEvent>[
        _event(seq: 1),
        _event(seq: 2, qualityFlags: 0x02),
        _event(seq: 3, crcOk: false),
      ]);

      final builder = SessionReportBuilder(sessionRepository: repo);
      final report = await builder.build('s1');

      expect(report, isNotNull);
      expect(report!.session.sessionUuid, 's1');
      expect(report.candidateEventCount, 3);
      expect(report.crcOkCount, 2);
      expect(report.crcFailedCount, 1);
      expect(report.qualityFlaggedEventCount, 1);
      expect(report.usableEventCount, 2);
      expect(report.isPendingValidation, isTrue);
      expect(report.pendingValidationLabel, contains('Pending validation'));
      expect(report.pendingValidationLabel.toLowerCase(), contains('no ml'));
      expect(report.qualityCaveats, contains(contains('CRC')));
      expect(report.qualityCaveats, contains(contains('quality flags')));
    });

    test('includes measured metrics with denominators and evidence class', () async {
      final repo = InMemorySessionRepository();
      await repo.saveCommittedSession(_session());
      await repo.saveCandidateEvents(<CandidateEvent>[
        _event(seq: 1),
        _event(seq: 2),
      ]);

      final report = await SessionReportBuilder(sessionRepository: repo).build('s1');

      expect(report, isNotNull);
      expect(report!.metrics, isNotEmpty);
      for (final metric in report.metrics) {
        expect(
          metric.evidenceClass,
          anyOf(EvidenceClass.measured, EvidenceClass.proxy),
        );
        expect(metric.formulaOrModelVersion, isNotEmpty);
        expect(metric.denominator, 2);
        expect(metric.sampleCount, lessThanOrEqualTo(metric.denominator));
      }
      expect(
        report.metrics.map((m) => m.metricName),
        containsAll(<String>[
          'Candidate events (ball-hit candidates)',
          'Accepted (CRC OK) events',
          'Quality-flagged events',
          'Avg peak acceleration',
          'Avg motion intensity (proxy)',
        ]),
      );
    });

    test('marks provisional caveats for non-committed/unverified sessions', () async {
      final repo = InMemorySessionRepository();
      await repo.saveCommittedSession(
        _session(
          syncState: SessionSyncState.transferred,
          integrityStatus: 'transferred',
        ),
      );

      final report = await SessionReportBuilder(sessionRepository: repo).build('s1');

      expect(report, isNotNull);
      expect(report!.qualityCaveats, contains(contains('provisional')));
      expect(report.qualityCaveats, contains(contains('Integrity status')));
      expect(report.qualityCaveats, contains(contains('No candidate events')));
      expect(report.isPendingValidation, isTrue);
    });

    test('returns null for missing session', () async {
      final repo = InMemorySessionRepository();
      final report = await SessionReportBuilder(sessionRepository: repo).build('missing');
      expect(report, isNull);
    });

    test('deterministic report uses committed repo data', () async {
      final repo = InMemorySessionRepository();
      await repo.saveCommittedSession(_session());
      await repo.saveCandidateEvents(<CandidateEvent>[
        _event(seq: 2, qualityFlags: 1),
        _event(seq: 1),
      ]);

      final builder = SessionReportBuilder(sessionRepository: repo);
      final a = await builder.build('s1');
      final b = await builder.build('s1');

      expect(a, isNotNull);
      expect(b, isNotNull);
      expect(a!.candidateEventCount, b!.candidateEventCount);
      expect(a.crcOkCount, b.crcOkCount);
      expect(a.qualityFlaggedEventCount, b.qualityFlaggedEventCount);
      expect(a.metrics.length, b.metrics.length);
      for (var i = 0; i < a.metrics.length; i++) {
        expect(a.metrics[i].metricName, b.metrics[i].metricName);
        expect(a.metrics[i].value, b.metrics[i].value);
        expect(a.metrics[i].denominator, b.metrics[i].denominator);
        expect(a.metrics[i].sampleCount, b.metrics[i].sampleCount);
        expect(a.metrics[i].evidenceClass, b.metrics[i].evidenceClass);
      }

      // Report reflects committed repository data updates.
      await repo.saveCandidateEvents(<CandidateEvent>[_event(seq: 3)]);
      final c = await builder.build('s1');
      expect(c, isNotNull);
      expect(c!.candidateEventCount, 3);
    });

    test('includes raw sync artifact from committed artifact store when available',
        () async {
      final repo = InMemorySessionRepository();
      final artifactRepo = InMemorySyncArtifactRepository();
      await repo.saveCommittedSession(_session());
      await repo.saveCandidateEvents(<CandidateEvent>[_event(seq: 1)]);
      final artifact = RawSyncArtifact(
        sessionUuid: 's1',
        pathOrBlobRef: 'artifacts/s1.bin',
        byteLength: 256,
        contentDigest: 'sha256:s1',
        verifiedAt: DateTime.utc(2026, 1, 1),
        committedAt: DateTime.utc(2026, 1, 1, 0, 1),
      );
      await artifactRepo.saveArtifact(artifact);

      final builder = SessionReportBuilder(
        sessionRepository: repo,
        syncArtifactRepository: artifactRepo,
      );
      final report = await builder.build('s1');

      expect(report, isNotNull);
      expect(report!.rawSyncArtifact, isNotNull);
      expect(report.hasRawSyncArtifact, isTrue);
      expect(report.rawSyncArtifact!.pathOrBlobRef, 'artifacts/s1.bin');
      expect(report.rawSyncArtifact!.byteLength, 256);
      expect(report.isPendingValidation, isTrue);
      expect(
        report.qualityCaveats.any((c) => c.contains('No raw sync artifact reference')),
        isFalse,
      );
    });

    test('buildFromSessionAndEvents accepts raw sync artifact cleanly', () {
      final session = _session();
      final artifact = RawSyncArtifact(
        sessionUuid: session.sessionUuid,
        pathOrBlobRef: 'ref.bin',
        byteLength: 64,
        contentDigest: 'digest',
        committedAt: DateTime.utc(2026, 1, 2),
      );
      final report = SessionReportBuilder(sessionRepository: InMemorySessionRepository())
          .buildFromSessionAndEvents(
        session: session,
        events: <CandidateEvent>[_event(seq: 1)],
        rawSyncArtifact: artifact,
      );

      expect(report.rawSyncArtifact, same(artifact));
      expect(report.isPendingValidation, isTrue);
      expect(report.pendingValidationLabel.toLowerCase(), contains('no ml'));
    });

    test('handles missing/unreadable artifact gracefully', () async {
      final repo = InMemorySessionRepository();
      await repo.saveCommittedSession(_session());
      await repo.saveCandidateEvents(<CandidateEvent>[_event(seq: 1)]);

      final builder = SessionReportBuilder(
        sessionRepository: repo,
        syncArtifactRepository: _ThrowingSyncArtifactRepository(),
      );

      final report = await builder.build('s1');

      expect(report, isNotNull);
      expect(report!.rawSyncArtifact, isNull);
      expect(report.hasRawSyncArtifact, isFalse);
      expect(
        report.qualityCaveats.any((c) => c.contains('No raw sync artifact reference')),
        isTrue,
      );
    });
  });
}
