import 'dart:io';
import 'dart:typed_data';

import 'package:flutter/material.dart';

import '../../analysis/session_report.dart';
import '../../analysis/session_report_builder.dart';
import '../../domain/entities/session_metric.dart';
import '../../domain/repositories/session_repository.dart';
import '../../domain/repositories/sync_artifact_repository.dart';
import '../../export/session_export_service.dart';
import '../../protocol/session_file_v0.dart';
import '../widgets/metrics_dashboard.dart';

/// Session report skeleton (§7, M3).
///
/// Deterministic report from committed session/events and optional raw sync
/// artifact references via repository boundaries. No ML claims; clearly labeled
/// pending validation.
class SessionReportScreen extends StatefulWidget {
  const SessionReportScreen({
    super.key,
    required this.sessionUuid,
    required this.sessionRepository,
    this.syncArtifactRepository,
    this.reportBuilder,
    this.exportService,
    this.title = 'Session Report',
  });

  final String sessionUuid;
  final SessionRepository sessionRepository;
  final SyncArtifactRepository? syncArtifactRepository;
  final SessionReportBuilder? reportBuilder;
  final SessionExportService? exportService;
  final String title;

  @override
  State<SessionReportScreen> createState() => _SessionReportScreenState();
}

class _SessionReportScreenState extends State<SessionReportScreen> {
  late final SessionReportBuilder _builder;
  late final SessionExportService _exportService;
  late Future<SessionReport?> _reportFuture;
  SessionReport? _lastReport;
  bool _exporting = false;

  @override
  void initState() {
    super.initState();
    _builder = widget.reportBuilder ??
        SessionReportBuilder(
          sessionRepository: widget.sessionRepository,
          syncArtifactRepository: widget.syncArtifactRepository,
        );
    _exportService = widget.exportService ??
        LocalSessionExportServiceStub(
          baseDirectory: Directory(
            '${Directory.systemTemp.path}/paddle_mobile_exports',
          ),
        );
    _reportFuture = _builder.build(widget.sessionUuid).then((r) {
      if (mounted) {
        setState(() => _lastReport = r);
      } else {
        _lastReport = r;
      }
      return r;
    });
  }

  Future<void> _prepareExport() async {
    final report = _lastReport;
    if (report == null || _exporting) return;
    setState(() => _exporting = true);
    try {
      final bundle = await _exportService.prepareSessionExport(report);
      if (!mounted) return;
      final labels = bundle.metadata.privacyLabels
          .map((l) => '• ${l.description}')
          .join('\n');
      final parsedIncluded =
          bundle.metadata.parsedDraftSessionFileSummaryIncluded;
      final fileKinds = bundle.files.map((f) => f.kind).join(', ');
      setState(() => _exporting = false);
      await showDialog<void>(
        context: context,
        builder: (dialogContext) => AlertDialog(
          key: const Key('session-report-export-dialog'),
          title: const Text('Local export prepared (draft)'),
          content: SingleChildScrollView(
            child: Column(
              crossAxisAlignment: CrossAxisAlignment.start,
              mainAxisSize: MainAxisSize.min,
              children: [
                const Text(
                  'Local-only export. No cloud upload performed. Files are local share-prep artifacts.',
                  key: Key('session-report-export-no-cloud-label'),
                ),
                const SizedBox(height: 8),
                Text(
                  'Output path: ${bundle.outputDirectoryPath}',
                  key: const Key('session-report-export-output-path'),
                ),
                const SizedBox(height: 8),
                Text(
                  'Parsed draft session-file summary: ${parsedIncluded ? 'Included' : 'Not included'}',
                  key: const Key(
                    'session-report-export-parsed-summary-status',
                  ),
                ),
                const SizedBox(height: 8),
                Text(
                  'Files: $fileKinds',
                  key: const Key('session-report-export-files'),
                ),
                const SizedBox(height: 8),
                const Text('Privacy labels:'),
                Text(
                  labels,
                  key: const Key('session-report-export-privacy-labels'),
                ),
              ],
            ),
          ),
          actions: [
            TextButton(
              onPressed: () => Navigator.of(dialogContext).pop(),
              child: const Text('Close'),
            ),
          ],
        ),
      );
    } catch (e) {
      if (!mounted) return;
      ScaffoldMessenger.of(context).showSnackBar(
        SnackBar(content: Text('Export failed: $e')),
      );
    } finally {
      if (mounted) setState(() => _exporting = false);
    }
  }

