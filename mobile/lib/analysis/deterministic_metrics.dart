import 'dart:math' as math;

import '../domain/entities/candidate_event.dart';
import '../domain/entities/session_metric.dart';

/// Deterministic / proxy metrics computed from real sensor data.
///
/// No ML claims. Labels follow docs/paddle.md evidence classes.
class DeterministicMetrics {
  const DeterministicMetrics({
    required this.candidateCount,
    required this.acceptedCount,
    required this.qualityFlaggedCount,
    required this.elapsedMs,
    required this.avgPeakAccelMg,
    required this.maxPeakAccelMg,
    required this.avgPeakGyroMdps,
    required this.maxPeakGyroMdps,
    required this.avgRmsAccelMg,
    required this.avgRmsGyroMdps,
    required this.avgJerkMgPerS,
    required this.avgDurationMs,
    required this.avgPrepMs,
    required this.avgForwardMs,
    required this.avgFollowMs,
    required this.avgInterEventMs,
    required this.eventsPerMinute,
    required this.avgIntensityProxy,
    required this.maxIntensityProxy,
    required this.peakAccelStdDevMg,
    required this.intensityStdDev,
    required this.avgAttitudeDeltaDegX,
    required this.avgAttitudeDeltaDegY,
    required this.avgAttitudeDeltaDegZ,
  });

  final int candidateCount;
  final int acceptedCount;
  final int qualityFlaggedCount;
  final int elapsedMs;
  final double avgPeakAccelMg;
  final double maxPeakAccelMg;
  final double avgPeakGyroMdps;
  final double maxPeakGyroMdps;
  final double avgRmsAccelMg;
  final double avgRmsGyroMdps;
  final double avgJerkMgPerS;
  final double avgDurationMs;
  final double avgPrepMs;
  final double avgForwardMs;
  final double avgFollowMs;
  final double avgInterEventMs;
  final double eventsPerMinute;
  final double avgIntensityProxy;
  final double maxIntensityProxy;
  final double peakAccelStdDevMg;
  final double intensityStdDev;
  final double avgAttitudeDeltaDegX;
  final double avgAttitudeDeltaDegY;
  final double avgAttitudeDeltaDegZ;

  static const empty = DeterministicMetrics(
    candidateCount: 0,
    acceptedCount: 0,
    qualityFlaggedCount: 0,
    elapsedMs: 0,
    avgPeakAccelMg: 0,
    maxPeakAccelMg: 0,
    avgPeakGyroMdps: 0,
    maxPeakGyroMdps: 0,
    avgRmsAccelMg: 0,
    avgRmsGyroMdps: 0,
    avgJerkMgPerS: 0,
    avgDurationMs: 0,
    avgPrepMs: 0,
    avgForwardMs: 0,
    avgFollowMs: 0,
    avgInterEventMs: 0,
    eventsPerMinute: 0,
    avgIntensityProxy: 0,
    maxIntensityProxy: 0,
    peakAccelStdDevMg: 0,
    intensityStdDev: 0,
    avgAttitudeDeltaDegX: 0,
    avgAttitudeDeltaDegY: 0,
    avgAttitudeDeltaDegZ: 0,
  );

  /// Formula v1 (DRAFT): simple racket-motion workload proxy.
  /// Not calories, not ball speed, not physiological load.
  static double intensityProxyFor({
    required double peakAccelMg,
    required double peakGyroMdps,
    required double durationMs,
  }) {
    final a = peakAccelMg / 1000.0; // g-ish
    final g = peakGyroMdps / 1000.0; // 1000 dps units
    final d = (durationMs <= 0 ? 1 : durationMs) / 1000.0;
    return (a * 0.6 + g * 0.4) * (0.5 + d.clamp(0.05, 2.0));
  }

