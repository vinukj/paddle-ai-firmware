import 'dart:typed_data';

import 'package:flutter_test/flutter_test.dart';
import 'package:paddle_mobile/analysis/deterministic_metrics.dart';
import 'package:paddle_mobile/domain/entities/candidate_event.dart';
import 'package:paddle_mobile/domain/entities/session_metric.dart';

CandidateEvent _event({
  required int seq,
  required int startMs,
  int durationMs = 100,
  bool crcOk = true,
  int qualityFlags = 0,
  Map<String, Object?> features = const <String, Object?>{},
}) {
  return CandidateEvent(
    deviceId: 'dev-1',
    sessionUuid: 's1',
    eventSeq: seq,
    startMs: startMs,
    durationMs: durationMs,
    schemaVersion: 0,
    qualityFlags: qualityFlags,
    crcOk: crcOk,
    rawBytes: Uint8List.fromList(<int>[seq]),
    decodedFeatures: features,
  );
}

void main() {
  group('DeterministicMetrics', () {
    test('computes requested real/proxy metrics deterministically', () {
      final events = <CandidateEvent>[
        _event(
          seq: 1,
          startMs: 0,
          durationMs: 120,
          features: const {
            'peak_accel_x_mg': 1200,
            'peak_accel_y_mg': 300,
            'peak_accel_z_mg': 100,
            'peak_gyro_x_mdps': 90000,
            'peak_gyro_y_mdps': 1000,
            'peak_gyro_z_mdps': 500,
            'rms_accel_mg': 800,
            'rms_gyro_mdps': 30000,
            'jerk_proxy': 2000.0,
            'prep_ms': 40.0,
            'fwd_ms': 30.0,
            'follow_ms': 50.0,
            'intensity_proxy': 2.0,
          },
        ),
        _event(
          seq: 2,
          startMs: 1000,
          durationMs: 140,
          features: const {
            'peak_accel_x_mg': 2000,
            'peak_accel_y_mg': 200,
            'peak_accel_z_mg': 100,
            'peak_gyro_x_mdps': 120000,
            'peak_gyro_y_mdps': 1000,
            'peak_gyro_z_mdps': 500,
            'rms_accel_mg': 1000,
            'rms_gyro_mdps': 40000,
            'jerk_proxy': 3000.0,
            'prep_ms': 50.0,
            'fwd_ms': 35.0,
            'follow_ms': 55.0,
            'intensity_proxy': 4.0,
          },
        ),
        _event(
          seq: 3,
          startMs: 2500,
          durationMs: 160,
          crcOk: false, // detected but not accepted
          qualityFlags: 0x1,
          features: const {
            'peak_accel_x_mg': 3000,
            'peak_accel_y_mg': 200,
            'peak_accel_z_mg': 100,
            'peak_gyro_x_mdps': 150000,
            'peak_gyro_y_mdps': 1000,
            'peak_gyro_z_mdps': 500,
            'rms_accel_mg': 1500,
            'rms_gyro_mdps': 50000,
            'jerk_proxy': 5000.0,
            'prep_ms': 60.0,
            'fwd_ms': 40.0,
            'follow_ms': 60.0,
            'intensity_proxy': 6.0,
          },
        ),
      ];

      final m = DeterministicMetrics.fromEvents(events);

      expect(m.candidateCount, 3);
      expect(m.acceptedCount, 2);
      expect(m.qualityFlaggedCount, 1);
      expect(m.elapsedMs, 2500);
      expect(m.maxPeakGyroMdps, 150000);
      // p90 of [90000,120000,150000] linear interpolation = 144000
      expect(m.p90PeakGyroMdps, closeTo(144000, 0.001));
      expect(m.timingConsistencySdMs, greaterThan(0));
      expect(m.acceptedHitsPerMinute, closeTo(2 / (2500 / 60000), 0.001));
      expect(m.workloadProxy, closeTo(6.0, 0.001)); // only accepted intensities 2+4
      expect(m.intensityBins['low'], 0); // 2.0 is medium threshold boundary (<2 low)
      expect(m.intensityBins['medium'], 2); // 2.0 and 4.0
      expect(m.intensityBins['high'], 1); // 6.0
      expect(m.smoothnessIndex, inInclusiveRange(0, 100));
      expect(m.consistencyScore, inInclusiveRange(0, 100));
      expect(m.performanceScore, inInclusiveRange(0, 100));
      expect(m.momentumQuarterScores, hasLength(4));
      for (final q in m.momentumQuarterScores) {
        expect(q, inInclusiveRange(0, 100));
      }
    });

    test('is deterministic for same input', () {
      final events = <CandidateEvent>[
        _event(seq: 2, startMs: 1000, features: const {'peak_accel_x_mg': 1000, 'peak_gyro_x_mdps': 10000, 'intensity_proxy': 3.0}),
        _event(seq: 1, startMs: 0, features: const {'peak_accel_x_mg': 500, 'peak_gyro_x_mdps': 5000, 'intensity_proxy': 1.0}),
      ];
      final a = DeterministicMetrics.fromEvents(events);
      final b = DeterministicMetrics.fromEvents(List<CandidateEvent>.from(events.reversed));
      expect(a.candidateCount, b.candidateCount);
      expect(a.p90PeakGyroMdps, b.p90PeakGyroMdps);
      expect(a.workloadProxy, b.workloadProxy);
      expect(a.timingConsistencySdMs, b.timingConsistencySdMs);
      expect(a.smoothnessIndex, b.smoothnessIndex);
      expect(a.performanceScore, b.performanceScore);
      expect(a.momentumQuarterScores, b.momentumQuarterScores);
      expect(a.intensityBins, b.intensityBins);
    });

    test('empty events yields zeros (no synthetic values)', () {
      final m = DeterministicMetrics.fromEvents(const []);
      expect(m.candidateCount, 0);
      expect(m.workloadProxy, 0);
      expect(m.p90PeakGyroMdps, 0);
      expect(m.performanceScore, 0);
      expect(m.momentumQuarterScores, [0, 0, 0, 0]);
      expect(m.intensityBins, {'low': 0, 'medium': 0, 'high': 0});
    });

    test('toSessionMetrics labels formulas and evidence', () {
      final m = DeterministicMetrics.fromEvents([
        _event(seq: 1, startMs: 0, features: const {'peak_accel_x_mg': 1000, 'peak_gyro_x_mdps': 10000, 'intensity_proxy': 1.0}),
      ]);
      final metrics = m.toSessionMetrics('s1');
      expect(metrics, isNotEmpty);
      expect(metrics.map((e) => e.metricName), contains('P90 peak gyro'));
      expect(metrics.map((e) => e.metricName), contains('Workload proxy (sum accepted intensity)'));
      expect(metrics.map((e) => e.metricName), contains('Timing consistency (inter-event SD)'));
      expect(metrics.map((e) => e.metricName), contains('Smoothness index (proxy)'));
      expect(metrics.map((e) => e.metricName), contains('Performance score (proxy)'));
      expect(metrics.map((e) => e.metricName), contains('Momentum Q1 (proxy)'));
      expect(metrics.map((e) => e.metricName), contains('Intensity bin low (<2.0)'));
      for (final metric in metrics) {
        expect(metric.formulaOrModelVersion, contains('deterministic-metrics-v1'));
        expect(metric.evidenceClass, anyOf(EvidenceClass.measured, EvidenceClass.proxy));
        expect(metric.denominator, 1);
        expect(metric.sampleCount, lessThanOrEqualTo(metric.denominator));
      }
    });
  });
}
