/// Traceable session metric (§7).
enum EvidenceClass { measured, proxy, model }

class SessionMetric {
  const SessionMetric({
    required this.sessionUuid,
    required this.metricName,
    required this.value,
    required this.unit,
    required this.evidenceClass,
    required this.formulaOrModelVersion,
    required this.sampleCount,
    required this.denominator,
    this.confidenceOrCoverage,
    this.comparisonWindow,
  });

  final String sessionUuid;
  final String metricName;
  final num value;
  final String unit;
  final EvidenceClass evidenceClass;
  final String formulaOrModelVersion;
  final int sampleCount;
  final int denominator;
  final double? confidenceOrCoverage;
  final String? comparisonWindow;
}
