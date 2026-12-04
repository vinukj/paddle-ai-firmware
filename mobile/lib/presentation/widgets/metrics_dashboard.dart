import 'dart:math' as math;

import 'package:flutter/material.dart';

import '../../analysis/deterministic_metrics.dart';

class MetricsDashboard extends StatelessWidget {
  const MetricsDashboard({super.key, required this.metrics, this.title = 'Session dashboard'});

  final DeterministicMetrics metrics;
  final String title;

  @override
  Widget build(BuildContext context) {
    final m = metrics;
    return Card(
      child: Padding(
        padding: const EdgeInsets.all(16),
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            Text(title, style: Theme.of(context).textTheme.titleMedium),
            const SizedBox(height: 4),
            Text(
              'Deterministic/proxy only (DRAFT). No ML stroke labels, no ball-speed/placement claims.',
              style: Theme.of(context).textTheme.bodySmall,
            ),
            const SizedBox(height: 12),
            Wrap(
              spacing: 12,
              runSpacing: 12,
              children: [
                _CounterTile(label: 'Ball-hit candidates', value: '${m.candidateCount}', icon: Icons.sports_tennis, color: Colors.teal),
                _CounterTile(label: 'Events/min', value: m.eventsPerMinute.isFinite ? m.eventsPerMinute.toStringAsFixed(1) : '0', icon: Icons.speed, color: Colors.orange),
                _CounterTile(label: 'Avg peak accel', value: '${m.avgPeakAccelMg.toStringAsFixed(0)} mg', icon: Icons.bolt, color: Colors.deepPurple),
                _CounterTile(label: 'Avg intensity', value: m.avgIntensityProxy.toStringAsFixed(2), icon: Icons.local_fire_department, color: Colors.redAccent),
              ],
            ),
            const SizedBox(height: 16),
            _BarRow(label: 'Peak accel (avg)', value: m.avgPeakAccelMg, max: math.max(4000, m.maxPeakAccelMg), unit: 'mg', color: Colors.teal),
            _BarRow(label: 'Peak gyro (avg)', value: m.avgPeakGyroMdps, max: math.max(500000, m.maxPeakGyroMdps), unit: 'mdps', color: Colors.indigo),
            _BarRow(label: 'RMS accel (avg)', value: m.avgRmsAccelMg, max: math.max(3000, m.avgPeakAccelMg), unit: 'mg', color: Colors.blue),
            _BarRow(label: 'Jerk proxy (avg)', value: m.avgJerkMgPerS, max: math.max(5000, m.avgJerkMgPerS * 1.2), unit: 'mg/s', color: Colors.purple),
            _BarRow(label: 'Intensity proxy (avg)', value: m.avgIntensityProxy, max: math.max(5, m.maxIntensityProxy), unit: 'score', color: Colors.deepOrange),
            const SizedBox(height: 12),
            Text('Timing (ms)', style: Theme.of(context).textTheme.labelLarge),
            const SizedBox(height: 8),
            _PhaseBars(prep: m.avgPrepMs, forward: m.avgForwardMs, follow: m.avgFollowMs, duration: m.avgDurationMs),
            const SizedBox(height: 8),
            Text('Avg duration ${m.avgDurationMs.toStringAsFixed(0)} ms • Avg interval ${m.avgInterEventMs.toStringAsFixed(0)} ms',
                style: Theme.of(context).textTheme.bodySmall),
          ],
        ),
      ),
    );
  }
}

class _CounterTile extends StatelessWidget {
  const _CounterTile({required this.label, required this.value, required this.icon, required this.color});
  final String label;
  final String value;
  final IconData icon;
  final Color color;

  @override
  Widget build(BuildContext context) {
    return SizedBox(
      width: 150,
      child: TweenAnimationBuilder<double>(
        tween: Tween(begin: 0.95, end: 1.0),
        duration: const Duration(milliseconds: 350),
        curve: Curves.easeOutBack,
        builder: (context, scale, child) => Transform.scale(scale: scale, child: child),
        child: Container(
          padding: const EdgeInsets.all(12),
          decoration: BoxDecoration(
            color: color.withValues(alpha: 0.08),
            borderRadius: BorderRadius.circular(12),
            border: Border.all(color: color.withValues(alpha: 0.25)),
          ),
          child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
            Icon(icon, color: color, size: 20),
            const SizedBox(height: 6),
            Text(value, style: Theme.of(context).textTheme.titleLarge?.copyWith(fontWeight: FontWeight.bold)),
            Text(label, style: Theme.of(context).textTheme.bodySmall),
          ]),
        ),
      ),
    );
  }
}

class _BarRow extends StatelessWidget {
  const _BarRow({required this.label, required this.value, required this.max, required this.unit, required this.color});
  final String label;
  final double value;
  final double max;
  final String unit;
  final Color color;

  @override
  Widget build(BuildContext context) {
    final frac = max <= 0 ? 0.0 : (value / max).clamp(0.0, 1.0);
    return Padding(
      padding: const EdgeInsets.symmetric(vertical: 4),
      child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
        Row(children: [
          Expanded(child: Text(label, style: Theme.of(context).textTheme.bodySmall)),
          Text('${value.toStringAsFixed(0)} $unit', style: Theme.of(context).textTheme.bodySmall),
        ]),
        const SizedBox(height: 4),
        TweenAnimationBuilder<double>(
          tween: Tween(begin: 0, end: frac),
          duration: const Duration(milliseconds: 500),
          curve: Curves.easeOutCubic,
          builder: (context, v, _) => ClipRRect(
            borderRadius: BorderRadius.circular(6),
            child: LinearProgressIndicator(value: v, minHeight: 10, backgroundColor: color.withValues(alpha: 0.12), color: color),
          ),
        ),
      ]),
    );
  }
}

class _PhaseBars extends StatelessWidget {
  const _PhaseBars({required this.prep, required this.forward, required this.follow, required this.duration});
  final double prep;
  final double forward;
  final double follow;
  final double duration;

  @override
  Widget build(BuildContext context) {
    final total = math.max(duration, prep + forward + follow);
    Widget seg(String name, double v, Color c) {
      final frac = total <= 0 ? 0.0 : (v / total).clamp(0.0, 1.0);
      return Expanded(
        flex: math.max(1, (frac * 1000).round()),
        child: Container(
          height: 18,
          color: c,
          alignment: Alignment.center,
          child: Text(frac > 0.15 ? name : '', style: const TextStyle(fontSize: 10, color: Colors.white)),
        ),
      );
    }
    return Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
      ClipRRect(
        borderRadius: BorderRadius.circular(8),
        child: Row(children: [
          seg('Prep', prep, Colors.blueGrey),
          seg('Fwd', forward, Colors.teal),
          seg('Follow', follow, Colors.orange),
        ]),
      ),
      const SizedBox(height: 4),
      Text('Prep ${prep.toStringAsFixed(0)} / Forward ${forward.toStringAsFixed(0)} / Follow ${follow.toStringAsFixed(0)} ms (algorithmic, DRAFT)',
          style: Theme.of(context).textTheme.bodySmall),
    ]);
  }
}
