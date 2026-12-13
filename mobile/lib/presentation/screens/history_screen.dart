import 'package:flutter/material.dart';

import '../../analysis/session_report_builder.dart';
import '../../domain/entities/session.dart';
import '../../domain/repositories/session_repository.dart';
import '../../domain/repositories/sync_artifact_repository.dart';
import '../theme/apex_theme.dart';
import 'session_detail_screen.dart';
import 'session_report_screen.dart';

class HistoryScreen extends StatefulWidget {
  const HistoryScreen({
    super.key,
    required this.sessionRepository,
    this.syncArtifactRepository,
  });

  final SessionRepository sessionRepository;
  final SyncArtifactRepository? syncArtifactRepository;

  @override
  State<HistoryScreen> createState() => _HistoryScreenState();
}

class _HistoryRow {
  const _HistoryRow({required this.session, required this.hits, required this.speed});
  final Session session;
  final int hits;
  final double speed;
}

class _HistoryScreenState extends State<HistoryScreen> {
  late Future<List<_HistoryRow>> _future;

  @override
  void initState() {
    super.initState();
    _future = _load();
  }

  Future<List<_HistoryRow>> _load() async {
    final sessions = await widget.sessionRepository.listSessions();
    final builder = SessionReportBuilder(
      sessionRepository: widget.sessionRepository,
      syncArtifactRepository: widget.syncArtifactRepository,
    );
    final rows = <_HistoryRow>[];
    // newest first
    for (final s in sessions.reversed) {
      final report = await builder.build(s.sessionUuid);
      final m = report?.deterministicMetrics;
      rows.add(_HistoryRow(
        session: s,
        hits: m?.candidateCount ?? 0,
        speed: m?.eventsPerMinute ?? 0,
      ));
    }
    return rows;
  }

  Future<void> _refresh() async {
    setState(() => _future = _load());
    await _future;
  }

  @override
  Widget build(BuildContext context) {
    return Scaffold(
      appBar: AppBar(
        title: const Text('History'),
        actions: [
          IconButton(onPressed: _refresh, icon: const Icon(Icons.refresh), tooltip: 'Refresh'),
        ],
      ),
      body: FutureBuilder<List<_HistoryRow>>(
        future: _future,
        builder: (context, snapshot) {
          if (snapshot.connectionState != ConnectionState.done) {
            return const Center(child: CircularProgressIndicator());
          }
          if (snapshot.hasError) {
            return Center(child: Padding(padding: const EdgeInsets.all(16), child: Text('Failed to load history: ${snapshot.error}')));
          }
          final rows = snapshot.data ?? const <_HistoryRow>[];
          if (rows.isEmpty) {
            return ListView(
              padding: const EdgeInsets.all(16),
              children: [
                ApexCard(
                  child: Column(children: [
                    const SizedBox(height: 8),
                    const Icon(Icons.history, size: 42, color: ApexTheme.textBody),
                    const SizedBox(height: 12),
                    Text('No session history', style: Theme.of(context).textTheme.titleMedium),
                    const SizedBox(height: 6),
                    Text(
                      'Saved real sessions will appear here. Open a session to see details, events, and report.',
                      textAlign: TextAlign.center,
                      style: Theme.of(context).textTheme.bodySmall,
                    ),
                    const SizedBox(height: 8),
                  ]),
                ),
              ],
            );
          }
          return ListView.separated(
            padding: const EdgeInsets.all(16),
            itemCount: rows.length + 1,
            separatorBuilder: (_, _) => const SizedBox(height: 10),
            itemBuilder: (context, index) {
              if (index == 0) {
                return Padding(
                  padding: const EdgeInsets.only(bottom: 4),
                  child: Text(
                    '${rows.length} session${rows.length == 1 ? '' : 's'} (real local data)',
                    style: Theme.of(context).textTheme.bodySmall,
                  ),
                );
              }
              final row = rows[index - 1];
              return _sessionCard(context, row);
            },
          );
        },
      ),
    );
  }

