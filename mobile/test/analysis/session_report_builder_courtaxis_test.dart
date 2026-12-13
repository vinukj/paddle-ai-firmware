import 'dart:io';
import 'dart:typed_data';

import 'package:flutter_test/flutter_test.dart';
import 'package:paddle_mobile/analysis/session_report_builder.dart';
import 'package:paddle_mobile/data/repositories/in_memory_session_repository.dart';
import 'package:paddle_mobile/data/repositories/local_court_axis_repository.dart';
import 'package:paddle_mobile/domain/entities/candidate_event.dart';
import 'package:paddle_mobile/domain/entities/session.dart';

Session _session(String uuid, {int start = 1000, SessionSyncState state = SessionSyncState.committed}) {
  return Session(
    sessionUuid: uuid,
    deviceId: 'dev-1',
    playerId: 'player-1',
    setupId: 'setup-1',
    sport: 'padel',
    startMonoMs: start,
    endMonoMs: start + 5000,
    wallClockAnchor: DateTime.utc(2026, 1, 1, 10),
    firmwareVersion: '0.1.0',
    protocolVersion: 'v0-draft',
    schemaVersion: 0,
    eventCount: 2,
    expectedBytes: 128,
    digest: 'digest-$uuid',
    integrityStatus: 'verified',
    syncState: state,
  );
}

CandidateEvent _event(String uuid, int seq, {required int startMs, required double intensity, bool crcOk = true, int peakGyro = 10000}) {
  return CandidateEvent(
    deviceId: 'dev-1',
    sessionUuid: uuid,
    eventSeq: seq,
    startMs: startMs,
    durationMs: 100,
    schemaVersion: 0,
    qualityFlags: 0,
    crcOk: crcOk,
    rawBytes: Uint8List.fromList([seq]),
    decodedFeatures: {
      'peak_accel_x_mg': 1000 + seq * 100,
      'peak_gyro_x_mdps': peakGyro,
      'intensity_proxy': intensity,
      'jerk_proxy': 1000.0,
    },
  );
}

void main() {
  group('SessionReportBuilder CourtAxis summary/baseline', () {
    test('builds session summary and persists it when courtAxisRepository is wired', () async {
      final tempDir = Directory.systemTemp.createTempSync('courtaxis_builder_');
      addTearDown(() {
        if (tempDir.existsSync()) tempDir.deleteSync(recursive: true);
      });
      final sessionRepo = InMemorySessionRepository();
      final courtAxisRepo = LocalCourtAxisRepository(baseDir: tempDir);
      await sessionRepo.saveCommittedSession(_session('s1'));
      await sessionRepo.saveCandidateEvents([
        _event('s1', 1, startMs: 0, intensity: 2.0, peakGyro: 8000),
        _event('s1', 2, startMs: 1000, intensity: 4.0, peakGyro: 12000),
      ]);

      final builder = SessionReportBuilder(
        sessionRepository: sessionRepo,
        courtAxisRepository: courtAxisRepo,
      );
      final report = await builder.build('s1');

      expect(report, isNotNull);
      expect(report!.sessionSummary, isNotNull);
      final summary = report.sessionSummary!;
      expect(summary.totalDetectedHits, 2);
      expect(summary.acceptedHits, 2);
      expect(summary.rejectedHits, 0);
      expect(summary.hitsPerMinute, greaterThan(0));
      expect(summary.workloadProxy, closeTo(6.0, 0.001));
      expect(summary.momentumQuarterScores, hasLength(4));
      expect(summary.intensityBins['medium'], 2);
      expect(summary.strokeBreakdown, isEmpty);
      expect(summary.averageHeartRateBpm, isNull);
      expect(summary.caloriesKcal, isNull);
      expect(summary.unavailableFields, contains('strokeClassification'));
      expect(summary.unavailableFields, contains('heartRate'));
      expect(summary.unavailableFields, contains('uwbPosition'));
      expect(summary.unavailableFields, contains('ballOutcome'));

      final persisted = await courtAxisRepo.getSessionSummary('s1');
      expect(persisted, isNotNull);
      expect(persisted!.sessionUuid, 's1');
      expect(persisted.totalDetectedHits, 2);
      expect(persisted.workloadProxy, closeTo(6.0, 0.001));
    });

    test('computes deterministic self-comparison baseline from other committed sessions', () async {
      final sessionRepo = InMemorySessionRepository();
      // Baseline session
      await sessionRepo.saveCommittedSession(_session('base', start: 100));
      await sessionRepo.saveCandidateEvents([
        _event('base', 1, startMs: 0, intensity: 1.0, peakGyro: 5000),
        _event('base', 2, startMs: 1000, intensity: 1.0, peakGyro: 5000),
      ]);
      // Current session (stronger)
      await sessionRepo.saveCommittedSession(_session('s2', start: 2000));
      await sessionRepo.saveCandidateEvents([
        _event('s2', 1, startMs: 0, intensity: 4.0, peakGyro: 12000),
        _event('s2', 2, startMs: 1000, intensity: 4.0, peakGyro: 12000),
      ]);

      final report = await SessionReportBuilder(sessionRepository: sessionRepo).build('s2');
      expect(report, isNotNull);
      expect(report!.baselineComparison, isNotNull);
      final b = report.baselineComparison!;
      expect(b.baselineSessionCount, 1);
      expect(b.workloadProxyDelta, greaterThan(0));
      expect(b.peakIntensityDelta, greaterThan(0));
      expect(b.baselineLabel, contains('local'));
      expect(report.qualityCaveats.any((c) => c.contains('Baseline comparison')), isTrue);
    });
  });
}
