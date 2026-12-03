import 'package:flutter/material.dart';

import '../../data/repositories/in_memory_session_repository.dart';
import '../../domain/entities/session.dart';
import '../../domain/repositories/session_repository.dart';

/// Sync Center skeleton (§7, §6).
///
/// Lists device sessions and sync/commit states. Backed by a repository
/// boundary (in-memory for local scaffolding/tests; local DB later).
/// UI observes state; it does not drive raw GATT operations.
class SyncCenterScreen extends StatefulWidget {
  const SyncCenterScreen({
    super.key,
    this.sessionRepository,
    this.title = 'Sync Center',
  });

  /// Persistence boundary used by this screen. Defaults to an in-memory
  /// repository seeded with sample sessions for skeleton/demo use.
  final SessionRepository? sessionRepository;
  final String title;

  @override
  State<SyncCenterScreen> createState() => _SyncCenterScreenState();
}

class _SyncCenterScreenState extends State<SyncCenterScreen> {
  late final SessionRepository _repository;
  late Future<List<Session>> _sessionsFuture;

  @override
  void initState() {
    super.initState();
    _repository = widget.sessionRepository ?? InMemorySessionRepository();
    _sessionsFuture = _loadSessions();
  }

  Future<List<Session>> _loadSessions() async {
    if (widget.sessionRepository == null) {
      await _seedDemoSessions(_repository);
    }
    return _repository.listSessions();
  }

  Future<void> _refresh() async {
    setState(() {
      _sessionsFuture = _repository.listSessions();
    });
    await _sessionsFuture;
  }

  @override
  Widget build(BuildContext context) {
    return Scaffold(
      appBar: AppBar(
        title: Text(widget.title),
        actions: [
          IconButton(
            onPressed: _refresh,
            icon: const Icon(Icons.refresh),
            tooltip: 'Refresh sessions',
          ),
        ],
      ),
      body: FutureBuilder<List<Session>>(
        future: _sessionsFuture,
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
          final sessions = snapshot.data ?? const <Session>[];
          if (sessions.isEmpty) {
            return const Center(
              child: Text('No sessions found. Sync from a paired device.'),
            );
          }
          return ListView.separated(
            padding: const EdgeInsets.all(16),
            itemCount: sessions.length + 1,
            separatorBuilder: (_, _) => const SizedBox(height: 12),
            itemBuilder: (context, index) {
              if (index == 0) {
                return const _SyncCenterNotice();
              }
              final session = sessions[index - 1];
              return _SessionSyncCard(session: session);
            },
          );
        },
      ),
    );
  }
}

class _SyncCenterNotice extends StatelessWidget {
  const _SyncCenterNotice();

  @override
  Widget build(BuildContext context) {
    return Card(
      child: Padding(
        padding: const EdgeInsets.all(16),
        child: Text(
          'States shown distinctly: transferred, verified, committed, deleted. '
          'Device copy can be deleted only after verified durable commit and ACK.',
          style: Theme.of(context).textTheme.bodyMedium,
        ),
      ),
    );
  }
}

class _SessionSyncCard extends StatelessWidget {
  const _SessionSyncCard({required this.session});

  final Session session;

  @override
  Widget build(BuildContext context) {
    final canDeleteDeviceCopy = session.syncState == SessionSyncState.committed ||
        session.syncState == SessionSyncState.deleted;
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
            _LabelValue(label: 'Sync state', value: _syncStateLabel(session.syncState)),
            const SizedBox(height: 12),
            Wrap(
              spacing: 8,
              runSpacing: 8,
              children: [
                OutlinedButton.icon(
                  onPressed: null,
                  icon: const Icon(Icons.sync),
                  label: const Text('Resume (stub)'),
                ),
                OutlinedButton.icon(
                  onPressed: canDeleteDeviceCopy ? null : null,
                  icon: const Icon(Icons.delete_outline),
                  label: Text(
                    session.syncState == SessionSyncState.deleted
                        ? 'Device copy deleted'
                        : 'Delete device copy after ACK',
                  ),
                ),
              ],
            ),
            if (session.syncState != SessionSyncState.committed &&
                session.syncState != SessionSyncState.deleted)
              Padding(
                padding: const EdgeInsets.only(top: 8),
                child: Text(
                  'Delete disabled until verified durable commit + ACK.',
                  style: Theme.of(context).textTheme.bodySmall,
                ),
              ),
          ],
        ),
      ),
    );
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
