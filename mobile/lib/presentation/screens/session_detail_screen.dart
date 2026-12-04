import 'dart:io';
import 'dart:typed_data';

import 'package:flutter/material.dart';

import '../../analysis/session_report_builder.dart';
import '../../domain/entities/raw_sync_artifact.dart';
import '../../domain/entities/session.dart';
import '../../domain/repositories/session_repository.dart';
import '../../domain/repositories/sync_artifact_repository.dart';
import '../../export/session_export_service.dart';
import '../../protocol/session_file_v0.dart';

/// Session detail screen (§7).
///
/// Shows committed/session metadata, raw sync artifact presence, and parsed
/// draft session-file summary/event counts when artifact bytes are available.
/// Deterministic repository data only; no ML claims.
class SessionDetailScreen extends StatefulWidget {
  const SessionDetailScreen({
    super.key,
    required this.sessionUuid,
    required this.sessionRepository,
    this.syncArtifactRepository,
    this.reportBuilder,
    this.exportService,
    this.title = 'Session Detail',
  });

  final String sessionUuid;
  final SessionRepository sessionRepository;
  final SyncArtifactRepository? syncArtifactRepository;
  final SessionReportBuilder? reportBuilder;
  final SessionExportService? exportService;
  final String title;

  @override
  State<SessionDetailScreen> createState() => _SessionDetailScreenState();
}

class _SessionDetailData {
  const _SessionDetailData({required this.session, required this.artifact});

  final Session? session;
  final RawSyncArtifact? artifact;
}

class _SessionDetailScreenState extends State<SessionDetailScreen> {
  late Future<_SessionDetailData> _dataFuture;
  late final SessionReportBuilder _reportBuilder;
  late final SessionExportService _exportService;
  bool _exporting = false;

  @override
  void initState() {
    super.initState();
    _reportBuilder = widget.reportBuilder ??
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
    _dataFuture = _load();
  }

