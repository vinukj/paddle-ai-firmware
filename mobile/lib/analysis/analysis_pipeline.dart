import '../domain/entities/candidate_event.dart';
import '../domain/entities/event_analysis.dart';
import '../domain/entities/session_metric.dart';

/// Analysis/ML boundary (§8). Deterministic first; model predictions versioned.
///
/// TODO(M3/M4): implement schema validation, quality gates, feature adapter,
/// classifier interface, deterministic metrics, baselines, rule-based insights.
class AnalysisPipeline {
  const AnalysisPipeline();

  Future<List<EventAnalysis>> analyzeEvents(List<CandidateEvent> events) async {
    // TODO(M4): run versioned feature-based classifier after labeled pilot.
    // Preserve probabilities and unknown/low-confidence outputs.
    return const [];
  }

  Future<List<SessionMetric>> computeSessionMetrics(String sessionUuid) async {
    // TODO(M3): deterministic metrics only from events meeting quality/classification
    // thresholds. Include denominators and evidence class.
    return const [];
  }
}
