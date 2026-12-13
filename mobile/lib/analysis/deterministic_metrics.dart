import 'dart:math' as math;

import '../domain/entities/candidate_event.dart';
import '../domain/entities/session_metric.dart';

/// Deterministic / proxy metrics computed from real sensor data.
///
/// No ML claims. Labels follow docs/paddle.md evidence classes.
/// Formulas are DRAFT and deterministic; no synthetic data is generated.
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
    required this.p90PeakGyroMdps,
    required this.avgRmsAccelMg,
    required this.avgRmsGyroMdps,
    required this.avgJerkMgPerS,
    required this.avgDurationMs,
    required this.avgPrepMs,
    required this.avgForwardMs,
    required this.avgFollowMs,
    required this.avgInterEventMs,
    required this.timingConsistencySdMs,
    required this.eventsPerMinute,
    required this.acceptedHitsPerMinute,
    required this.avgIntensityProxy,
    required this.maxIntensityProxy,
    required this.workloadProxy,
    required this.peakAccelStdDevMg,
    required this.intensityStdDev,
    required this.smoothnessIndex,
    required this.performanceScore,
    required this.consistencyScore,
    required this.momentumQuarterScores,
    required this.intensityBins,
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
  final double p90PeakGyroMdps;
  final double avgRmsAccelMg;
  final double avgRmsGyroMdps;
  final double avgJerkMgPerS;
  final double avgDurationMs;
  final double avgPrepMs;
  final double avgForwardMs;
  final double avgFollowMs;
  final double avgInterEventMs;
  final double timingConsistencySdMs;
  final double eventsPerMinute;
  final double acceptedHitsPerMinute;
  final double avgIntensityProxy;
  final double maxIntensityProxy;
  final double workloadProxy;
  final double peakAccelStdDevMg;
  final double intensityStdDev;
  final double smoothnessIndex; // 0..100 proxy, higher = smoother/more consistent
  final double performanceScore; // 0..100 deterministic proxy score
  final double consistencyScore; // 0..100 deterministic
  final List<double> momentumQuarterScores; // 4 values, 0..100
  final Map<String, int> intensityBins; // low/medium/high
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
    p90PeakGyroMdps: 0,
    avgRmsAccelMg: 0,
    avgRmsGyroMdps: 0,
    avgJerkMgPerS: 0,
    avgDurationMs: 0,
    avgPrepMs: 0,
    avgForwardMs: 0,
    avgFollowMs: 0,
    avgInterEventMs: 0,
    timingConsistencySdMs: 0,
    eventsPerMinute: 0,
    acceptedHitsPerMinute: 0,
    avgIntensityProxy: 0,
    maxIntensityProxy: 0,
    workloadProxy: 0,
    peakAccelStdDevMg: 0,
    intensityStdDev: 0,
    smoothnessIndex: 0,
    performanceScore: 0,
    consistencyScore: 0,
    momentumQuarterScores: <double>[0, 0, 0, 0],
    intensityBins: <String, int>{'low': 0, 'medium': 0, 'high': 0},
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

  /// Workload proxy (DRAFT): sum of per-event intensity proxies for accepted events.
  /// Not calories/HR load.
  static double workloadProxyFor(Iterable<double> intensities) {
    var sum = 0.0;
    for (final v in intensities) {
      sum += v;
    }
    return sum;
  }

  /// Deterministic p90 using linear interpolation on sorted values.
  static double percentile90(List<double> sortedAscending) {
    if (sortedAscending.isEmpty) return 0;
    if (sortedAscending.length == 1) return sortedAscending.first;
    final pos = 0.90 * (sortedAscending.length - 1);
    final lower = pos.floor();
    final upper = pos.ceil();
    if (lower == upper) return sortedAscending[lower];
    final frac = pos - lower;
    return sortedAscending[lower] + (sortedAscending[upper] - sortedAscending[lower]) * frac;
  }

  /// Smoothness index (DRAFT, 0..100): higher when jerk is low relative to peak accel.
  /// Uses only real/proxy event features. Not a clinical smoothness measure.
  static double smoothnessIndexFor({
    required double avgPeakAccelMg,
    required double avgJerkMgPerS,
  }) {
    if (avgPeakAccelMg <= 0) return 0;
    final jerkPerAccel = avgJerkMgPerS / avgPeakAccelMg; // 1/s-ish proxy
    // Map: 0 -> 100, 10+ -> ~0. Deterministic clamp.
    final score = 100.0 * (1.0 / (1.0 + (jerkPerAccel / 5.0)));
    return score.clamp(0.0, 100.0);
  }

  /// Consistency score (DRAFT, 0..100): lower timing/intensity dispersion => higher.
  static double consistencyScoreFor({
    required double avgInterEventMs,
    required double timingConsistencySdMs,
    required double avgIntensityProxy,
    required double intensityStdDev,
  }) {
    final timingCv = avgInterEventMs <= 0 ? 1.0 : (timingConsistencySdMs / avgInterEventMs).clamp(0.0, 2.0);
    final intensityCv = avgIntensityProxy <= 0 ? 1.0 : (intensityStdDev / avgIntensityProxy).clamp(0.0, 2.0);
    final score = 100.0 * (1.0 - (0.6 * timingCv + 0.4 * intensityCv) / 2.0);
    return score.clamp(0.0, 100.0);
  }

  /// Performance score (DRAFT, 0..100): deterministic weighted proxy.
  /// Not skill, not win probability.
  static double performanceScoreFor({
    required int acceptedCount,
    required double eventsPerMinute,
    required double avgIntensityProxy,
    required double consistencyScore,
  }) {
    // Volume: saturates around 60 accepted hits.
    final volume = (acceptedCount / 60.0).clamp(0.0, 1.0) * 100.0;
    // Cadence: saturates around 60 hits/min.
    final cadence = (eventsPerMinute / 60.0).clamp(0.0, 1.0) * 100.0;
    // Intensity: saturates around proxy 10.
    final intensity = (avgIntensityProxy / 10.0).clamp(0.0, 1.0) * 100.0;
    final score = 0.30 * volume + 0.20 * cadence + 0.25 * intensity + 0.25 * consistencyScore;
    return score.clamp(0.0, 100.0);
  }

  static Map<String, int> intensityBinsFor(List<double> intensities) {
    // Fixed deterministic thresholds (DRAFT). Units: intensity proxy score.
    var low = 0;
    var medium = 0;
    var high = 0;
    for (final v in intensities) {
      if (v < 2.0) {
        low++;
      } else if (v < 5.0) {
        medium++;
      } else {
        high++;
      }
    }
    return <String, int>{'low': low, 'medium': medium, 'high': high};
  }

  static List<double> _momentumQuarterScoresFor(List<_EventPoint> points) {
    if (points.isEmpty) return const <double>[0, 0, 0, 0];
    final sorted = List<_EventPoint>.from(points)..sort((a, b) => a.startMs.compareTo(b.startMs));
    final minT = sorted.first.startMs;
    final maxT = sorted.last.startMs;
    final span = maxT - minT;
    final buckets = List<List<double>>.generate(4, (_) => <double>[]);
    for (final p in sorted) {
      int q;
      if (span <= 0) {
        q = 0;
      } else {
        final rel = (p.startMs - minT) / span;
        q = (rel * 4).floor();
        if (q > 3) q = 3;
        if (q < 0) q = 0;
      }
      buckets[q].add(p.intensityProxy);
    }
    return List<double>.unmodifiable(buckets.map((b) {
      if (b.isEmpty) return 0.0;
      final avg = b.reduce((a, c) => a + c) / b.length;
      // Saturate at 10.
      return (avg / 10.0 * 100.0).clamp(0.0, 100.0);
    }));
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
    final acceptedIntensities = <double>[];
    final peakAs = <double>[];
    final peakGs = <double>[];
    final points = <_EventPoint>[];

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
      if (e.crcOk) {
        accepted++;
        acceptedIntensities.add(intensity);
      }
      intensities.add(intensity);
      peakAs.add(peakA);
      peakGs.add(peakG);
      points.add(_EventPoint(startMs: e.startMs, intensityProxy: intensity, crcOk: e.crcOk));
    }

    final n = sorted.length.toDouble();
    final elapsedMs = (sorted.last.startMs - sorted.first.startMs).clamp(0, 1 << 30);
    double sumInter = 0;
    var interCount = 0;
    final interGaps = <double>[];
    for (var i = 1; i < sorted.length; i++) {
      final gap = sorted[i].startMs - sorted[i - 1].startMs;
      if (gap >= 0) {
        final g = gap.toDouble();
        sumInter += g;
        interCount++;
        interGaps.add(g);
      }
    }
    final avgInter = interCount == 0 ? 0.0 : sumInter / interCount;
    final timingSd = _stdDev(interGaps);
    final eventsPerMinute = elapsedMs <= 0
        ? 0.0
        : sorted.length / (elapsedMs / 60000.0);
    final acceptedHitsPerMinute = elapsedMs <= 0 ? 0.0 : accepted / (elapsedMs / 60000.0);
    final sortedPeakGs = List<double>.from(peakGs)..sort();
    final p90PeakG = percentile90(sortedPeakGs);
    final avgIntensity = intensities.isEmpty ? 0.0 : intensities.reduce((a, b) => a + b) / intensities.length;
    final intensityStd = _stdDev(intensities);
    final workload = workloadProxyFor(acceptedIntensities);
    final smoothness = smoothnessIndexFor(avgPeakAccelMg: sumPeakA / n, avgJerkMgPerS: sumJerk / n);
    final consistency = consistencyScoreFor(
      avgInterEventMs: avgInter,
      timingConsistencySdMs: timingSd,
      avgIntensityProxy: avgIntensity,
      intensityStdDev: intensityStd,
    );
    final perf = performanceScoreFor(
      acceptedCount: accepted,
      eventsPerMinute: eventsPerMinute,
      avgIntensityProxy: avgIntensity,
      consistencyScore: consistency,
    );
    final momentum = _momentumQuarterScoresFor(points);
    final bins = intensityBinsFor(intensities);

    return DeterministicMetrics(
      candidateCount: sorted.length,
      acceptedCount: accepted,
      qualityFlaggedCount: qualityFlagged,
      elapsedMs: elapsedMs,
      avgPeakAccelMg: sumPeakA / n,
      maxPeakAccelMg: maxPeakA,
      avgPeakGyroMdps: sumPeakG / n,
      maxPeakGyroMdps: maxPeakG,
      p90PeakGyroMdps: p90PeakG,
      avgRmsAccelMg: sumRmsA / n,
      avgRmsGyroMdps: sumRmsG / n,
      avgJerkMgPerS: sumJerk / n,
      avgDurationMs: sumDur / n,
      avgPrepMs: sumPrep / n,
      avgForwardMs: sumFwd / n,
      avgFollowMs: sumFollow / n,
      avgInterEventMs: avgInter,
      timingConsistencySdMs: timingSd,
      eventsPerMinute: eventsPerMinute,
      acceptedHitsPerMinute: acceptedHitsPerMinute,
      avgIntensityProxy: avgIntensity,
      maxIntensityProxy: maxIntensity,
      workloadProxy: workload,
      peakAccelStdDevMg: _stdDev(peakAs),
      intensityStdDev: intensityStd,
      smoothnessIndex: smoothness,
      performanceScore: perf,
      consistencyScore: consistency,
      momentumQuarterScores: momentum,
      intensityBins: bins,
      avgAttitudeDeltaDegX: sumAttX / n,
      avgAttitudeDeltaDegY: sumAttY / n,
      avgAttitudeDeltaDegZ: sumAttZ / n,
    );
  }

  List<SessionMetric> toSessionMetrics(String sessionUuid) {
    const ver = 'deterministic-metrics-v1-draft';
    SessionMetric m(String name, num value, String unit, EvidenceClass evidence,
        {double? coverage, String? note, int? sampleCountOverride}) {
      return SessionMetric(
        sessionUuid: sessionUuid,
        metricName: name,
        value: value,
        unit: unit,
        evidenceClass: evidence,
        formulaOrModelVersion: ver,
        sampleCount: sampleCountOverride ?? candidateCount,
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
      m('Hits per minute (accepted CRC-OK)', acceptedHitsPerMinute, 'hits/min', EvidenceClass.measured, sampleCountOverride: acceptedCount),
      m('Avg inter-event interval', avgInterEventMs, 'ms', EvidenceClass.measured),
      m('Timing consistency (inter-event SD)', timingConsistencySdMs, 'ms', EvidenceClass.measured),
      m('Avg peak acceleration', avgPeakAccelMg, 'mg', EvidenceClass.measured),
      m('Max peak acceleration', maxPeakAccelMg, 'mg', EvidenceClass.measured),
      m('Avg peak gyro', avgPeakGyroMdps, 'mdps', EvidenceClass.measured),
      m('Max peak gyro', maxPeakGyroMdps, 'mdps', EvidenceClass.measured),
      m('P90 peak gyro', p90PeakGyroMdps, 'mdps', EvidenceClass.measured),
      m('Avg RMS acceleration', avgRmsAccelMg, 'mg', EvidenceClass.measured),
      m('Avg RMS gyro', avgRmsGyroMdps, 'mdps', EvidenceClass.measured),
      m('Avg jerk proxy', avgJerkMgPerS, 'mg/s', EvidenceClass.proxy, note: 'Finite-difference proxy; DRAFT'),
      m('Avg event duration', avgDurationMs, 'ms', EvidenceClass.measured),
      m('Avg prep phase', avgPrepMs, 'ms', EvidenceClass.proxy, note: 'Algorithmic segmentation; DRAFT'),
      m('Avg forward phase', avgForwardMs, 'ms', EvidenceClass.proxy, note: 'Algorithmic segmentation; DRAFT'),
      m('Avg follow-through phase', avgFollowMs, 'ms', EvidenceClass.proxy, note: 'Algorithmic segmentation; DRAFT'),
      m('Avg motion intensity (proxy)', avgIntensityProxy, 'score', EvidenceClass.proxy, note: 'Racket-motion workload proxy; not calories/ball speed'),
      m('Max motion intensity (proxy)', maxIntensityProxy, 'score', EvidenceClass.proxy),
      m('Workload proxy (sum accepted intensity)', workloadProxy, 'score', EvidenceClass.proxy, note: 'Sum of accepted-event intensity proxies; not calories/HR load', sampleCountOverride: acceptedCount),
      m('Peak-accel consistency (std dev)', peakAccelStdDevMg, 'mg', EvidenceClass.proxy),
      m('Intensity consistency (std dev)', intensityStdDev, 'score', EvidenceClass.proxy),
      m('Smoothness index (proxy)', smoothnessIndex, '0-100', EvidenceClass.proxy, note: 'Inverse jerk/peak-accel proxy; DRAFT'),
      m('Consistency score (proxy)', consistencyScore, '0-100', EvidenceClass.proxy, note: 'Timing+intensity dispersion; DRAFT'),
      m('Performance score (proxy)', performanceScore, '0-100', EvidenceClass.proxy, note: 'Deterministic weighted proxy; not skill/win probability'),
      m('Momentum Q1 (proxy)', momentumQuarterScores.isNotEmpty ? momentumQuarterScores[0] : 0, '0-100', EvidenceClass.proxy, note: 'Quarterly avg intensity proxy; DRAFT'),
      m('Momentum Q2 (proxy)', momentumQuarterScores.length > 1 ? momentumQuarterScores[1] : 0, '0-100', EvidenceClass.proxy),
      m('Momentum Q3 (proxy)', momentumQuarterScores.length > 2 ? momentumQuarterScores[2] : 0, '0-100', EvidenceClass.proxy),
      m('Momentum Q4 (proxy)', momentumQuarterScores.length > 3 ? momentumQuarterScores[3] : 0, '0-100', EvidenceClass.proxy),
      m('Intensity bin low (<2.0)', (intensityBins['low'] ?? 0), 'count', EvidenceClass.measured, note: 'Fixed threshold; DRAFT'),
      m('Intensity bin medium (2.0-5.0)', (intensityBins['medium'] ?? 0), 'count', EvidenceClass.measured),
      m('Intensity bin high (>=5.0)', (intensityBins['high'] ?? 0), 'count', EvidenceClass.measured),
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

class _EventPoint {
  const _EventPoint({required this.startMs, required this.intensityProxy, required this.crcOk});
  final int startMs;
  final double intensityProxy;
  final bool crcOk;
}