  Future<void> _prepareExport() async {
    if (_exporting) return;
    setState(() => _exporting = true);
    try {
      final report = await _reportBuilder.build(widget.sessionUuid);
      if (!mounted) return;
      if (report == null) {
        ScaffoldMessenger.of(context).showSnackBar(
          const SnackBar(content: Text('Session not found for export.')),
        );
        return;
      }
      final bundle = await _exportService.prepareSessionExport(report);
      if (!mounted) return;
      final labels = bundle.metadata.privacyLabels
          .map((l) => '• ${l.description}')
          .join('\n');
      setState(() => _exporting = false);
      await showDialog<void>(
        context: context,
        builder: (dialogContext) => AlertDialog(
          key: const Key('session-detail-export-dialog'),
          title: const Text('Local export prepared (draft)'),
          content: SingleChildScrollView(
            child: Column(
              crossAxisAlignment: CrossAxisAlignment.start,
              mainAxisSize: MainAxisSize.min,
              children: [
                const Text(
                  'Local-only export. No cloud upload performed. Files are local share-prep artifacts.',
                  key: Key('session-detail-export-no-cloud-label'),
                ),
                const SizedBox(height: 8),
                Text(
                  'Output path: ${bundle.outputDirectoryPath}',
                  key: const Key('session-detail-export-output-path'),
                ),
                const SizedBox(height: 8),
                const Text('Privacy labels:'),
                Text(
                  labels,
                  key: const Key('session-detail-export-privacy-labels'),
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

  Future<_SessionDetailData> _load() async {
    final session = await widget.sessionRepository.getSession(widget.sessionUuid);
    RawSyncArtifact? artifact;
    try {
      artifact =
          await widget.syncArtifactRepository?.getArtifact(widget.sessionUuid);
    } catch (_) {
      artifact = null;
    }
    return _SessionDetailData(session: session, artifact: artifact);
  }

  Future<void> _deleteLocalArtifact(Session session) async {
    final repo = widget.syncArtifactRepository;
    if (repo == null) return;
    final artifact = await repo.getArtifact(session.sessionUuid);
    if (artifact == null || !mounted) return;

    if (!canCleanupLocalSyncArtifact(session.syncState)) {
      ScaffoldMessenger.of(context).showSnackBar(
        SnackBar(
          content: Text(
            localSyncArtifactCleanupBlockedReason(session.syncState),
          ),
        ),
      );
      return;
    }

    if (!mounted) return;
    final confirmed = await showDialog<bool>(
      context: context,
      builder: (dialogContext) {
        return AlertDialog(
          key: const Key('session-detail-delete-local-artifact-dialog'),
          title: const Text('Delete local raw artifact?'),
          content: Text(
            'Delete the local raw sync artifact for ${session.sessionUuid}? '
            'This removes local raw bytes used for reprocessing. Session '
            'metadata and commit records remain. This cannot be undone.',
          ),
          actions: [
            TextButton(
              onPressed: () => Navigator.of(dialogContext).pop(false),
              child: const Text('Cancel'),
            ),
            FilledButton(
              key: const Key('session-detail-confirm-delete-local-artifact'),
              onPressed: () => Navigator.of(dialogContext).pop(true),
              child: const Text('Delete local artifact'),
            ),
          ],
        );
      },
    );

    if (confirmed != true || !mounted) return;
    if (!canCleanupLocalSyncArtifact(session.syncState)) return;

    await repo.deleteArtifact(session.sessionUuid);
    if (!mounted) return;
    setState(() {
      _dataFuture = _load();
    });
    ScaffoldMessenger.of(context).showSnackBar(
      SnackBar(
        content:
            Text('Deleted local artifact for ${session.sessionUuid}.'),
      ),
    );
  }

  @override
  Widget build(BuildContext context) {
    return Scaffold(
      appBar: AppBar(
        title: Text(widget.title),
        actions: [
          IconButton(
            key: const Key('session-detail-export-button'),
            tooltip: 'Prepare local export (draft, no cloud upload)',
            onPressed: _exporting ? null : _prepareExport,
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
      body: FutureBuilder<_SessionDetailData>(
        future: _dataFuture,
        builder: (context, snapshot) {
          if (snapshot.connectionState != ConnectionState.done) {
            return const Center(child: CircularProgressIndicator());
          }
          if (snapshot.hasError) {
            return Center(
              child: Padding(
                padding: const EdgeInsets.all(16),
                child: Text('Failed to load session detail: ${snapshot.error}'),
              ),
            );
          }
          final data = snapshot.data;
          final session = data?.session;
          if (session == null) {
            return const Center(
              child: Text(
                'Session not found.',
                key: Key('session-detail-not-found'),
              ),
            );
          }
          return _SessionDetailBody(
            session: session,
            artifact: data?.artifact,
            onDeleteLocalArtifact:
                widget.syncArtifactRepository == null
                    ? null
                    : () => _deleteLocalArtifact(session),
          );
        },
      ),
    );
  }
}

class _SessionDetailBody extends StatelessWidget {
  const _SessionDetailBody({
    required this.session,
    required this.artifact,
    this.onDeleteLocalArtifact,
  });

  final Session session;
  final RawSyncArtifact? artifact;
  final VoidCallback? onDeleteLocalArtifact;

  @override
  Widget build(BuildContext context) {
    return ListView(
      padding: const EdgeInsets.all(16),
      children: [
        const _DraftNoMlBanner(),
        const SizedBox(height: 12),
        _SessionMetadataCard(session: session),
        const SizedBox(height: 12),
        _RawSyncArtifactPresenceCard(
          session: session,
          artifact: artifact,
          onDeleteLocalArtifact: onDeleteLocalArtifact,
        ),
        if (artifact?.rawBytes != null) ...[
          const SizedBox(height: 12),
          _ParsedSessionFileSummaryCard(rawBytes: artifact!.rawBytes!),
        ],
      ],
    );
  }
}

class _DraftNoMlBanner extends StatelessWidget {
  const _DraftNoMlBanner();

  @override
  Widget build(BuildContext context) {
    final colorScheme = Theme.of(context).colorScheme;
    return Card(
      key: const Key('session-detail-draft-banner'),
      color: colorScheme.secondaryContainer,
      child: Padding(
        padding: const EdgeInsets.all(16),
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            Text(
              'Session detail (DRAFT)',
              style: Theme.of(context).textTheme.titleMedium?.copyWith(
                    color: colorScheme.onSecondaryContainer,
                  ),
            ),
            const SizedBox(height: 8),
            Text(
              'Shows committed/session metadata and raw sync artifact presence from local repositories. '
              'Parsed session-file summary is DRAFT/TBD/NOT FINAL when artifact bytes are available.',
              key: const Key('session-detail-draft-label'),
              style: TextStyle(color: colorScheme.onSecondaryContainer),
            ),
            const SizedBox(height: 8),
            Text(
              'No ML claims: no model classification or validated performance claims are shown.',
              key: const Key('session-detail-no-ml-label'),
              style: TextStyle(color: colorScheme.onSecondaryContainer),
            ),
          ],
        ),
      ),
    );
  }
}

class _SessionMetadataCard extends StatelessWidget {
  const _SessionMetadataCard({required this.session});

  final Session session;

  @override
  Widget build(BuildContext context) {
    return Card(
      key: const Key('session-detail-metadata-card'),
      child: Padding(
        padding: const EdgeInsets.all(16),
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            Text(
              'Committed session metadata',
              style: Theme.of(context).textTheme.titleMedium,
            ),
            const SizedBox(height: 8),
            _row('Session UUID', session.sessionUuid),
            _row('Device ID', session.deviceId),
            _row('Player ID', session.playerId),
            _row('Setup ID', session.setupId),
            _row('Sport', session.sport),
            _row('Start mono ms', '${session.startMonoMs}'),
            _row('End mono ms', session.endMonoMs?.toString() ?? 'n/a'),
            _row(
              'Wall clock anchor',
              session.wallClockAnchor?.toIso8601String() ?? 'n/a',
            ),
            _row('Firmware version', session.firmwareVersion),
            _row('Protocol version', session.protocolVersion),
            _row('Schema version', '${session.schemaVersion}'),
            _row('Event count', '${session.eventCount}'),
            _row('Expected bytes', '${session.expectedBytes}'),
            _row('Digest', session.digest),
            _row('Integrity status', session.integrityStatus),
            _row('Sync state', session.syncState.name),
            _row(
              'Overflow/incomplete flags',
              session.overflowIncompleteFlags.isEmpty
                  ? 'none'
                  : session.overflowIncompleteFlags.join(', '),
            ),
            _row(
              'Sensor config keys',
              session.sensorConfig.isEmpty
                  ? 'none'
                  : (session.sensorConfig.keys.toList()..sort()).join(', '),
            ),
            _row(
              'Quality summary keys',
              session.qualitySummary.isEmpty
                  ? 'none'
                  : (session.qualitySummary.keys.toList()..sort()).join(', '),
            ),
          ],
        ),
      ),
    );
  }

  Widget _row(String label, String value) {
    return Padding(
      padding: const EdgeInsets.only(bottom: 4),
      child: Text(
        '$label: $value',
        key: Key('session-detail-meta-$label'),
      ),
    );
  }
}

class _RawSyncArtifactPresenceCard extends StatelessWidget {
  const _RawSyncArtifactPresenceCard({
    required this.session,
    required this.artifact,
    this.onDeleteLocalArtifact,
  });

  final Session session;
  final RawSyncArtifact? artifact;
  final VoidCallback? onDeleteLocalArtifact;

  @override
  Widget build(BuildContext context) {
    final artifact = this.artifact;
    final artifactPresent = artifact != null;
    return Card(
      key: const Key('session-detail-artifact-card'),
      child: Padding(
        padding: const EdgeInsets.all(16),
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            Text(
              'Raw sync artifact presence',
              style: Theme.of(context).textTheme.titleMedium,
            ),
            const SizedBox(height: 8),
            Text(
              'Source: local sync artifact repository. Raw bytes/reference only; no ML claims.',
              key: const Key('session-detail-artifact-no-ml-label'),
              style: Theme.of(context).textTheme.bodySmall,
            ),
            const SizedBox(height: 8),
            _row(
              'Artifact present',
              artifact == null ? 'no' : 'yes',
              key: const Key('session-detail-artifact-present'),
            ),
            if (artifact == null)
              const Text(
                'Artifact status: not found',
                key: Key('session-detail-artifact-status'),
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
              _row(
                'Raw bytes available',
                artifact.rawBytes == null ? 'no' : 'yes',
                key: const Key('session-detail-artifact-raw-bytes-available'),
              ),
              if (onDeleteLocalArtifact != null && artifactPresent) ...[
                const SizedBox(height: 12),
                OutlinedButton.icon(
                  key: const Key('session-detail-delete-local-artifact'),
                  onPressed: canCleanupLocalSyncArtifact(session.syncState)
                      ? onDeleteLocalArtifact
                      : null,
                  icon: const Icon(Icons.cleaning_services_outlined),
                  label: const Text('Delete local artifact'),
                ),
                const SizedBox(height: 4),
                Text(
                  canCleanupLocalSyncArtifact(session.syncState)
                      ? 'Local artifact cleanup removes raw bytes used for reprocessing; session records remain.'
                      : localSyncArtifactCleanupBlockedReason(session.syncState),
                  key: Key(
                    canCleanupLocalSyncArtifact(session.syncState)
                        ? 'session-detail-local-artifact-cleanup-hint'
                        : 'session-detail-local-artifact-cleanup-blocked',
                  ),
                  style: Theme.of(context).textTheme.bodySmall,
                ),
              ],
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
      key: const Key('session-detail-parsed-summary-card'),
      child: Padding(
        padding: const EdgeInsets.all(16),
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            Text(
              'Parsed draft session-file summary (from raw artifact bytes)',
              style: theme.textTheme.titleMedium,
            ),
            const SizedBox(height: 4),
            Text(
              'DRAFT/TBD/NOT FINAL — parsed via SessionFileV0Draft from committed raw artifact bytes. No ML claims.',
              key: const Key('session-detail-parsed-summary-label'),
              style: theme.textTheme.bodySmall,
            ),
            const SizedBox(height: 8),
            if (parseError != null)
              Text(
                'Parse error: $parseError',
                key: const Key('session-detail-parsed-parse-error'),
              )
            else if (parsedFile != null) ...[
              _row('Session UUID', sessionUuid ?? 'n/a',
                  key: const Key('session-detail-parsed-session-uuid')),
              _row('Parsed event count', '${parsedFile.events.length}',
                  key: const Key('session-detail-parsed-event-count')),
              _row('Header event count', header?.eventCount.toString() ?? 'n/a',
                  key: const Key('session-detail-parsed-header-event-count')),
              _row(
                'Trailer final event count',
                trailer?.finalEventCount.toString() ?? 'n/a',
                key: const Key('session-detail-parsed-trailer-event-count'),
              ),
              _row('Frame count', '${parsedFile.frames.length}',
                  key: const Key('session-detail-parsed-frame-count')),
              _row(
                'Checkpoint count',
                '${parsedFile.checkpoints.length}',
                key: const Key('session-detail-parsed-checkpoint-count'),
              ),
              _row('Header session status',
                  header?.sessionStatus.toString() ?? 'n/a',
                  key: const Key('session-detail-parsed-header-status')),
              _row('Trailer session status',
                  trailer?.sessionStatus.toString() ?? 'n/a',
                  key: const Key('session-detail-parsed-trailer-status')),
              _row(
                'Header CRC placeholder valid',
                yn(header?.crc16PlaceholderValid),
                key: const Key('session-detail-parsed-header-crc-valid'),
              ),
              _row(
                'Trailer CRC placeholder valid',
                yn(trailer?.crc16PlaceholderValid),
                key: const Key('session-detail-parsed-trailer-crc-valid'),
              ),
              _row(
                'Frame payload CRC placeholder flags',
                frameFlagsText,
                key: const Key('session-detail-parsed-frame-payload-crc-flags'),
              ),
              _row(
                'All frame payload CRCs valid',
                yn(allFramePayloadCrcValid),
                key: const Key(
                  'session-detail-parsed-all-frame-payload-crc-valid',
                ),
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

String _formatDraftSessionUuid(List<int> bytes) {
  final hex = bytes.map((b) => b.toRadixString(16).padLeft(2, '0')).join();
  return '${hex.substring(0, 8)}-${hex.substring(8, 12)}-'
      '${hex.substring(12, 16)}-${hex.substring(16, 20)}-'
      '${hex.substring(20, 32)}';
}
