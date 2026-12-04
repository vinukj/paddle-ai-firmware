import '../domain/entities/raw_sync_artifact.dart';
import '../domain/entities/session.dart';
import '../domain/entities/session_metric.dart';
import 'deterministic_metrics.dart';

/// Deterministic session report skeleton.
///
/// Computed from committed session metadata and decoded candidate events.
/// May optionally include a raw sync artifact reference from the committed
/// local artifact store. No ML claims; model-backed insights are explicitly
/// pending validation.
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
    this.rawSyncArtifact,
    this.deterministicMetrics = DeterministicMetrics.empty,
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

  /// Optional immutable raw sync artifact reference for the session.
  ///
  /// This is committed repository/artifact-store data, not an ML output.
  final RawSyncArtifact? rawSyncArtifact;

  /// Deterministic/proxy metrics computed from committed candidate events.
  final DeterministicMetrics deterministicMetrics;

  int get usableEventCount => crcOkCount;

  double get crcOkCoverage =>
      candidateEventCount == 0 ? 0 : crcOkCount / candidateEventCount;

  bool get hasRawSyncArtifact => rawSyncArtifact != null;
}