  @override
  Widget build(BuildContext context) {
    final canExport = !_exporting && _lastReport != null;
    return Scaffold(
      appBar: AppBar(
        title: Text(widget.title),
        actions: [
          IconButton(
            key: const Key('session-report-export-button'),
            tooltip: 'Prepare local export (draft, no cloud upload)',
            onPressed: canExport ? _prepareExport : null,
            icon: _exporting
                ? const SizedBox(
                    width: 20,
                    height: 20,
                    child: CircularProgressIndicator(strokeWidth: 2),
                  )
                : const Icon(Icons.upload_file),
          ),
        ],
      ),
      body: FutureBuilder<SessionReport?>(
        future: _reportFuture,
        builder: (context, snapshot) {
          if (snapshot.connectionState != ConnectionState.done) {
            return const Center(child: CircularProgressIndicator());
          }
          if (snapshot.hasError) {
            return Center(
              child: Padding(
                padding: const EdgeInsets.all(16),
                child: Text('Failed to load report: ${snapshot.error}'),
              ),
            );
          }
          final report = snapshot.data;
          if (report == null) {
            return const Center(child: Text('Session not found.'));
          }
          return _ReportBody(report: report);
        },
      ),
    );
  }
}

class _ReportBody extends StatelessWidget {
  const _ReportBody({required this.report});

  final SessionReport report;

  @override
  Widget build(BuildContext context) {
    return ListView(
      padding: const EdgeInsets.all(16),
      children: [
        _PendingValidationBanner(report: report),
        const SizedBox(height: 12),
        MetricsDashboard(
          metrics: report.deterministicMetrics,
          title: 'Paddle metrics (deterministic)',
        ),
        const SizedBox(height: 12),
        _SessionSummaryCard(report: report),
        const SizedBox(height: 12),
        _RawSyncArtifactCard(report: report),
        if (report.rawSyncArtifact?.rawBytes != null) ...[
          const SizedBox(height: 12),
          _ParsedSessionFileSummaryCard(
            rawBytes: report.rawSyncArtifact!.rawBytes!,
          ),
        ],
        const SizedBox(height: 12),
        _DeterministicCountsCard(report: report),
        const SizedBox(height: 12),
        _MetricsCard(metrics: report.metrics),
        const SizedBox(height: 12),
        _CaveatsCard(caveats: report.qualityCaveats),
        const SizedBox(height: 12),
        const _EvidenceAndAvailabilityCard(),
      ],
    );
  }
}

class _PendingValidationBanner extends StatelessWidget {
  const _PendingValidationBanner({required this.report});

  final SessionReport report;

  @override
  Widget build(BuildContext context) {
    final colorScheme = Theme.of(context).colorScheme;
    return Card(
      key: const Key('pending-validation-banner'),
      color: colorScheme.secondaryContainer,
      child: Padding(
        padding: const EdgeInsets.all(16),
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            Text(
              'Pending validation',
              style: Theme.of(context).textTheme.titleMedium?.copyWith(
                    color: colorScheme.onSecondaryContainer,
                  ),
            ),
            const SizedBox(height: 8),
            Text(
              report.pendingValidationLabel,
              key: const Key('pending-validation-label'),
              style: TextStyle(color: colorScheme.onSecondaryContainer),
            ),
            const SizedBox(height: 8),
            Text(
              'No ML claims: stroke classification/model outputs are not included in this skeleton.',
              key: const Key('no-ml-claims-label'),
              style: TextStyle(color: colorScheme.onSecondaryContainer),
            ),
          ],
        ),
      ),
    );
  }
}

class _SessionSummaryCard extends StatelessWidget {
  const _SessionSummaryCard({required this.report});

  final SessionReport report;

  @override
  Widget build(BuildContext context) {
    final session = report.session;
    return Card(
      child: Padding(
        padding: const EdgeInsets.all(16),
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            Text('Session summary',
                style: Theme.of(context).textTheme.titleMedium),
            const SizedBox(height: 8),
            _row('Session', session.sessionUuid),
            _row('Device', session.deviceId),
            _row('Sport', session.sport),
            _row('Sync state', session.syncState.name),
            _row('Integrity', session.integrityStatus),
          ],
        ),
      ),
    );
  }

  Widget _row(String label, String value) => Padding(
        padding: const EdgeInsets.only(bottom: 4),
        child: Text('$label: $value'),
      );
}

class _RawSyncArtifactCard extends StatelessWidget {
  const _RawSyncArtifactCard({required this.report});

  final SessionReport report;

