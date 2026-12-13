import 'dart:io';

import 'package:flutter_test/flutter_test.dart';
import 'package:paddle_mobile/data/repositories/local_court_axis_repository.dart';
import 'package:paddle_mobile/domain/entities/device_hardware_state.dart';
import 'package:paddle_mobile/domain/entities/pending_device_session.dart';
import 'package:paddle_mobile/domain/entities/player_profile.dart';
import 'package:paddle_mobile/domain/entities/racket_calibration.dart';
import 'package:paddle_mobile/domain/entities/session.dart';
import 'package:paddle_mobile/domain/entities/session_summary.dart';
import 'package:paddle_mobile/domain/entities/user_feedback_correction.dart';

void main() {
  group('LocalCourtAxisRepository', () {
    late Directory tempDir;
    late LocalCourtAxisRepository repo;

    setUp(() {
      tempDir = Directory.systemTemp.createTempSync('courtaxis_repo_');
      repo = LocalCourtAxisRepository(baseDir: tempDir);
    });

    tearDown(() {
      if (tempDir.existsSync()) tempDir.deleteSync(recursive: true);
    });

    test('persists and loads player profile', () async {
      final profile = PlayerProfile(
        id: 'p1',
        displayName: 'Alex',
        dominantHand: 'right',
        sports: const ['padel'],
        skillLevelOrGoal: 'intermediate',
        unitPreference: 'metric',
        heightCm: 180,
        profileCompleteness: PlayerProfile.computeCompleteness(
          displayName: 'Alex',
          dominantHand: 'right',
          sports: const ['padel'],
          skillLevelOrGoal: 'intermediate',
          unitPreference: 'metric',
          heightCm: 180,
        ),
      );
      await repo.savePlayerProfile(profile);
      final loaded = await repo.getPlayerProfile('p1');
      expect(loaded, isNotNull);
      expect(loaded!.displayName, 'Alex');
      expect(loaded.dominantHand, 'right');
      expect(loaded.profileCompleteness, closeTo(6 / 8, 0.001));
      expect((await repo.listPlayerProfiles()).map((e) => e.id), ['p1']);
    });

    test('persists and loads device hardware state', () async {
      const state = DeviceHardwareState(
        deviceId: 'dev-1',
        firmwareVersion: '0.2.0',
        batteryPercent: 73,
        batteryCharging: false,
        rssiDbm: -55,
        connectionState: 'connected',
      );
      await repo.saveDeviceHardwareState(state);
      final loaded = await repo.getDeviceHardwareState('dev-1');
      expect(loaded, isNotNull);
      expect(loaded!.batteryPercent, 73);
      expect(loaded.hasRealBattery, isTrue);
      expect(loaded.hasRealSignal, isTrue);
      expect(loaded.firmwareVersion, '0.2.0');
    });

    test('persists and loads racket calibration', () async {
      final cal = RacketCalibration(
        calibrationId: 'cal-1',
        deviceId: 'dev-1',
        playerId: 'p1',
        mountingProfile: 'handle-top',
        axisMap: const {'x': 1, 'y': 2, 'z': 3},
        calibratedAt: DateTime.utc(2026, 1, 1),
        qualityScore: 0.92,
        status: 'valid',
      );
      await repo.saveRacketCalibration(cal);
      final loaded = await repo.getRacketCalibration('cal-1');
      expect(loaded, isNotNull);
      expect(loaded!.isValid, isTrue);
      expect(loaded.axisMap['x'], 1);
      expect((await repo.listRacketCalibrations(deviceId: 'dev-1')).single.calibrationId, 'cal-1');
    });

    test('persists and loads pending device sessions', () async {
      final pending = PendingDeviceSession(
        deviceId: 'dev-1',
        sessionUuid: 's1',
        syncState: SessionSyncState.transferring,
        expectedBytes: 1000,
        receivedBytes: 250,
        discoveredAt: DateTime.utc(2026, 1, 2),
      );
      await repo.savePendingDeviceSession(pending);
      final loaded = await repo.getPendingDeviceSession('dev-1', 's1');
      expect(loaded, isNotNull);
      expect(loaded!.transferProgress, closeTo(0.25, 0.001));
      expect(loaded.syncState, SessionSyncState.transferring);
      final list = await repo.listPendingDeviceSessions(deviceId: 'dev-1');
      expect(list, hasLength(1));
    });

    test('persists and loads user feedback corrections', () async {
      final c1 = UserFeedbackCorrection(
        candidateEventKey: 'dev:s1:1',
        originalPrediction: 'unknown',
        correctedLabel: 'forehand',
        createdAt: DateTime.utc(2026, 1, 1),
        reason: 'coach review',
      );
      final c2 = UserFeedbackCorrection(
        candidateEventKey: 'dev:s1:1',
        originalPrediction: 'unknown',
        correctedLabel: 'smash',
        createdAt: DateTime.utc(2026, 1, 2),
      );
      await repo.saveUserFeedbackCorrection(c1);
      await repo.saveUserFeedbackCorrection(c2);
      final list = await repo.listUserFeedbackCorrections('dev:s1:1');
      expect(list, hasLength(2));
      expect(list.first.correctedLabel, 'forehand');
      expect(list.last.correctedLabel, 'smash');
      expect(list.first.isGroundTruth, isFalse);
    });

    test('persists and loads session summary', () async {
      const summary = SessionSummary(
        sessionUuid: 's1',
        deviceId: 'dev-1',
        playerId: 'p1',
        startedAt: null,
        durationSeconds: 120,
        activeDurationSeconds: 30,
        totalDetectedHits: 10,
        acceptedHits: 9,
        rejectedHits: 1,
        hitsPerMinute: 18.0,
        peakIntensityProxy: 5.5,
        averageIntensityProxy: 2.2,
        workloadProxy: 20.0,
        performanceScore: 55,
        consistencyScore: 60,
        timingConsistencySdMs: 120,
        smoothnessIndex: 70,
        momentumQuarterScores: [50, 60, 55, 65],
        intensityBins: {'low': 2, 'medium': 5, 'high': 2},
        caloriesKcal: null,
        averageHeartRateBpm: null,
        unavailableFields: {'heartRate': 'No HR sensor'},
        evidenceNotes: ['deterministic'],
      );
      await repo.saveSessionSummary(summary);
      final loaded = await repo.getSessionSummary('s1');
      expect(loaded, isNotNull);
      expect(loaded!.workloadProxy, 20.0);
      expect(loaded.caloriesKcal, isNull);
      expect(loaded.unavailableFields['heartRate'], 'No HR sensor');
      expect(loaded.momentumQuarterScores, [50, 60, 55, 65]);
    });
  });
}