  Widget _sessionCard(BuildContext context, _HistoryRow row) {
    final s = row.session;
    final when = s.wallClockAnchor?.toLocal();
    final whenText = when == null
        ? 'No wall-clock anchor'
        : '${when.year}-${when.month.toString().padLeft(2, '0')}-${when.day.toString().padLeft(2, '0')} ${when.hour.toString().padLeft(2, '0')}:${when.minute.toString().padLeft(2, '0')}';
    final durationMs = (s.endMonoMs != null && s.endMonoMs! >= s.startMonoMs) ? (s.endMonoMs! - s.startMonoMs) : null;
    final durationText = durationMs == null ? 'n/a' : '${(durationMs / 1000).toStringAsFixed(1)} s';

    return ApexCard(
      padding: const EdgeInsets.all(14),
      child: Column(
        crossAxisAlignment: CrossAxisAlignment.start,
        children: [
          Row(
            children: [
              Expanded(
                child: Text(
                  _shortId(s.sessionUuid),
                  style: Theme.of(context).textTheme.titleMedium,
                ),
              ),
              _statusPill(s.syncState.name),
            ],
          ),
          const SizedBox(height: 4),
          Text(whenText, style: Theme.of(context).textTheme.bodySmall),
          const SizedBox(height: 8),
          Wrap(
            spacing: 8,
            runSpacing: 8,
            children: [
              _chip('Hits ${row.hits}'),
              _chip('Speed ${row.speed.toStringAsFixed(1)}/min'),
              _chip('Duration $durationText'),
              _chip('Integrity ${s.integrityStatus}'),
            ],
          ),
          const SizedBox(height: 10),
          Row(
            children: [
              OutlinedButton.icon(
                onPressed: () {
                  Navigator.of(context).push(MaterialPageRoute<void>(
                    builder: (_) => SessionDetailScreen(
                      sessionUuid: s.sessionUuid,
                      sessionRepository: widget.sessionRepository,
                      syncArtifactRepository: widget.syncArtifactRepository,
                    ),
                  ));
                },
                icon: const Icon(Icons.info_outline, size: 18),
                label: const Text('Details'),
              ),
              const SizedBox(width: 8),
              FilledButton.icon(
                onPressed: () {
                  Navigator.of(context).push(MaterialPageRoute<void>(
                    builder: (_) => SessionReportScreen(
                      sessionUuid: s.sessionUuid,
                      sessionRepository: widget.sessionRepository,
                      syncArtifactRepository: widget.syncArtifactRepository,
                    ),
                  ));
                },
                icon: const Icon(Icons.assessment_outlined, size: 18),
                label: const Text('Report'),
              ),
            ],
          ),
        ],
      ),
    );
  }

  Widget _statusPill(String text) {
    final color = switch (text) {
      'committed' => ApexTheme.accentSecondary,
      'failed' => Colors.redAccent,
      _ => ApexTheme.textBody,
    };
    return Container(
      padding: const EdgeInsets.symmetric(horizontal: 8, vertical: 4),
      decoration: BoxDecoration(
        color: color.withValues(alpha: 0.12),
        borderRadius: BorderRadius.circular(999),
        border: Border.all(color: color.withValues(alpha: 0.3)),
      ),
      child: Text(text.toUpperCase(), style: TextStyle(color: color, fontSize: 10, fontWeight: FontWeight.w700)),
    );
  }

  Widget _chip(String text) {
    return Container(
      padding: const EdgeInsets.symmetric(horizontal: 8, vertical: 5),
      decoration: BoxDecoration(
        color: ApexTheme.surfaceElevated,
        borderRadius: BorderRadius.circular(8),
        border: Border.all(color: ApexTheme.border),
      ),
      child: Text(text, style: Theme.of(context).textTheme.bodySmall),
    );
  }

  String _shortId(String id) {
    if (id.length <= 18) return id;
    return '${id.substring(0, 8)}…${id.substring(id.length - 4)}';
  }
}
