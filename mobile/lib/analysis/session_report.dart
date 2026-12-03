import '../domain/entities/session.dart';
import '../domain/entities/session_metric.dart';

/// Deterministic session report skeleton.
///
/// Computed from committed session metadata and decoded candidate events.
/// No ML claims; model-backed insights are explicitly pending validation.
class SessionReport {
  const SessionReport({
    required this.session,
    required this.candidateEventCount,
    required this.crcOkCount,
    required this.crcFailedCount,
    required this.qualityFlaggedEventCount,
    required this.metrics,
    required this.qualityCaveats,
    required this.isPendingValidation,
    required this.pendingValidationLabel,
  });

  final Session session;
  final int candidateEventCount;
  final int crcOkCount;
  final int crcFailedCount;
  final int qualityFlaggedEventCount;
  final List<SessionMetric> metrics;
  final List<String> qualityCaveats;
  final bool isPendingValidation;
  final String pendingValidationLabel;

  int get usableEventCount => crcOkCount;

  double get crcOkCoverage =>
      candidateEventCount == 0 ? 0 : crcOkCount / candidateEventCount;
}