  @override
  Widget build(BuildContext context) {
    final artifact = report.rawSyncArtifact;
    return Card(
      key: const Key('raw-sync-artifact-card'),
      child: Padding(
        padding: const EdgeInsets.all(16),
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            Text(
              'Raw sync artifact (committed repo data)',
              style: Theme.of(context).textTheme.titleMedium,
            ),
            const SizedBox(height: 8),
            Text(
              'Source: committed local artifact store. Raw bytes/reference only; no ML claims.',
              key: const Key('raw-sync-artifact-no-ml-label'),
              style: Theme.of(context).textTheme.bodySmall,
            ),
            const SizedBox(height: 8),
            if (artifact == null)
              const Text(
                'Artifact status: not found',
                key: Key('raw-sync-artifact-status'),
              )
            else ...[
              _row('Artifact status', 'present'),
              _row('Path/ref', artifact.pathOrBlobRef),
              _row('Byte length', '${artifact.byteLength}'),
              _row('Content digest', artifact.contentDigest),
              _row(
                'Verified at',
                artifact.verifiedAt?.toIso8601String() ?? 'not recorded',
              ),
              _row(
                'Committed at',
                artifact.committedAt?.toIso8601String() ?? 'not recorded',
              ),
              _row(
                'Chunk bitmap',
                artifact.chunkBitmap ?? 'not recorded',
              ),
            ],
          ],
        ),
      ),
    );
  }

  Widget _row(String label, String value) => Padding(
        padding: const EdgeInsets.only(bottom: 4),
        child: Text(
          '$label: $value',
          key: Key('raw-sync-artifact-$label'),
        ),
      );
}

class _DeterministicCountsCard extends StatelessWidget {
  const _DeterministicCountsCard({required this.report});

  final SessionReport report;

  @override
  Widget build(BuildContext context) {
    return Card(
      child: Padding(
        padding: const EdgeInsets.all(16),
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            Text('Deterministic counts',
                style: Theme.of(context).textTheme.titleMedium),
            const SizedBox(height: 8),
            _row('Candidate events', '${report.candidateEventCount}'),
            _row('CRC-OK events', '${report.crcOkCount}'),
            _row('CRC-failed events', '${report.crcFailedCount}'),
            _row('Quality-flagged events', '${report.qualityFlaggedEventCount}'),
            _row(
              'CRC-OK coverage',
              '${(report.crcOkCoverage * 100).toStringAsFixed(1)}% '
                  '(denominator: ${report.candidateEventCount})',
            ),
          ],
        ),
      ),
    );
  }

  Widget _row(String label, String value) => Padding(
        padding: const EdgeInsets.only(bottom: 4),
        child: Text('$label: $value'),
      );
}

class _MetricsCard extends StatelessWidget {
  const _MetricsCard({required this.metrics});

  final List<SessionMetric> metrics;

  @override
  Widget build(BuildContext context) {
    return Card(
      child: Padding(
        padding: const EdgeInsets.all(16),
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            Text('Metrics (deterministic)',
                style: Theme.of(context).textTheme.titleMedium),
            const SizedBox(height: 8),
            if (metrics.isEmpty)
              const Text('No metrics available.')
            else
              ...metrics.map(
                (m) => Padding(
                  padding: const EdgeInsets.only(bottom: 8),
                  child: Text(
                    '${m.metricName}: ${m.value} ${m.unit} '
                    '(evidence: ${m.evidenceClass.name}, '
                    'sample: ${m.sampleCount}/${m.denominator}, '
                    'version: ${m.formulaOrModelVersion})',
                    key: Key('metric-${m.metricName}'),
                  ),
                ),
              ),
          ],
        ),
      ),
    );
  }
}

class _CaveatsCard extends StatelessWidget {
  const _CaveatsCard({required this.caveats});

  final List<String> caveats;

  @override
  Widget build(BuildContext context) {
    return Card(
      child: Padding(
        padding: const EdgeInsets.all(16),
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            Text('Quality caveats',
                style: Theme.of(context).textTheme.titleMedium),
            const SizedBox(height: 8),
            if (caveats.isEmpty)
              const Text('No caveats.')
            else
              ...caveats.map(
                (c) => Padding(
                  padding: const EdgeInsets.only(bottom: 4),
                  child: Text('• $c'),
                ),
              ),
          ],
        ),
      ),
    );
  }
}

String _formatDraftSessionUuid(List<int> bytes) {
  final hex = bytes.map((b) => b.toRadixString(16).padLeft(2, '0')).join();
  return '${hex.substring(0, 8)}-${hex.substring(8, 12)}-'
      '${hex.substring(12, 16)}-${hex.substring(16, 20)}-'
      '${hex.substring(20, 32)}';
}

class _ParsedSessionFileSummaryCard extends StatelessWidget {
  const _ParsedSessionFileSummaryCard({required this.rawBytes});

  final Uint8List rawBytes;

