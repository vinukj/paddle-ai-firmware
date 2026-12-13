/// CourtAxis-style session summary built from real captured data.
/// No fake HR/UWB/ball outcome/stroke labels.
class SessionSummary {
  const SessionSummary({
    required this.sessionUuid,
    required this.deviceId,
    required this.playerId,
    required this.startedAt,
    this.endedAt,
    required this.durationSeconds,
    required this.activeDurationSeconds,
    required this.totalDetectedHits,
    required this.acceptedHits,
    required this.rejectedHits,
    required this.hitsPerMinute,
    required this.peakIntensityProxy,
    required this.averageIntensityProxy,
    required this.workloadProxy,
    required this.performanceScore,
    required this.consistencyScore,
    required this.timingConsistencySdMs,
    required this.smoothnessIndex,
    required this.momentumQuarterScores,
    required this.intensityBins,
    this.baselineComparison,
    this.caloriesKcal, // unknown unless real source exists
    this.averageHeartRateBpm, // unknown unless real source exists
    this.maxHeartRateBpm,
    this.distanceMeters,
    this.steps,
    this.strokeBreakdown = const <String, int>{},
    required this.unavailableFields,
    required this.evidenceNotes,
  });

  final String sessionUuid;
  final String deviceId;
  final String playerId;
  final DateTime? startedAt;
  final DateTime? endedAt;
  final double durationSeconds;
  final double activeDurationSeconds;
  final int totalDetectedHits;
  final int acceptedHits;
  final int rejectedHits;
  final double hitsPerMinute;
  final double peakIntensityProxy;
  final double averageIntensityProxy;
  final double workloadProxy;
  final double performanceScore; // 0..100 deterministic proxy score
  final double consistencyScore; // 0..100 deterministic
  final double timingConsistencySdMs;
  final double smoothnessIndex; // 0..100 deterministic proxy
  final List<double> momentumQuarterScores; // 4 quarters, 0..100
  final Map<String, int> intensityBins; // low/medium/high counts
  final SessionBaselineComparison? baselineComparison;
  final double? caloriesKcal; // null when unavailable
  final double? averageHeartRateBpm; // null when unavailable
  final double? maxHeartRateBpm;
  final double? distanceMeters;
  final int? steps;
  final Map<String, int> strokeBreakdown; // empty when no validated classifier
  final Map<String, String> unavailableFields; // field -> reason
  final List<String> evidenceNotes;

  Map<String, Object?> toJson() => <String, Object?>{
        'sessionUuid': sessionUuid,
        'deviceId': deviceId,
        'playerId': playerId,
        'startedAtMs': startedAt?.millisecondsSinceEpoch,
        'endedAtMs': endedAt?.millisecondsSinceEpoch,
        'durationSeconds': durationSeconds,
        'activeDurationSeconds': activeDurationSeconds,
        'totalDetectedHits': totalDetectedHits,
        'acceptedHits': acceptedHits,
        'rejectedHits': rejectedHits,
        'hitsPerMinute': hitsPerMinute,
        'peakIntensityProxy': peakIntensityProxy,
        'averageIntensityProxy': averageIntensityProxy,
        'workloadProxy': workloadProxy,
        'performanceScore': performanceScore,
        'consistencyScore': consistencyScore,
        'timingConsistencySdMs': timingConsistencySdMs,
        'smoothnessIndex': smoothnessIndex,
        'momentumQuarterScores': momentumQuarterScores,
        'intensityBins': intensityBins,
        'baselineComparison': baselineComparison?.toJson(),
        'caloriesKcal': caloriesKcal,
        'averageHeartRateBpm': averageHeartRateBpm,
        'maxHeartRateBpm': maxHeartRateBpm,
        'distanceMeters': distanceMeters,
        'steps': steps,
        'strokeBreakdown': strokeBreakdown,
        'unavailableFields': unavailableFields,
        'evidenceNotes': evidenceNotes,
      };

