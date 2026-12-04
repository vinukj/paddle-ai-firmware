import 'dart:typed_data';

import 'package:flutter/material.dart';

import '../../data/repositories/in_memory_session_repository.dart';
import '../../data/repositories/in_memory_sync_artifact_repository.dart';
import '../../domain/entities/raw_sync_artifact.dart';
import '../../domain/entities/session.dart';
import '../../domain/repositories/session_repository.dart';
import '../../domain/repositories/sync_artifact_repository.dart';
import '../../sync/session_sync_orchestrator.dart';
import '../../sync/sync_state.dart';
import '../../sync/sync_transport.dart';
import 'session_detail_screen.dart';
import 'session_report_screen.dart';

/// Sync Center skeleton (§7, §6).
///
/// Lists device sessions and sync/commit states. Backed by repository
/// boundaries. Sync actions are wired through [SessionSyncOrchestrator] and
/// [SyncTransport] dependencies for a local demo/stub flow; UI does not drive
/// raw GATT operations directly.
class SyncCenterScreen extends StatefulWidget {
  const SyncCenterScreen({
    super.key,
    this.sessionRepository,
    this.syncArtifactRepository,
    this.syncOrchestrator,
    this.syncTransport,
    this.syncDeviceId = 'paddle-dev-001',
    this.title = 'Sync Center',
  });

  /// Persistence boundary used by this screen. Defaults to an in-memory
  /// repository seeded with sample sessions for skeleton/demo use.
  final SessionRepository? sessionRepository;

  /// Raw sync artifact persistence boundary. Defaults to an in-memory fake
  /// for skeleton/demo use when the screen owns orchestration.
  final SyncArtifactRepository? syncArtifactRepository;

  /// Optional injected orchestrator. When provided, it is used for sync actions.
  final SessionSyncOrchestrator? syncOrchestrator;

  /// Optional injected transport. Used to build a demo orchestrator when
  /// [syncOrchestrator] is not provided.
  final SyncTransport? syncTransport;

  /// Device ID used for demo/injected sync orchestration.
  final String syncDeviceId;

  final String title;

  @visibleForTesting
  static Future<void> seedDemoSessions(SessionRepository repository) {
    return _seedDemoSessions(repository);
  }

  @override
  State<SyncCenterScreen> createState() => _SyncCenterScreenState();
}

typedef _SyncCenterData = ({
  List<Session> sessions,
  Map<String, RawSyncArtifact> artifactsBySession,
});

class _SyncCenterScreenState extends State<SyncCenterScreen> {
  late final SessionRepository _repository;
  late final SyncArtifactRepository _artifactRepository;
  late Future<_SyncCenterData> _dataFuture;
  SessionSyncOrchestrator? _orchestrator;
  SyncTransport? _transport;
  bool _syncInProgress = false;
  String? _syncStatus;
  String? _syncedSessionId;
  String? _failedSessionId;
  String? _failureMessage;

  @override
  void initState() {
    super.initState();
    _repository = widget.sessionRepository ?? InMemorySessionRepository();
    _artifactRepository =
        widget.syncArtifactRepository ?? InMemorySyncArtifactRepository();
    _configureSyncDependencies();
    _dataFuture = _loadData();
  }

  void _configureSyncDependencies() {
    if (widget.syncOrchestrator != null) {
      _orchestrator = widget.syncOrchestrator;
      _transport = widget.syncTransport;
      return;
    }

    // Default demo flow: wire mock transport + orchestrator behind injected
    // repository boundaries. Injected-repo tests keep stub behavior unless
    // they explicitly provide sync dependencies.
    if (widget.sessionRepository == null) {
      final transport = widget.syncTransport ??
          MockSyncTransport(deviceId: widget.syncDeviceId);
      _transport = transport;
      _orchestrator = SessionSyncOrchestrator(
        deviceId: widget.syncDeviceId,
        transport: transport,
        repository: _repository,
        artifactRepository: _artifactRepository,
      );
      return;
    }

    if (widget.syncTransport != null) {
      _transport = widget.syncTransport;
      _orchestrator = SessionSyncOrchestrator(
        deviceId: widget.syncDeviceId,
        transport: widget.syncTransport!,
        repository: _repository,
        artifactRepository: _artifactRepository,
      );
    }
  }

