import 'dart:typed_data';

import 'package:flutter_test/flutter_test.dart';
import 'package:paddle_mobile/analysis/session_report_builder.dart';
import 'package:paddle_mobile/data/repositories/in_memory_session_repository.dart';
import 'package:paddle_mobile/domain/entities/candidate_event.dart';
import 'package:paddle_mobile/domain/entities/session.dart';
import 'package:paddle_mobile/domain/entities/session_metric.dart';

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
        expect(metric.evidenceClass, EvidenceClass.measured);
        expect(metric.formulaOrModelVersion, 'session-report-skeleton-v1');
        expect(metric.denominator, 2);
        expect(metric.sampleCount, lessThanOrEqualTo(metric.denominator));
      }
      expect(
        report.metrics.map((m) => m.metricName),
        containsAll(<String>[
          'Candidate events',
          'CRC-OK events',
          'Quality-flagged events',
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
  });
}
