import '../domain/entities/candidate_event.dart';
import '../domain/entities/raw_sync_artifact.dart';
import '../domain/entities/session.dart';
import '../domain/entities/session_metric.dart';
import '../domain/repositories/session_repository.dart';
import '../domain/repositories/sync_artifact_repository.dart';
import 'session_report.dart';

/// Builds deterministic session report skeletons from repository boundaries.
///
/// Uses committed session metadata, decoded candidate events, and optional raw
/// sync artifact references from local repositories. No ML claims; any
/// model-backed/classification output is marked pending validation and is not
/// presented as validated truth.
class SessionReportBuilder {
  const SessionReportBuilder({
    required this.sessionRepository,
    this.syncArtifactRepository,
  });

  final SessionRepository sessionRepository;
  final SyncArtifactRepository? syncArtifactRepository;

  static const String pendingValidationLabel =
      'Pending validation: deterministic skeleton only. '
      'No ML stroke classification or validated performance claims.';

  Future<SessionReport?> build(String sessionUuid) async {
    final session = await sessionRepository.getSession(sessionUuid);
    if (session == null) return null;
    final events = await sessionRepository.listCandidateEvents(sessionUuid);
    RawSyncArtifact? artifact;
    try {
      artifact = await syncArtifactRepository?.getArtifact(sessionUuid);
    } catch (_) {
      // Missing/unreadable artifact should not block report rendering.
      artifact = null;
    }
    return buildFromSessionAndEvents(
      session: session,
      events: events,
      rawSyncArtifact: artifact,
    );
  }

  SessionReport buildFromSessionAndEvents({
    required Session session,
    required List<CandidateEvent> events,
    RawSyncArtifact? rawSyncArtifact,
  }) {
    final candidateEventCount = events.length;
    final crcOkCount = events.where((e) => e.crcOk).length;
    final crcFailedCount = candidateEventCount - crcOkCount;
    final qualityFlaggedEventCount =
        events.where((e) => e.qualityFlags != 0).length;

    final caveats = <String>[
      if (session.syncState != SessionSyncState.committed)
        'Session sync state is ${session.syncState.name}; report is provisional.',
      if (session.integrityStatus.toLowerCase() != 'verified')
        'Integrity status is ${session.integrityStatus}; verify before relying on report.',
      if (crcFailedCount > 0)
        '$crcFailedCount event(s) failed CRC and are excluded from usable counts.',
      if (qualityFlaggedEventCount > 0)
        '$qualityFlaggedEventCount event(s) have quality flags; inspect before interpretation.',
      if (candidateEventCount == 0)
        'No candidate events available for this session.',
      if (rawSyncArtifact == null)
        'No raw sync artifact reference found in committed artifact store; report uses committed session/events only.',
      if (rawSyncArtifact != null && rawSyncArtifact.committedAt == null)
        'Raw sync artifact is present but not marked committed; treat artifact metadata as provisional.',
    ];

    final metrics = <SessionMetric>[
      SessionMetric(
        sessionUuid: session.sessionUuid,
        metricName: 'Candidate events',
        value: candidateEventCount,
        unit: 'count',
        evidenceClass: EvidenceClass.measured,
        formulaOrModelVersion: 'session-report-skeleton-v1',
        sampleCount: candidateEventCount,
        denominator: candidateEventCount,
        confidenceOrCoverage: candidateEventCount == 0 ? 0 : 1,
      ),
      SessionMetric(
        sessionUuid: session.sessionUuid,
        metricName: 'CRC-OK events',
        value: crcOkCount,
        unit: 'count',
        evidenceClass: EvidenceClass.measured,
        formulaOrModelVersion: 'session-report-skeleton-v1',
        sampleCount: crcOkCount,
        denominator: candidateEventCount,
        confidenceOrCoverage:
            candidateEventCount == 0 ? 0 : crcOkCount / candidateEventCount,
      ),
      SessionMetric(
        sessionUuid: session.sessionUuid,
        metricName: 'Quality-flagged events',
        value: qualityFlaggedEventCount,
        unit: 'count',
        evidenceClass: EvidenceClass.measured,
        formulaOrModelVersion: 'session-report-skeleton-v1',
        sampleCount: qualityFlaggedEventCount,
        denominator: candidateEventCount,
        confidenceOrCoverage: candidateEventCount == 0
            ? 0
            : qualityFlaggedEventCount / candidateEventCount,
      ),
    ];

    return SessionReport(
      session: session,
      candidateEventCount: candidateEventCount,
      crcOkCount: crcOkCount,
      crcFailedCount: crcFailedCount,
      qualityFlaggedEventCount: qualityFlaggedEventCount,
      metrics: List<SessionMetric>.unmodifiable(metrics),
      qualityCaveats: List<String>.unmodifiable(caveats),
      isPendingValidation: true,
      pendingValidationLabel: pendingValidationLabel,
      rawSyncArtifact: rawSyncArtifact,
    );
  }
}