  Future<_SyncCenterData> _loadData() async {
    if (widget.sessionRepository == null) {
      await _seedDemoSessions(_repository);
      _seedDemoTransport();
      await _seedDemoArtifacts();
    }
    final sessions = await _repository.listSessions();
    final artifacts = await _artifactRepository.listArtifacts();
    final artifactsBySession = <String, RawSyncArtifact>{
      for (final artifact in artifacts) artifact.sessionUuid: artifact,
    };
    return (sessions: sessions, artifactsBySession: artifactsBySession);
  }

  Future<void> _seedDemoArtifacts() async {
    final existing = await _artifactRepository.getArtifact('session-001');
    if (existing != null) return;
    await _artifactRepository.saveArtifact(
      RawSyncArtifact(
        sessionUuid: 'session-001',
        pathOrBlobRef: 'demo/session-001.bin',
        byteLength: 4096,
        contentDigest: 'sha256:demo-001',
        verifiedAt: DateTime.utc(2026, 1, 1),
        committedAt: DateTime.utc(2026, 1, 1, 0, 1),
      ),
    );
  }

  void _seedDemoTransport() {
    final transport = _transport;
    if (transport is! MockSyncTransport) return;
    // Local demo: session-002 has transferable artifact chunks; session-001 is
    // already committed.
    if (transport.chunksForSession('session-002').isEmpty) {
      transport.setSessionArtifactAsChunks(
        'session-002',
        artifactBytes: Uint8List.fromList(
          List<int>.generate(192, (i) => i % 256),
        ),
        chunkSize: 64,
      );
    }
  }

  Future<void> _refresh() async {
    setState(() {
      _dataFuture = _loadData();
    });
    await _dataFuture;
  }

