import 'dart:math' as math;

import 'package:flutter/material.dart';

import '../../analysis/deterministic_metrics.dart';
import '../../analysis/session_report_builder.dart';
import '../../domain/entities/session.dart';
import '../../domain/repositories/session_repository.dart';
import '../theme/apex_theme.dart';
import 'session_report_screen.dart';

class AnalyticsScreen extends StatefulWidget {
  const AnalyticsScreen({super.key, required this.sessionRepository});

  final SessionRepository sessionRepository;

  @override
  State<AnalyticsScreen> createState() => _AnalyticsScreenState();
}

class _SessionPoint {
  const _SessionPoint({required this.session, required this.metrics});
  final Session session;
  final DeterministicMetrics metrics;
}

class _AnalyticsScreenState extends State<AnalyticsScreen> {
  late Future<List<_SessionPoint>> _future;

  @override
  void initState() {
    super.initState();
    _future = _load();
  }

  Future<List<_SessionPoint>> _load() async {
    final sessions = await widget.sessionRepository.listSessions();
    final builder = SessionReportBuilder(sessionRepository: widget.sessionRepository);
    final points = <_SessionPoint>[];
    // newest last from repo; keep chronological for trend
    for (final s in sessions) {
      final report = await builder.build(s.sessionUuid);
      points.add(_SessionPoint(
        session: s,
        metrics: report?.deterministicMetrics ?? DeterministicMetrics.empty,
      ));
    }
    return points;
  }

  Future<void> _refresh() async {
    setState(() {
      _future = _load();
    });
    await _future;
  }

  @override
  Widget build(BuildContext context) {
    return Scaffold(
      appBar: AppBar(
        title: const Text('Analytics'),
        actions: [
          IconButton(onPressed: _refresh, icon: const Icon(Icons.refresh), tooltip: 'Refresh'),
        ],
      ),
      body: FutureBuilder<List<_SessionPoint>>(
        future: _future,
        builder: (context, snapshot) {
          if (snapshot.connectionState != ConnectionState.done) {
            return const Center(child: CircularProgressIndicator());
          }
          if (snapshot.hasError) {
            return Center(child: Padding(padding: const EdgeInsets.all(16), child: Text('Failed to load analytics: ${snapshot.error}')));
          }
          final points = snapshot.data ?? const <_SessionPoint>[];
          if (points.isEmpty) {
            return _empty(context);
          }
          return _body(context, points);
        },
      ),
    );
  }

  Widget _empty(BuildContext context) {
    return ListView(
      padding: const EdgeInsets.all(16),
      children: [
        ApexCard(
          child: Column(children: [
            const SizedBox(height: 8),
            const Icon(Icons.insights_outlined, size: 42, color: ApexTheme.textBody),
            const SizedBox(height: 12),
            Text('No analytics yet', style: Theme.of(context).textTheme.titleMedium),
            const SizedBox(height: 6),
            Text(
              'Record a real session from Dashboard to see performance, hits, speed, timing, and momentum trends.',
              textAlign: TextAlign.center,
              style: Theme.of(context).textTheme.bodySmall,
            ),
            const SizedBox(height: 8),
          ]),
        ),
        const SizedBox(height: 12),
        _unavailableCard(),
      ],
    );
  }

