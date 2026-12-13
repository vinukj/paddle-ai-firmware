import '../domain/entities/candidate_event.dart';
import '../domain/entities/raw_sync_artifact.dart';
import '../domain/entities/session.dart';
import '../domain/entities/session_metric.dart';
import '../domain/entities/session_summary.dart';
import '../domain/repositories/session_repository.dart';
import '../domain/repositories/sync_artifact_repository.dart';
import '../domain/repositories/court_axis_repository.dart';
import 'deterministic_metrics.dart';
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
    this.courtAxisRepository,
  });

  final SessionRepository sessionRepository;
  final SyncArtifactRepository? syncArtifactRepository;
  final CourtAxisRepository? courtAxisRepository;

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

    SessionBaselineComparison? baseline;
    try {
      baseline = await _buildBaseline(session, events);
    } catch (_) {
      baseline = null;
    }

    final report = buildFromSessionAndEvents(
      session: session,
      events: events,
      rawSyncArtifact: artifact,
      baselineComparison: baseline,
    );
    // Persist real computed summary locally when a CourtAxis repository is wired.
    final summary = report.sessionSummary;
    if (summary != null && courtAxisRepository != null) {
      try {
        await courtAxisRepository!.saveSessionSummary(summary);
      } catch (_) {
        // Persistence is best-effort; report remains the source of truth for this call.
      }
    }
    return report;
  }

  /// Computes a deterministic self-comparison baseline from other committed
  /// sessions in the same local repository. No synthetic data.
  Future<SessionBaselineComparison?> _buildBaseline(
    Session session,
    List<CandidateEvent> currentEvents,
  ) async {
    final all = await sessionRepository.listSessions();
    final others = all
        .where((s) => s.sessionUuid != session.sessionUuid)
        .where((s) => s.syncState == SessionSyncState.committed)
        .toList();
    if (others.isEmpty) return null;

    final current = DeterministicMetrics.fromEvents(currentEvents);
    var sumHitsPerMin = 0.0;
    var sumWorkload = 0.0;
    var sumPeakIntensity = 0.0;
    var sumConsistency = 0.0;
    var sumPerf = 0.0;
    var count = 0;

    for (final other in others) {
      final ev = await sessionRepository.listCandidateEvents(other.sessionUuid);
      if (ev.isEmpty) continue;
      final m = DeterministicMetrics.fromEvents(ev);
      sumHitsPerMin += m.acceptedHitsPerMinute;
      sumWorkload += m.workloadProxy;
      sumPeakIntensity += m.maxIntensityProxy;
      sumConsistency += m.consistencyScore;
      sumPerf += m.performanceScore;
      count++;
    }
    if (count == 0) return null;

    double avg(double s) => s / count;
    return SessionBaselineComparison(
      baselineSessionCount: count,
      hitsPerMinuteDelta: current.acceptedHitsPerMinute - avg(sumHitsPerMin),
      workloadProxyDelta: current.workloadProxy - avg(sumWorkload),
      peakIntensityDelta: current.maxIntensityProxy - avg(sumPeakIntensity),
      consistencyScoreDelta: current.consistencyScore - avg(sumConsistency),
      performanceScoreDelta: current.performanceScore - avg(sumPerf),
      baselineLabel: 'Average of $count prior committed session(s) (local)',
    );
  }

  SessionReport buildFromSessionAndEvents({
    required Session session,
    required List<CandidateEvent> events,
    RawSyncArtifact? rawSyncArtifact,
    SessionBaselineComparison? baselineComparison,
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

    final deterministic = DeterministicMetrics.fromEvents(events);
    final summary = _buildSummary(
      session: session,
      deterministic: deterministic,
      baselineComparison: baselineComparison,
      candidateEventCount: candidateEventCount,
      crcFailedCount: crcFailedCount,
    );
    final metrics = <SessionMetric>[
      ...deterministic.toSessionMetrics(session.sessionUuid),
      // keep explicit compatibility metrics
      SessionMetric(
        sessionUuid: session.sessionUuid,
        metricName: 'CRC-OK events (legacy field)',
        value: crcOkCount,
        unit: 'count',
        evidenceClass: EvidenceClass.measured,
        formulaOrModelVersion: 'session-report-skeleton-v1',
        sampleCount: crcOkCount,
        denominator: candidateEventCount,
        confidenceOrCoverage:
            candidateEventCount == 0 ? 0 : crcOkCount / candidateEventCount,
      ),
    ];

    if (baselineComparison != null) {
      caveats.add(
        'Baseline comparison uses ${baselineComparison.baselineSessionCount} local committed session(s); deterministic self-comparison only.',
      );
    }
    caveats.add(
      'Stroke classification, heart rate, UWB, calories, distance, steps, and ball outcome are unavailable/unknown (no real source wired).',
    );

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
      deterministicMetrics: deterministic,
      sessionSummary: summary,
      baselineComparison: baselineComparison,
    );
  }

  static SessionSummary _buildSummary({
    required Session session,
    required DeterministicMetrics deterministic,
    required SessionBaselineComparison? baselineComparison,
    required int candidateEventCount,
    required int crcFailedCount,
  }) {
    final start = session.wallClockAnchor ??
        DateTime.fromMillisecondsSinceEpoch(session.startMonoMs);
    final end = session.endMonoMs == null
        ? null
        : (session.wallClockAnchor != null
            ? session.wallClockAnchor!.add(
                Duration(milliseconds: (session.endMonoMs! - session.startMonoMs).clamp(0, 1 << 30)),
              )
            : DateTime.fromMillisecondsSinceEpoch(session.endMonoMs!));
    final durationSeconds = session.endMonoMs == null
        ? (deterministic.elapsedMs / 1000.0)
        : ((session.endMonoMs! - session.startMonoMs).clamp(0, 1 << 30) / 1000.0);
    final activeDurationSeconds = deterministic.elapsedMs / 1000.0;

    return SessionSummary(
      sessionUuid: session.sessionUuid,
      deviceId: session.deviceId,
      playerId: session.playerId,
      startedAt: start,
      endedAt: end,
      durationSeconds: durationSeconds,
      activeDurationSeconds: activeDurationSeconds,
      totalDetectedHits: deterministic.candidateCount,
      acceptedHits: deterministic.acceptedCount,
      rejectedHits: crcFailedCount,
      hitsPerMinute: deterministic.acceptedHitsPerMinute,
      peakIntensityProxy: deterministic.maxIntensityProxy,
      averageIntensityProxy: deterministic.avgIntensityProxy,
      workloadProxy: deterministic.workloadProxy,
      performanceScore: deterministic.performanceScore,
      consistencyScore: deterministic.consistencyScore,
      timingConsistencySdMs: deterministic.timingConsistencySdMs,
      smoothnessIndex: deterministic.smoothnessIndex,
      momentumQuarterScores: deterministic.momentumQuarterScores,
      intensityBins: deterministic.intensityBins,
      baselineComparison: baselineComparison,
      caloriesKcal: null,
      averageHeartRateBpm: null,
      maxHeartRateBpm: null,
      distanceMeters: null,
      steps: null,
      strokeBreakdown: const <String, int>{},
      unavailableFields: const <String, String>{
        'strokeClassification': 'No validated ML stroke-classification model wired.',
        'heartRate': 'No HR sensor/data source.',
        'uwbPosition': 'No UWB data source.',
        'ballOutcome': 'No validated ball-outcome source.',
        'calories': 'No physiological model/source.',
        'distance': 'No location source.',
        'steps': 'No step source.',
      },
      evidenceNotes: <String>[
        'All hit/intensity/timing metrics are deterministic from real captured events (or explicitly labeled proxy).',
        'No ML stroke classification, HR, UWB, ball outcome, calories, or distance inferred.',
        'candidateEventCount=$candidateEventCount accepted=${deterministic.acceptedCount} crcFailed=$crcFailedCount',
      ],
    );
  }
}