  Future<void> _deleteLocalArtifact(Session session) async {
    final artifact = await _artifactRepository.getArtifact(session.sessionUuid);
    if (artifact == null) {
      if (!mounted) return;
      setState(() {
        _syncStatus =
            'No local artifact to delete for ${session.sessionUuid}.';
      });
      return;
    }

    if (!canCleanupLocalSyncArtifact(session.syncState)) {
      if (!mounted) return;
      setState(() {
        _syncStatus =
            'Local artifact cleanup blocked for ${session.sessionUuid}: '
            '${localSyncArtifactCleanupBlockedReason(session.syncState)}';
      });
      return;
    }

    if (!mounted) return;
    final confirmed = await showDialog<bool>(
      context: context,
      builder: (dialogContext) {
        return AlertDialog(
          key: Key('delete-local-artifact-dialog-${session.sessionUuid}'),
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
              key: Key(
                'confirm-delete-local-artifact-${session.sessionUuid}',
              ),
              onPressed: () => Navigator.of(dialogContext).pop(true),
              child: const Text('Delete local artifact'),
            ),
          ],
        );
      },
    );

    if (confirmed != true || !mounted) return;

    // Re-check safety guard at delete time.
    if (!canCleanupLocalSyncArtifact(session.syncState)) {
      setState(() {
        _syncStatus =
            'Local artifact cleanup blocked for ${session.sessionUuid}: '
            '${localSyncArtifactCleanupBlockedReason(session.syncState)}';
      });
      return;
    }

    await _artifactRepository.deleteArtifact(session.sessionUuid);
    if (!mounted) return;
    setState(() {
      _syncStatus = 'Deleted local artifact for ${session.sessionUuid}.';
      _dataFuture = _loadData();
    });
  }

  Future<void> _runDemoSync(Session session) async {
    final orchestrator = _orchestrator;
    final transport = _transport;
    if (orchestrator == null || transport == null) return;

    setState(() {
      _syncInProgress = true;
      _failedSessionId = null;
      _failureMessage = null;
      _syncStatus = 'Syncing ${session.sessionUuid}...';
    });
    try {
      final chunks = transport is MockSyncTransport
          ? transport.chunksForSession(session.sessionUuid)
          : const <dynamic>[];
      final totalChunks = chunks.isNotEmpty ? chunks.length : 1;
      if (transport is MockSyncTransport &&
          transport.chunksForSession(session.sessionUuid).isEmpty) {
        transport.setSessionArtifactAsChunks(
          session.sessionUuid,
          artifactBytes: Uint8List.fromList(
            List<int>.generate(128, (i) => (i * 7) % 256),
          ),
          chunkSize: 64,
        );
      }
      final effectiveTotalChunks = transport is MockSyncTransport
          ? transport.chunksForSession(session.sessionUuid).length
          : totalChunks;

      // Reset orchestrator for a fresh demo run when it is already terminal.
      if (orchestrator.stateMachine.state == SyncState.deleted ||
          orchestrator.stateMachine.state == SyncState.synced ||
          orchestrator.stateMachine.state == SyncState.failedTerminal) {
        _orchestrator = SessionSyncOrchestrator(
          deviceId: widget.syncDeviceId,
          transport: transport,
          repository: _repository,
          artifactRepository: _artifactRepository,
        );
      }
      final activeOrchestrator = _orchestrator!;

      await activeOrchestrator.startOrResumeTransfer(
        sessionId: session.sessionUuid,
        totalChunks: effectiveTotalChunks,
        sessionMetadata: session,
        rawArtifactPathOrRef: 'demo/${session.sessionUuid}.bin',
      );

      if (activeOrchestrator.stateMachine.state ==
          SyncState.awaitingDeviceAck) {
        await activeOrchestrator.acknowledgeCommitted(session.sessionUuid);
      }
      _syncedSessionId = session.sessionUuid;

      // Auto-cleanup after successful sync: delete device copy, then clear local raw artifact
      // so the next session starts clean (as requested). Device delete is only after ACK.
      if (activeOrchestrator.stateMachine.state == SyncState.synced) {
        try {
          await activeOrchestrator.deleteDeviceCopyAfterSync(session.sessionUuid);
        } catch (_) {
          // best-effort in demo; state remains synced if delete not possible
        }
        try {
          await _artifactRepository.deleteArtifact(session.sessionUuid);
        } catch (_) {}
      }

      final committed = Session(
        sessionUuid: session.sessionUuid,
        deviceId: session.deviceId,
        playerId: session.playerId,
        setupId: session.setupId,
        sport: session.sport,
        startMonoMs: session.startMonoMs,
        endMonoMs: session.endMonoMs,
        wallClockAnchor: session.wallClockAnchor,
        firmwareVersion: session.firmwareVersion,
        protocolVersion: session.protocolVersion,
        schemaVersion: session.schemaVersion,
        eventCount: session.eventCount,
        expectedBytes: session.expectedBytes,
        digest: session.digest,
        integrityStatus: 'verified',
        syncState: SessionSyncState.committed,
        overflowIncompleteFlags: session.overflowIncompleteFlags,
        sensorConfig: session.sensorConfig,
        qualitySummary: session.qualitySummary,
      );
      await _repository.saveCommittedSession(committed);
      if (!mounted) return;
      setState(() {
        _syncStatus =
            'Synced ${session.sessionUuid} (${activeOrchestrator.stateMachine.state.name}).';
        _dataFuture = _loadData();
      });
    } catch (e) {
      if (!mounted) return;
      // Reset orchestrator for a clean retry after failure.
      _orchestrator = SessionSyncOrchestrator(
        deviceId: widget.syncDeviceId,
        transport: transport,
        repository: _repository,
        artifactRepository: _artifactRepository,
      );
      setState(() {
        _failedSessionId = session.sessionUuid;
        _failureMessage = '$e';
        _syncStatus = 'Sync failed for ${session.sessionUuid}.';
      });
    } finally {
      if (mounted) {
        setState(() {
          _syncInProgress = false;
        });
      }
    }
  }

  @override
  Widget build(BuildContext context) {
    return Scaffold(
      appBar: AppBar(
        title: Text(widget.title),
        actions: [
          IconButton(
            onPressed: _syncInProgress ? null : _refresh,
            icon: const Icon(Icons.refresh),
            tooltip: 'Refresh sessions',
          ),
        ],
      ),
      body: FutureBuilder<_SyncCenterData>(
        future: _dataFuture,
        builder: (context, snapshot) {
          if (snapshot.connectionState != ConnectionState.done) {
            return const Center(child: CircularProgressIndicator());
          }
          if (snapshot.hasError) {
            return Center(
              child: Padding(
                padding: const EdgeInsets.all(16),
                child: Text('Failed to load sessions: ${snapshot.error}'),
              ),
            );
          }
          final data = snapshot.data;
          final sessions = data?.sessions ?? const <Session>[];
          final artifactsBySession =
              data?.artifactsBySession ?? const <String, RawSyncArtifact>{};
          if (sessions.isEmpty) {
            return const Center(
              child: Text('No sessions found. Sync from a paired device.'),
            );
          }
          return ListView.separated(
            padding: const EdgeInsets.all(16),
            itemCount: sessions.length + 1 + (_syncStatus == null ? 0 : 1),
            separatorBuilder: (_, _) => const SizedBox(height: 12),
            itemBuilder: (context, index) {
              var cursor = 0;
              if (index == cursor) {
                return _SyncCenterNotice(syncStatus: _syncStatus);
              }
              cursor++;
              if (_syncStatus != null) {
                if (index == cursor) {
                  final failedId = _failedSessionId;
                  final failedSession = failedId == null
                      ? null
                      : sessions
                          .cast<Session?>()
                          .firstWhere((s) => s!.sessionUuid == failedId, orElse: () => null);
                  return _SyncStatusCard(
                    status: _syncStatus!,
                    isFailure: failedId != null,
                    failureMessage: _failureMessage,
                    onRetry: failedSession == null || _syncInProgress
                        ? null
                        : () => _runDemoSync(failedSession),
                  );
                }
                cursor++;
              }
              final session = sessions[index - cursor];
              final artifact = artifactsBySession[session.sessionUuid];
              final isFailed = _failedSessionId == session.sessionUuid;
              return _SessionSyncCard(
                session: session,
                artifact: artifact,
                isFailed: isFailed,
                failureMessage: isFailed ? _failureMessage : null,
                canSync: !_syncInProgress &&
                    _orchestrator != null &&
                    session.syncState != SessionSyncState.committed &&
                    session.syncState != SessionSyncState.deleted,
                canDeleteDeviceCopy: !_syncInProgress &&
                    _orchestrator != null &&
                    session.syncState == SessionSyncState.committed &&
                    _syncedSessionId == session.sessionUuid &&
                    _orchestrator!.stateMachine.state == SyncState.synced,
                canDeleteLocalArtifact: !_syncInProgress &&
                    artifact != null &&
                    canCleanupLocalSyncArtifact(session.syncState),
                onSync: () => _runDemoSync(session),
                onViewDetails: () {
                  Navigator.of(context).push(
                    MaterialPageRoute<void>(
                      builder: (_) => SessionDetailScreen(
                        sessionUuid: session.sessionUuid,
                        sessionRepository: _repository,
                        syncArtifactRepository: _artifactRepository,
                      ),
                    ),
                  );
                },
                onViewReport: () {
                  Navigator.of(context).push(
                    MaterialPageRoute<void>(
                      builder: (_) => SessionReportScreen(
                        sessionUuid: session.sessionUuid,
                        sessionRepository: _repository,
                        syncArtifactRepository: _artifactRepository,
                      ),
                    ),
                  );
                },
                onDeleteDeviceCopy: () async {
                  final orchestrator = _orchestrator;
                  if (orchestrator == null ||
                      orchestrator.stateMachine.state != SyncState.synced ||
                      _syncedSessionId != session.sessionUuid) {
                    return;
                  }
                  setState(() {
                    _syncInProgress = true;
                    _syncStatus =
                        'Deleting device copy for ${session.sessionUuid}...';
                  });
                  try {
                    await orchestrator
                        .deleteDeviceCopyAfterSync(session.sessionUuid);
                    final deleted = Session(
                      sessionUuid: session.sessionUuid,
                      deviceId: session.deviceId,
                      playerId: session.playerId,
                      setupId: session.setupId,
                      sport: session.sport,
                      startMonoMs: session.startMonoMs,
                      endMonoMs: session.endMonoMs,
                      wallClockAnchor: session.wallClockAnchor,
                      firmwareVersion: session.firmwareVersion,
                      protocolVersion: session.protocolVersion,
                      schemaVersion: session.schemaVersion,
                      eventCount: session.eventCount,
                      expectedBytes: session.expectedBytes,
                      digest: session.digest,
                      integrityStatus: session.integrityStatus,
                      syncState: SessionSyncState.deleted,
                      overflowIncompleteFlags: session.overflowIncompleteFlags,
                      sensorConfig: session.sensorConfig,
                      qualitySummary: session.qualitySummary,
                    );
                    await _repository.saveCommittedSession(deleted);
                    if (!mounted) return;
                    setState(() {
                      _syncStatus =
                          'Device copy deleted for ${session.sessionUuid}.';
                      _dataFuture = _loadData();
                    });
                  } catch (e) {
                    if (!mounted) return;
                    setState(() {
                      _syncStatus =
                          'Delete failed for ${session.sessionUuid}: $e';
                    });
                  } finally {
                    if (mounted) {
                      setState(() {
                        _syncInProgress = false;
                      });
                    }
                  }
                },
                onDeleteLocalArtifact: () => _deleteLocalArtifact(session),
              );
            },
          );
        },
      ),
    );
  }
}

