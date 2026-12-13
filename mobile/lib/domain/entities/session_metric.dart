/// Traceable session metric (§7).
/// measured = directly measured from real captured data
/// proxy = deterministic proxy derived from measured data (labeled as proxy)
/// model = model-generated (must be versioned/validated; not faked here)
/// unknown = not available / not measured / not supported (explicit)
enum EvidenceClass { measured, proxy, model, unknown }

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