  Widget _body(BuildContext context, List<_SessionPoint> points) {
    final totals = _Totals.from(points);
    final recent = points.reversed.take(8).toList().reversed.toList();
    return ListView(
      padding: const EdgeInsets.all(16),
      children: [
        const ApexSectionLabel('Overview (real data)'),
        const SizedBox(height: 8),
        _overviewGrid(totals),
        const SizedBox(height: 16),
        const ApexSectionLabel('Trends across sessions'),
        const SizedBox(height: 8),
        _trendCard(
          title: 'Hits per session',
          subtitle: 'Ball-hit candidates (DRAFT detector).',
          points: recent,
          valueOf: (p) => p.metrics.candidateCount.toDouble(),
          unit: 'hits',
          color: ApexTheme.accentSecondary,
        ),
        const SizedBox(height: 12),
        _trendCard(
          title: 'Speed (swing rate)',
          subtitle: 'Events per minute from real event timestamps.',
          points: recent,
          valueOf: (p) => p.metrics.eventsPerMinute,
          unit: '/min',
          color: ApexTheme.accentPrimary,
        ),
        const SizedBox(height: 12),
        _trendCard(
          title: 'Momentum (intensity proxy)',
          subtitle: 'Racket-motion workload proxy (DRAFT). Not calories/ball speed.',
          points: recent,
          valueOf: (p) => p.metrics.avgIntensityProxy,
          unit: 'score',
          color: const Color(0xFFFF7A45),
        ),
        const SizedBox(height: 12),
        _trendCard(
          title: 'Performance (avg peak accel)',
          subtitle: 'Measured peak acceleration magnitude (mg).',
          points: recent,
          valueOf: (p) => p.metrics.avgPeakAccelMg,
          unit: 'mg',
          color: const Color(0xFF7DD3FC),
        ),
        const SizedBox(height: 12),
        _trendCard(
          title: 'Timing (avg event duration)',
          subtitle: 'Measured event window duration (ms).',
          points: recent,
          valueOf: (p) => p.metrics.avgDurationMs,
          unit: 'ms',
          color: const Color(0xFFC084FC),
        ),
        const SizedBox(height: 16),
        const ApexSectionLabel('Session breakdown'),
        const SizedBox(height: 8),
        ...points.reversed.map((p) => _sessionRow(context, p)),
        const SizedBox(height: 16),
        _unavailableCard(),
      ],
    );
  }