class _SyncCenterNotice extends StatelessWidget {
  const _SyncCenterNotice({this.syncStatus});

  final String? syncStatus;

  @override
  Widget build(BuildContext context) {
    return Card(
      child: Padding(
        padding: const EdgeInsets.all(16),
        child: Text(
          'States shown distinctly: transferred, verified, committed, deleted. '
          'Device copy can be deleted only after verified durable commit and ACK.'
          '${syncStatus == null ? '' : ' Demo sync is wired through injected dependencies.'}',
          style: Theme.of(context).textTheme.bodyMedium,
        ),
      ),
    );
  }
}

class _SyncStatusCard extends StatelessWidget {
  const _SyncStatusCard({
    required this.status,
    this.isFailure = false,
    this.failureMessage,
    this.onRetry,
  });

  final String status;
  final bool isFailure;
  final String? failureMessage;
  final VoidCallback? onRetry;

  @override
  Widget build(BuildContext context) {
    final theme = Theme.of(context);
    return Card(
      key: const Key('sync-status-card'),
      color: isFailure ? theme.colorScheme.errorContainer : null,
      child: Padding(
        padding: const EdgeInsets.all(16),
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            Text(
              status,
              style: isFailure
                  ? TextStyle(color: theme.colorScheme.onErrorContainer)
                  : null,
            ),
            if (isFailure && failureMessage != null) ...[
              const SizedBox(height: 8),
              Text(
                failureMessage!,
                key: const Key('sync-failure-message'),
                style: theme.textTheme.bodySmall?.copyWith(
                  color: theme.colorScheme.onErrorContainer,
                ),
              ),
            ],
            if (isFailure && onRetry != null) ...[
              const SizedBox(height: 12),
              OutlinedButton.icon(
                key: const Key('sync-retry-button'),
                onPressed: onRetry,
                icon: const Icon(Icons.refresh),
                label: const Text('Retry sync'),
              ),
            ],
          ],
        ),
      ),
    );
  }
}

