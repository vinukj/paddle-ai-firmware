/// Recomputable analysis result (§7). Never overwrites CandidateEvent.
enum AcceptStatus { accepted, rejected, unknown, lowConfidence }

class EventAnalysis {
  const EventAnalysis({
    required this.candidateEventKey,
    required this.analysisVersion,
    required this.modelVersion,
    required this.featureSchemaVersion,
    required this.classProbabilities,
    required this.predictedClass,
    required this.contactProbability,
    required this.acceptStatus,
    this.qualityGateReason,
  });

  final String candidateEventKey;
  final String analysisVersion;
  final String modelVersion;
  final String featureSchemaVersion;
  final Map<String, double> classProbabilities;
  final String predictedClass;
  final double? contactProbability;
  final AcceptStatus acceptStatus;
  final String? qualityGateReason;
}