  Widget _overviewGrid(_Totals t) {
    return LayoutBuilder(builder: (context, c) {
      final w = (c.maxWidth - 12) / 2;
      Widget tile(String label, String value, String hint, Color color) => Container(
            width: w.clamp(140, 260),
            padding: const EdgeInsets.all(14),
            decoration: BoxDecoration(
              color: ApexTheme.surfaceElevated,
              borderRadius: BorderRadius.circular(14),
              border: Border.all(color: color.withValues(alpha: 0.25)),
            ),
            child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
              Text(label, style: Theme.of(context).textTheme.labelSmall?.copyWith(color: ApexTheme.textBody, letterSpacing: 0.8)),
              const SizedBox(height: 6),
              Text(value, style: Theme.of(context).textTheme.headlineSmall?.copyWith(color: color, fontWeight: FontWeight.w800)),
              const SizedBox(height: 2),
              Text(hint, style: Theme.of(context).textTheme.bodySmall),
            ]),
          );
      return Wrap(spacing: 12, runSpacing: 12, children: [
        tile('SESSIONS', '${t.sessions}', 'saved locally', ApexTheme.textHeader),
        tile('TOTAL HITS', '${t.totalHits}', 'candidates (DRAFT)', ApexTheme.accentSecondary),
        tile('AVG SPEED', t.avgSpeed.toStringAsFixed(1), 'events/min', ApexTheme.accentPrimary),
        tile('AVG MOMENTUM', t.avgIntensity.toStringAsFixed(2), 'intensity proxy', const Color(0xFFFF7A45)),
      ]);
    });
  }

  Widget _trendCard({
    required String title,
    required String subtitle,
    required List<_SessionPoint> points,
    required double Function(_SessionPoint) valueOf,
    required String unit,
    required Color color,
  }) {
    final values = points.map(valueOf).toList();
    final maxV = values.fold<double>(0, (a, b) => math.max(a, b));
    return ApexCard(
      child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
        Text(title, style: Theme.of(context).textTheme.titleMedium),
        const SizedBox(height: 2),
        Text(subtitle, style: Theme.of(context).textTheme.bodySmall),
        const SizedBox(height: 12),
        if (values.every((v) => v == 0))
          Text('No data for this metric in the selected sessions.', style: Theme.of(context).textTheme.bodySmall)
        else
          ...List.generate(points.length, (i) {
            final p = points[i];
            final v = values[i];
            final frac = maxV <= 0 ? 0.0 : (v / maxV).clamp(0.0, 1.0);
            final label = _shortId(p.session.sessionUuid);
            return Padding(
              padding: const EdgeInsets.symmetric(vertical: 4),
              child: Row(children: [
                SizedBox(width: 72, child: Text(label, style: Theme.of(context).textTheme.bodySmall, overflow: TextOverflow.ellipsis)),
                const SizedBox(width: 8),
                Expanded(
                  child: ClipRRect(
                    borderRadius: BorderRadius.circular(6),
                    child: LinearProgressIndicator(value: frac, minHeight: 10, color: color, backgroundColor: color.withValues(alpha: 0.12)),
                  ),
                ),
                const SizedBox(width: 8),
                SizedBox(width: 72, child: Text('${_fmt(v)} $unit', textAlign: TextAlign.right, style: Theme.of(context).textTheme.bodySmall)),
              ]),
            );
          }),
      ]),
    );
  }

  Widget _sessionRow(BuildContext context, _SessionPoint p) {
    final m = p.metrics;
    return Padding(
      padding: const EdgeInsets.only(bottom: 8),
      child: ApexCard(
        padding: const EdgeInsets.all(12),
        child: InkWell(
          onTap: () {
            Navigator.of(context).push(MaterialPageRoute<void>(
              builder: (_) => SessionReportScreen(
                sessionUuid: p.session.sessionUuid,
                sessionRepository: widget.sessionRepository,
                title: 'Session Report',
              ),
            ));
          },
          child: Row(
            children: [
              Expanded(
                child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
                  Text(_shortId(p.session.sessionUuid), style: Theme.of(context).textTheme.titleSmall),
                  const SizedBox(height: 2),
                  Text(
                    'Hits ${m.candidateCount} • Speed ${m.eventsPerMinute.toStringAsFixed(1)}/min • Momentum ${m.avgIntensityProxy.toStringAsFixed(2)}',
                    style: Theme.of(context).textTheme.bodySmall,
                  ),
                ]),
              ),
              const Icon(Icons.chevron_right, color: ApexTheme.textBody),
            ],
          ),
        ),
      ),
    );
  }

  Widget _unavailableCard() {
    return ApexCard(
      child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
        Text('Unavailable (no real data source)', style: Theme.of(context).textTheme.titleMedium),
        const SizedBox(height: 8),
        Text(
          '• Heart rate / HR zones: unavailable (no HR sensor data).\n'
          '• UWB / court position: unavailable (no UWB/location data).\n'
          '• Ball speed / shot outcome: unavailable (not measured; no validated model).\n'
          '• ML stroke classification: not shown (no validated model claims).',
          style: Theme.of(context).textTheme.bodySmall,
        ),
      ]),
    );
  }

  String _shortId(String id) {
    if (id.length <= 14) return id;
    return '${id.substring(0, 6)}…${id.substring(id.length - 4)}';
  }

  String _fmt(double v) {
    if (v >= 100) return v.toStringAsFixed(0);
    if (v >= 10) return v.toStringAsFixed(1);
    return v.toStringAsFixed(2);
  }
}

class _Totals {
  const _Totals({required this.sessions, required this.totalHits, required this.avgSpeed, required this.avgIntensity});
  final int sessions;
  final int totalHits;
  final double avgSpeed;
  final double avgIntensity;

  factory _Totals.from(List<_SessionPoint> points) {
    if (points.isEmpty) return const _Totals(sessions: 0, totalHits: 0, avgSpeed: 0, avgIntensity: 0);
    var hits = 0;
    var speed = 0.0;
    var intensity = 0.0;
    for (final p in points) {
      hits += p.metrics.candidateCount;
      speed += p.metrics.eventsPerMinute;
      intensity += p.metrics.avgIntensityProxy;
    }
    final n = points.length.toDouble();
    return _Totals(sessions: points.length, totalHits: hits, avgSpeed: speed / n, avgIntensity: intensity / n);
  }
}