  static SessionSummary fromJson(Map<String, dynamic> json) {
    DateTime? dt(Object? v) =>
        v is num ? DateTime.fromMillisecondsSinceEpoch(v.toInt()) : null;
    final baseline = json['baselineComparison'];
    return SessionSummary(
      sessionUuid: json['sessionUuid'] as String,
      deviceId: json['deviceId'] as String,
      playerId: json['playerId'] as String,
      startedAt: dt(json['startedAtMs']),
      endedAt: dt(json['endedAtMs']),
      durationSeconds: (json['durationSeconds'] as num).toDouble(),
      activeDurationSeconds: (json['activeDurationSeconds'] as num).toDouble(),
      totalDetectedHits: (json['totalDetectedHits'] as num).toInt(),
      acceptedHits: (json['acceptedHits'] as num).toInt(),
      rejectedHits: (json['rejectedHits'] as num).toInt(),
      hitsPerMinute: (json['hitsPerMinute'] as num).toDouble(),
      peakIntensityProxy: (json['peakIntensityProxy'] as num).toDouble(),
      averageIntensityProxy: (json['averageIntensityProxy'] as num).toDouble(),
      workloadProxy: (json['workloadProxy'] as num).toDouble(),
      performanceScore: (json['performanceScore'] as num).toDouble(),
      consistencyScore: (json['consistencyScore'] as num).toDouble(),
      timingConsistencySdMs: (json['timingConsistencySdMs'] as num).toDouble(),
      smoothnessIndex: (json['smoothnessIndex'] as num).toDouble(),
      momentumQuarterScores: (json['momentumQuarterScores'] as List?)
              ?.map((e) => (e as num).toDouble())
              .toList() ??
          const <double>[0, 0, 0, 0],
      intensityBins: Map<String, int>.from(
        (json['intensityBins'] as Map?)?.map(
              (k, v) => MapEntry(k.toString(), (v as num).toInt()),
            ) ??
            const <String, int>{},
      ),
      baselineComparison: baseline is Map<String, dynamic>
          ? SessionBaselineComparison.fromJson(baseline)
          : baseline is Map
              ? SessionBaselineComparison.fromJson(baseline.cast<String, dynamic>())
              : null,
      caloriesKcal: (json['caloriesKcal'] as num?)?.toDouble(),
      averageHeartRateBpm: (json['averageHeartRateBpm'] as num?)?.toDouble(),
      maxHeartRateBpm: (json['maxHeartRateBpm'] as num?)?.toDouble(),
      distanceMeters: (json['distanceMeters'] as num?)?.toDouble(),
      steps: (json['steps'] as num?)?.toInt(),
      strokeBreakdown: Map<String, int>.from(
        (json['strokeBreakdown'] as Map?)?.map(
              (k, v) => MapEntry(k.toString(), (v as num).toInt()),
            ) ??
            const <String, int>{},
      ),
      unavailableFields: Map<String, String>.from(
        (json['unavailableFields'] as Map?)?.map(
              (k, v) => MapEntry(k.toString(), v.toString()),
            ) ??
            const <String, String>{},
      ),
      evidenceNotes: (json['evidenceNotes'] as List?)?.cast<String>() ?? const <String>[],
    );
  }
}

/// Deterministic comparison against a local baseline (self-comparison).
class SessionBaselineComparison {
  const SessionBaselineComparison({
    required this.baselineSessionCount,
    required this.hitsPerMinuteDelta,
    required this.workloadProxyDelta,
    required this.peakIntensityDelta,
    required this.consistencyScoreDelta,
    required this.performanceScoreDelta,
    required this.baselineLabel,
  });

  final int baselineSessionCount;
  final double hitsPerMinuteDelta;
  final double workloadProxyDelta;
  final double peakIntensityDelta;
  final double consistencyScoreDelta;
  final double performanceScoreDelta;
  final String baselineLabel;

  Map<String, Object?> toJson() => <String, Object?>{
        'baselineSessionCount': baselineSessionCount,
        'hitsPerMinuteDelta': hitsPerMinuteDelta,
        'workloadProxyDelta': workloadProxyDelta,
        'peakIntensityDelta': peakIntensityDelta,
        'consistencyScoreDelta': consistencyScoreDelta,
        'performanceScoreDelta': performanceScoreDelta,
        'baselineLabel': baselineLabel,
      };

  static SessionBaselineComparison fromJson(Map<String, dynamic> json) {
    return SessionBaselineComparison(
      baselineSessionCount: (json['baselineSessionCount'] as num).toInt(),
      hitsPerMinuteDelta: (json['hitsPerMinuteDelta'] as num).toDouble(),
      workloadProxyDelta: (json['workloadProxyDelta'] as num).toDouble(),
      peakIntensityDelta: (json['peakIntensityDelta'] as num).toDouble(),
      consistencyScoreDelta: (json['consistencyScoreDelta'] as num).toDouble(),
      performanceScoreDelta: (json['performanceScoreDelta'] as num).toDouble(),
      baselineLabel: json['baselineLabel'] as String,
    );
  }
}