class _SessionSyncCard extends StatelessWidget {
  const _SessionSyncCard({
    required this.session,
    required this.artifact,
    required this.canSync,
    required this.canDeleteDeviceCopy,
    required this.canDeleteLocalArtifact,
    required this.onSync,
    required this.onViewDetails,
    required this.onViewReport,
    required this.onDeleteDeviceCopy,
    required this.onDeleteLocalArtifact,
    this.isFailed = false,
    this.failureMessage,
  });

  final Session session;
  final RawSyncArtifact? artifact;
  final bool canSync;
  final bool canDeleteDeviceCopy;
  final bool canDeleteLocalArtifact;
  final VoidCallback onSync;
  final VoidCallback onViewDetails;
  final VoidCallback onViewReport;
  final VoidCallback onDeleteDeviceCopy;
  final VoidCallback onDeleteLocalArtifact;
  final bool isFailed;
  final String? failureMessage;

  @override
  Widget build(BuildContext context) {
    final artifact = this.artifact;
    final artifactStatus = _artifactStatusLabel(session, artifact);
    final commitStatus = _commitStatusLabel(session, artifact);
    return Card(
      key: ValueKey<String>('session-${session.sessionUuid}'),
      child: Padding(
        padding: const EdgeInsets.all(16),
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            Text(
              'Session ${session.sessionUuid}',
              style: Theme.of(context).textTheme.titleMedium,
            ),
            const SizedBox(height: 8),
            _LabelValue(label: 'Device', value: session.deviceId),
            _LabelValue(label: 'Sport', value: session.sport),
            _LabelValue(label: 'Events', value: '${session.eventCount}'),
            _LabelValue(label: 'Integrity', value: session.integrityStatus),
            _LabelValue(
              label: 'Sync state',
              value: isFailed
                  ? 'Failed (retry available)'
                  : _syncStateLabel(session.syncState),
            ),
            if (isFailed && failureMessage != null)
              Padding(
                padding: const EdgeInsets.only(bottom: 4),
                child: Text(
                  'Last error: $failureMessage',
                  key: Key('sync-error-${session.sessionUuid}'),
                  style: TextStyle(
                    color: Theme.of(context).colorScheme.error,
                  ),
                ),
              ),
            _LabelValue(
              label: 'Artifact status',
              value: artifactStatus,
            ),
            _LabelValue(
              label: 'Commit status',
              value: commitStatus,
            ),
            if (artifact != null) ...[
              _LabelValue(
                label: 'Artifact bytes',
                value: '${artifact.byteLength}',
              ),
              _LabelValue(
                label: 'Artifact digest',
                value: artifact.contentDigest,
              ),
              _LabelValue(
                label: 'Artifact verified at',
                value: artifact.verifiedAt?.toIso8601String() ?? 'not recorded',
              ),
              _LabelValue(
                label: 'Artifact committed at',
                value: artifact.committedAt?.toIso8601String() ?? 'not recorded',
              ),
            ],
            const SizedBox(height: 12),
            Wrap(
              spacing: 8,
              runSpacing: 8,
              children: [
                OutlinedButton.icon(
                  onPressed: canSync ? onSync : null,
                  icon: Icon(isFailed ? Icons.refresh : Icons.sync),
                  label: Text(isFailed ? 'Retry sync' : 'Sync session'),
                ),
                OutlinedButton.icon(
                  onPressed: onViewDetails,
                  icon: const Icon(Icons.info_outline),
                  label: const Text('View details'),
                ),
                OutlinedButton.icon(
                  onPressed: onViewReport,
                  icon: const Icon(Icons.assessment_outlined),
                  label: const Text('View report'),
                ),
                OutlinedButton.icon(
                  onPressed: canDeleteDeviceCopy ? onDeleteDeviceCopy : null,
                  icon: const Icon(Icons.delete_outline),
                  label: Text(
                    session.syncState == SessionSyncState.deleted
                        ? 'Device copy deleted'
                        : 'Delete device copy after ACK',
                  ),
                ),
                if (artifact != null)
                  OutlinedButton.icon(
                    key: Key('delete-local-artifact-${session.sessionUuid}'),
                    onPressed:
                        canDeleteLocalArtifact ? onDeleteLocalArtifact : null,
                    icon: const Icon(Icons.cleaning_services_outlined),
                    label: const Text('Delete local artifact'),
                  ),
              ],
            ),
            if (session.syncState != SessionSyncState.committed &&
                session.syncState != SessionSyncState.deleted)
              Padding(
                padding: const EdgeInsets.only(top: 8),
                child: Text(
                  'Device copy delete disabled until verified durable commit + ACK.',
                  style: Theme.of(context).textTheme.bodySmall,
                ),
              ),
            if (artifact != null && !canCleanupLocalSyncArtifact(session.syncState))
              Padding(
                padding: const EdgeInsets.only(top: 4),
                child: Text(
                  localSyncArtifactCleanupBlockedReason(session.syncState),
                  key: Key('local-artifact-cleanup-blocked-${session.sessionUuid}'),
                  style: Theme.of(context).textTheme.bodySmall,
                ),
              ),
            if (artifact != null && canCleanupLocalSyncArtifact(session.syncState))
              Padding(
                padding: const EdgeInsets.only(top: 4),
                child: Text(
                  'Local artifact cleanup removes raw bytes used for reprocessing; session records remain.',
                  key: Key('local-artifact-cleanup-hint-${session.sessionUuid}'),
                  style: Theme.of(context).textTheme.bodySmall,
                ),
              ),
          ],
        ),
      ),
    );
  }

  static String _artifactStatusLabel(
    Session session,
    RawSyncArtifact? artifact,
  ) {
    if (artifact == null) {
      return session.syncState == SessionSyncState.committed
          ? 'Missing artifact ref (committed session)'
          : 'No artifact';
    }
    if (artifact.committedAt != null) return 'Committed artifact present';
    if (artifact.verifiedAt != null) return 'Verified artifact (commit pending)';
    return 'Artifact ref present';
  }

  static String _commitStatusLabel(Session session, RawSyncArtifact? artifact) {
    if (session.syncState == SessionSyncState.deleted) {
      return 'Device copy deleted; local commit record retained';
    }
    if (session.syncState == SessionSyncState.committed) {
      if (artifact?.committedAt != null) {
        return 'Durably committed (artifact+session)';
      }
      return 'Session committed (artifact metadata missing)';
    }
    if (artifact?.committedAt != null) {
      return 'Artifact committed, session state ${session.syncState.name}';
    }
    return 'Not committed';
  }

  static String _syncStateLabel(SessionSyncState state) {
    return switch (state) {
      SessionSyncState.discovered => 'Discovered',
      SessionSyncState.transferring => 'Transferring',
      SessionSyncState.transferred => 'Transferred',
      SessionSyncState.verified => 'Verified',
      SessionSyncState.committed => 'Committed',
      SessionSyncState.deleted => 'Deleted',
      SessionSyncState.failed => 'Failed',
    };
  }
}