  static DeterministicMetrics fromEvents(List<CandidateEvent> events) {
    if (events.isEmpty) return empty;
    final sorted = List<CandidateEvent>.from(events)
      ..sort((a, b) => a.startMs.compareTo(b.startMs));

    double sumPeakA = 0, sumPeakG = 0, sumRmsA = 0, sumRmsG = 0, sumJerk = 0;
    double sumDur = 0, sumPrep = 0, sumFwd = 0, sumFollow = 0;
    double sumAttX = 0, sumAttY = 0, sumAttZ = 0;
    double maxPeakA = 0, maxPeakG = 0, maxIntensity = 0;
    var qualityFlagged = 0;
    var accepted = 0;
    final intensities = <double>[];
    final peakAs = <double>[];

    for (final e in sorted) {
      final f = e.decodedFeatures;
      int fi(String k, [int d = 0]) {
        final v = f[k];
        if (v is int) return v;
        if (v is num) return v.toInt();
        return d;
      }
      double fd(String k, [double d = 0]) {
        final v = f[k];
        if (v is num) return v.toDouble();
        return d;
      }

      final peakA = _max3(fi('peak_accel_x_mg'), fi('peak_accel_y_mg'), fi('peak_accel_z_mg')).toDouble();
      final peakG = _max3(fi('peak_gyro_x_mdps'), fi('peak_gyro_y_mdps'), fi('peak_gyro_z_mdps')).toDouble();
      final rmsA = fd('rms_accel_mg', _avg3(fi('peak_accel_x_mg'), fi('peak_accel_y_mg'), fi('peak_accel_z_mg')));
      final rmsG = fd('rms_gyro_mdps', _avg3(fi('peak_gyro_x_mdps'), fi('peak_gyro_y_mdps'), fi('peak_gyro_z_mdps')));
      final intensity = fd('intensity_proxy', intensityProxyFor(
        peakAccelMg: peakA,
        peakGyroMdps: peakG,
        durationMs: e.durationMs.toDouble(),
      ));
      sumPeakA += peakA;
      sumPeakG += peakG;
      sumRmsA += rmsA;
      sumRmsG += rmsG;
      sumJerk += fd('jerk_proxy');
      sumDur += e.durationMs.toDouble();
      sumPrep += fd('prep_ms');
      sumFwd += fd('fwd_ms');
      sumFollow += fd('follow_ms');
      sumAttX += fd('attitude_delta_x_deg');
      sumAttY += fd('attitude_delta_y_deg');
      sumAttZ += fd('attitude_delta_z_deg');
      if (peakA > maxPeakA) maxPeakA = peakA;
      if (peakG > maxPeakG) maxPeakG = peakG;
      if (intensity > maxIntensity) maxIntensity = intensity;
      if (e.qualityFlags != 0) qualityFlagged++;
      if (e.crcOk) accepted++;
      intensities.add(intensity);
      peakAs.add(peakA);
    }

    final n = sorted.length.toDouble();
    final elapsedMs = (sorted.last.startMs - sorted.first.startMs).clamp(0, 1 << 30);
    double sumInter = 0;
    var interCount = 0;
    for (var i = 1; i < sorted.length; i++) {
      final gap = sorted[i].startMs - sorted[i - 1].startMs;
      if (gap >= 0) {
        sumInter += gap.toDouble();
        interCount++;
      }
    }
    final avgInter = interCount == 0 ? 0.0 : sumInter / interCount;
    final eventsPerMinute = elapsedMs <= 0
        ? (sorted.length > 1 ? 0.0 : 0.0)
        : sorted.length / (elapsedMs / 60000.0);

    return DeterministicMetrics(
      candidateCount: sorted.length,
      acceptedCount: accepted,
      qualityFlaggedCount: qualityFlagged,
      elapsedMs: elapsedMs,
      avgPeakAccelMg: sumPeakA / n,
      maxPeakAccelMg: maxPeakA,
      avgPeakGyroMdps: sumPeakG / n,
      maxPeakGyroMdps: maxPeakG,
      avgRmsAccelMg: sumRmsA / n,
      avgRmsGyroMdps: sumRmsG / n,
      avgJerkMgPerS: sumJerk / n,
      avgDurationMs: sumDur / n,
      avgPrepMs: sumPrep / n,
      avgForwardMs: sumFwd / n,
      avgFollowMs: sumFollow / n,
      avgInterEventMs: avgInter,
      eventsPerMinute: eventsPerMinute,
      avgIntensityProxy: intensities.isEmpty ? 0 : intensities.reduce((a, b) => a + b) / intensities.length,
      maxIntensityProxy: maxIntensity,
      peakAccelStdDevMg: _stdDev(peakAs),
      intensityStdDev: _stdDev(intensities),
      avgAttitudeDeltaDegX: sumAttX / n,
      avgAttitudeDeltaDegY: sumAttY / n,
      avgAttitudeDeltaDegZ: sumAttZ / n,
    );
  }