  @override
  Widget build(BuildContext context) {
    final theme = Theme.of(context);
    String? parseError;
    SessionFileV0Draft? parsed;
    try {
      parsed = SessionFileV0Draft.parse(rawBytes, verifyCrc16Placeholder: false);
    } catch (e) {
      parseError = '$e';
    }
    final parsedFile = parsed;

    final header = parsedFile?.header;
    final trailer = parsedFile?.trailer;
    final sessionUuidBytes =
        header?.deviceSessionUuid ?? trailer?.deviceSessionUuid;
    final sessionUuid =
        sessionUuidBytes == null ? null : _formatDraftSessionUuid(sessionUuidBytes);

    String yn(bool? value) {
      if (value == null) return 'n/a';
      return value ? 'yes' : 'no';
    }

    String statusText(int? value) => value?.toString() ?? 'n/a';

    final frameFlags = parsedFile?.frames
            .map((f) => f.payloadCrc16PlaceholderValid)
            .toList(growable: false) ??
        const <bool>[];
    final frameFlagsText = frameFlags.isEmpty
        ? 'n/a'
        : frameFlags.map((v) => v ? 'valid' : 'invalid').join(', ');
    final allFramePayloadCrcValid =
        frameFlags.isEmpty ? null : frameFlags.every((v) => v);

    return Card(
      key: const Key('parsed-session-file-summary-card'),
      child: Padding(
        padding: const EdgeInsets.all(16),
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            Text(
              'Parsed session-file summary (from raw sync artifact)',
              style: theme.textTheme.titleMedium,
            ),
            const SizedBox(height: 4),
            Text(
              'DRAFT/TBD/NOT FINAL — parsed via SessionFileV0Draft from committed raw artifact bytes. No ML claims.',
              key: const Key('parsed-session-file-summary-label'),
              style: theme.textTheme.bodySmall,
            ),
            const SizedBox(height: 8),
            if (parseError != null)
              Text(
                'Parse error: $parseError',
                key: const Key('parsed-session-file-parse-error'),
              )
            else if (parsedFile != null) ...[
              _row('Session UUID', sessionUuid ?? 'n/a',
                  key: const Key('parsed-session-file-session-uuid')),
              _row('Parsed event count', '${parsedFile.events.length}',
                  key: const Key('parsed-session-file-event-count')),
              _row('Header event count', header?.eventCount.toString() ?? 'n/a',
                  key: const Key('parsed-session-file-header-event-count')),
              _row(
                'Trailer final event count',
                trailer?.finalEventCount.toString() ?? 'n/a',
                key: const Key('parsed-session-file-trailer-event-count'),
              ),
              _row('Header session status', statusText(header?.sessionStatus),
                  key: const Key('parsed-session-file-header-status')),
              _row('Trailer session status', statusText(trailer?.sessionStatus),
                  key: const Key('parsed-session-file-trailer-status')),
              _row(
                'Header CRC placeholder valid',
                yn(header?.crc16PlaceholderValid),
                key: const Key('parsed-session-file-header-crc-valid'),
              ),
              _row(
                'Trailer CRC placeholder valid',
                yn(trailer?.crc16PlaceholderValid),
                key: const Key('parsed-session-file-trailer-crc-valid'),
              ),
              _row(
                'Frame payload CRC placeholder flags',
                frameFlagsText,
                key: const Key('parsed-session-file-frame-payload-crc-flags'),
              ),
              _row(
                'All frame payload CRCs valid',
                yn(allFramePayloadCrcValid),
                key:
                    const Key('parsed-session-file-all-frame-payload-crc-valid'),
              ),
              _row(
                'Checkpoint count',
                '${parsedFile.checkpoints.length}',
                key: const Key('parsed-session-file-checkpoint-count'),
              ),
            ],
          ],
        ),
      ),
    );
  }

  Widget _row(String label, String value, {Key? key}) {
    return Padding(
      padding: const EdgeInsets.only(bottom: 4),
      child: Text('$label: $value', key: key),
    );
  }
}

class _EvidenceAndAvailabilityCard extends StatelessWidget {
  const _EvidenceAndAvailabilityCard();

  @override
  Widget build(BuildContext context) {
    return Card(
      key: const Key('evidence-availability-card'),
      child: Padding(
        padding: const EdgeInsets.all(16),
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            Text('Evidence & availability', style: Theme.of(context).textTheme.titleMedium),
            const SizedBox(height: 8),
            const Text(
              'Evidence labels used in this report:\n'
              '• measured — directly computed from recorded sensor/session data.\n'
              '• proxy — deterministic estimate derived from measured signals (DRAFT).\n'
              '• model — would come from a validated model (not used here).\n'
              '• unavailable — no real data source / not measured.',
            ),
            const SizedBox(height: 8),
            Text('Unavailable signals', style: Theme.of(context).textTheme.titleSmall),
            const SizedBox(height: 4),
            const Text(
              '• Heart rate / HR zones: unavailable (no HR sensor).\n'
              '• UWB / court position: unavailable (no UWB/location data).\n'
              '• Ball speed / shot outcome: unavailable (not measured).\n'
              '• ML stroke classification: unavailable (no validated model; no ML claims shown).',
            ),
          ],
        ),
      ),
    );
  }
}