class _LabelValue extends StatelessWidget {
  const _LabelValue({required this.label, required this.value});

  final String label;
  final String value;

  @override
  Widget build(BuildContext context) {
    return Padding(
      padding: const EdgeInsets.only(bottom: 4),
      child: Text('$label: $value'),
    );
  }
}

Future<void> _seedDemoSessions(SessionRepository repository) async {
  final existing = await repository.listSessions();
  if (existing.isNotEmpty) return;

  const sessions = <Session>[
    Session(
      sessionUuid: 'session-001',
      deviceId: 'paddle-dev-001',
      playerId: 'player-local',
      setupId: 'setup-default',
      sport: 'padel',
      startMonoMs: 10000,
      endMonoMs: 70000,
      firmwareVersion: '0.1.0',
      protocolVersion: 'v0-draft',
      schemaVersion: 0,
      eventCount: 24,
      expectedBytes: 4096,
      digest: 'sha256:demo-001',
      integrityStatus: 'verified',
      syncState: SessionSyncState.committed,
    ),
    Session(
      sessionUuid: 'session-002',
      deviceId: 'paddle-dev-001',
      playerId: 'player-local',
      setupId: 'setup-default',
      sport: 'padel',
      startMonoMs: 80000,
      endMonoMs: 120000,
      firmwareVersion: '0.1.0',
      protocolVersion: 'v0-draft',
      schemaVersion: 0,
      eventCount: 18,
      expectedBytes: 3072,
      digest: 'sha256:demo-002',
      integrityStatus: 'transferred',
      syncState: SessionSyncState.transferred,
    ),
  ];

  for (final session in sessions) {
    await repository.saveCommittedSession(session);
  }
}