  List<SessionMetric> toSessionMetrics(String sessionUuid) {
    const ver = 'deterministic-metrics-v1-draft';
    SessionMetric m(String name, num value, String unit, EvidenceClass evidence,
        {double? coverage, String? note}) {
      return SessionMetric(
        sessionUuid: sessionUuid,
        metricName: name,
        value: value,
        unit: unit,
        evidenceClass: evidence,
        formulaOrModelVersion: ver,
        sampleCount: candidateCount,
        denominator: candidateCount,
        confidenceOrCoverage: coverage,
        comparisonWindow: note,
      );
    }

    return [
      m('Candidate events (ball-hit candidates)', candidateCount, 'count', EvidenceClass.measured, coverage: 1),
      m('Accepted (CRC OK) events', acceptedCount, 'count', EvidenceClass.measured, coverage: candidateCount == 0 ? 0 : acceptedCount / candidateCount),
      m('Quality-flagged events', qualityFlaggedCount, 'count', EvidenceClass.measured),
      m('Session elapsed (event span)', elapsedMs / 1000.0, 's', EvidenceClass.measured),
      m('Swing frequency', eventsPerMinute, 'events/min', EvidenceClass.measured),
      m('Avg inter-event interval', avgInterEventMs, 'ms', EvidenceClass.measured),
      m('Avg peak acceleration', avgPeakAccelMg, 'mg', EvidenceClass.measured),
      m('Max peak acceleration', maxPeakAccelMg, 'mg', EvidenceClass.measured),
      m('Avg peak gyro', avgPeakGyroMdps, 'mdps', EvidenceClass.measured),
      m('Max peak gyro', maxPeakGyroMdps, 'mdps', EvidenceClass.measured),
      m('Avg RMS acceleration', avgRmsAccelMg, 'mg', EvidenceClass.measured),
      m('Avg RMS gyro', avgRmsGyroMdps, 'mdps', EvidenceClass.measured),
      m('Avg jerk proxy', avgJerkMgPerS, 'mg/s', EvidenceClass.proxy, note: 'Finite-difference proxy; DRAFT'),
      m('Avg event duration', avgDurationMs, 'ms', EvidenceClass.measured),
      m('Avg prep phase', avgPrepMs, 'ms', EvidenceClass.proxy, note: 'Algorithmic segmentation; DRAFT'),
      m('Avg forward phase', avgForwardMs, 'ms', EvidenceClass.proxy, note: 'Algorithmic segmentation; DRAFT'),
      m('Avg follow-through phase', avgFollowMs, 'ms', EvidenceClass.proxy, note: 'Algorithmic segmentation; DRAFT'),
      m('Avg motion intensity (proxy)', avgIntensityProxy, 'score', EvidenceClass.proxy, note: 'Racket-motion workload proxy; not calories/ball speed'),
      m('Max motion intensity (proxy)', maxIntensityProxy, 'score', EvidenceClass.proxy),
      m('Peak-accel consistency (std dev)', peakAccelStdDevMg, 'mg', EvidenceClass.proxy),
      m('Intensity consistency (std dev)', intensityStdDev, 'score', EvidenceClass.proxy),
      m('Avg relative rotation X (proxy)', avgAttitudeDeltaDegX, 'deg', EvidenceClass.proxy, note: 'Short-window relative attitude only; yaw drifts'),
      m('Avg relative rotation Y (proxy)', avgAttitudeDeltaDegY, 'deg', EvidenceClass.proxy),
      m('Avg relative rotation Z (proxy)', avgAttitudeDeltaDegZ, 'deg', EvidenceClass.proxy),
    ];
  }

  static int _max3(int a, int b, int c) => math.max(a, math.max(b, c));
  static double _avg3(int a, int b, int c) => (a + b + c) / 3.0;
  static double _stdDev(List<double> values) {
    if (values.length < 2) return 0;
    final mean = values.reduce((a, b) => a + b) / values.length;
    final variance = values.map((v) => (v - mean) * (v - mean)).reduce((a, b) => a + b) / values.length;
    return math.sqrt(variance);
  }
}
