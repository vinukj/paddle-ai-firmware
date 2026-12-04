import 'dart:math' as math;

import 'package:flutter/material.dart';
import 'package:google_fonts/google_fonts.dart';

import '../../analysis/deterministic_metrics.dart';
import '../theme/apex_theme.dart';

class MetricsDashboard extends StatelessWidget {
  const MetricsDashboard({super.key, required this.metrics, this.title = 'Session dashboard'});

  final DeterministicMetrics metrics;
  final String title;

  @override
  Widget build(BuildContext context) {
    final m = metrics;
    return ApexCard(
      child: Column(
        crossAxisAlignment: CrossAxisAlignment.start,
        children: [
          const ApexSectionLabel('Coach dashboard // deterministic'),
          const SizedBox(height: 8),
          Text(title, style: GoogleFonts.spaceGrotesk(color: ApexTheme.textHeader, fontSize: 20, fontWeight: FontWeight.w700)),
          const SizedBox(height: 4),
          Text(
            'Real sensor metrics. Proxy labels shown where estimated. No ML stroke claims.',
            style: GoogleFonts.plusJakartaSans(color: ApexTheme.textBody, fontSize: 12),
          ),
          const SizedBox(height: 16),
          LayoutBuilder(builder: (context, c) {
            final w = (c.maxWidth - 12) / 2;
            return Wrap(spacing: 12, runSpacing: 12, children: [
              _ScoreCard(width: w, label: 'BALL-HIT CANDIDATES', value: '${m.candidateCount}', hint: 'impact proxy', accent: ApexTheme.accentSecondary),
              _ScoreCard(width: w, label: 'SWING RATE', value: m.eventsPerMinute.isFinite ? m.eventsPerMinute.toStringAsFixed(1) : '0.0', hint: 'events/min', accent: ApexTheme.accentPrimary),
              _ScoreCard(width: w, label: 'AVG PEAK ACCEL', value: m.avgPeakAccelMg.toStringAsFixed(0), hint: 'mg', accent: const Color(0xFF7C5CFF)),
              _ScoreCard(width: w, label: 'INTENSITY', value: m.avgIntensityProxy.toStringAsFixed(2), hint: 'workload proxy', accent: const Color(0xFFFF7A45)),
            ]);
          }),
          const SizedBox(height: 18),
          const ApexSectionLabel('Power & motion'),
          const SizedBox(height: 10),
          _BarRow(label: 'Peak accel (avg)', value: m.avgPeakAccelMg, max: math.max(4000, m.maxPeakAccelMg), unit: 'mg', color: ApexTheme.accentSecondary),
          _BarRow(label: 'Peak gyro (avg)', value: m.avgPeakGyroMdps, max: math.max(500000, m.maxPeakGyroMdps), unit: 'mdps', color: ApexTheme.accentPrimary),
          _BarRow(label: 'RMS accel (avg)', value: m.avgRmsAccelMg, max: math.max(3000, m.avgPeakAccelMg), unit: 'mg', color: const Color(0xFF7DD3FC)),
          _BarRow(label: 'RMS gyro (avg)', value: m.avgRmsGyroMdps, max: math.max(300000, m.maxPeakGyroMdps), unit: 'mdps', color: const Color(0xFFC084FC)),
          _BarRow(label: 'Jerk proxy (avg)', value: m.avgJerkMgPerS, max: math.max(5000, m.avgJerkMgPerS * 1.2 + 1), unit: 'mg/s', color: const Color(0xFFF472B6)),
          _BarRow(label: 'Intensity proxy', value: m.avgIntensityProxy, max: math.max(5, m.maxIntensityProxy), unit: 'score', color: const Color(0xFFFF7A45)),
          const SizedBox(height: 16),
          const ApexSectionLabel('Timing & consistency'),
          const SizedBox(height: 10),
          _PhaseBars(prep: m.avgPrepMs, forward: m.avgForwardMs, follow: m.avgFollowMs, duration: m.avgDurationMs),
          const SizedBox(height: 10),
          Wrap(spacing: 12, runSpacing: 8, children: [
            _MiniStat('AVG DURATION', '${m.avgDurationMs.toStringAsFixed(0)} ms'),
            _MiniStat('AVG INTERVAL', '${m.avgInterEventMs.toStringAsFixed(0)} ms'),
            _MiniStat('PEAK CONSISTENCY', '${m.peakAccelStdDevMg.toStringAsFixed(0)} mg σ'),
            _MiniStat('INTENSITY CONSISTENCY', '${m.intensityStdDev.toStringAsFixed(2)} σ'),
          ]),
          const SizedBox(height: 10),
          Text('Coach note: consistency (lower σ) means more repeatable swings. Intensity is a racket-motion proxy, not calories or ball speed.',
              style: GoogleFonts.plusJakartaSans(color: ApexTheme.textBody, fontSize: 11)),
        ],
      ),
    );
  }
}

class _ScoreCard extends StatelessWidget {
  const _ScoreCard({required this.width, required this.label, required this.value, required this.hint, required this.accent});
  final double width; final String label; final String value; final String hint; final Color accent;
  @override
  Widget build(BuildContext context) {
    return Container(
      width: width.clamp(140, 220),
      padding: const EdgeInsets.all(14),
      decoration: BoxDecoration(
        color: ApexTheme.surfaceElevated,
        borderRadius: BorderRadius.circular(14),
        border: Border.all(color: accent.withValues(alpha: 0.25)),
      ),
      child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
        Text(label, style: GoogleFonts.jetBrainsMono(color: ApexTheme.textBody, fontSize: 10, fontWeight: FontWeight.w700, letterSpacing: 0.8)),
        const SizedBox(height: 8),
        Text(value, style: GoogleFonts.jetBrainsMono(color: accent, fontSize: 28, fontWeight: FontWeight.w700)),
        const SizedBox(height: 2),
        Text(hint, style: GoogleFonts.plusJakartaSans(color: ApexTheme.textBody, fontSize: 11)),
      ]),
    );
  }
}

class _BarRow extends StatelessWidget {
  const _BarRow({required this.label, required this.value, required this.max, required this.unit, required this.color});
  final String label; final double value; final double max; final String unit; final Color color;
  @override
  Widget build(BuildContext context) {
    final frac = max <= 0 ? 0.0 : (value / max).clamp(0.0, 1.0);
    return Padding(
      padding: const EdgeInsets.symmetric(vertical: 5),
      child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
        Row(children: [
          Expanded(child: Text(label, style: GoogleFonts.plusJakartaSans(color: ApexTheme.textBody, fontSize: 12))),
          Text('${value.toStringAsFixed(0)} $unit', style: GoogleFonts.jetBrainsMono(color: ApexTheme.textHeader, fontSize: 11)),
        ]),
        const SizedBox(height: 5),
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
  final double prep; final double forward; final double follow; final double duration;
  @override
  Widget build(BuildContext context) {
    final total = math.max(duration, prep + forward + follow);
    Widget seg(String name, double v, Color c) {
      final frac = total <= 0 ? 0.0 : (v / total).clamp(0.0, 1.0);
      return Expanded(
        flex: math.max(1, (frac * 1000).round()),
        child: Container(height: 20, color: c, alignment: Alignment.center,
          child: Text(frac > 0.15 ? name : '', style: GoogleFonts.jetBrainsMono(fontSize: 9, color: ApexTheme.bgObsidian, fontWeight: FontWeight.w700))),
      );
    }
    return Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
      ClipRRect(borderRadius: BorderRadius.circular(8), child: Row(children: [
        seg('PREP', prep, const Color(0xFF7C5CFF)),
        seg('FWD', forward, ApexTheme.accentSecondary),
        seg('FOLLOW', follow, ApexTheme.accentPrimary),
      ])),
      const SizedBox(height: 6),
      Text('Prep ${prep.toStringAsFixed(0)} / Forward ${forward.toStringAsFixed(0)} / Follow ${follow.toStringAsFixed(0)} ms (algorithmic, DRAFT)',
          style: GoogleFonts.plusJakartaSans(color: ApexTheme.textBody, fontSize: 11)),
    ]);
  }
}

class _MiniStat extends StatelessWidget {
  const _MiniStat(this.label, this.value);
  final String label; final String value;
  @override
  Widget build(BuildContext context) {
    return Container(
      padding: const EdgeInsets.symmetric(horizontal: 10, vertical: 8),
      decoration: BoxDecoration(color: ApexTheme.surfaceElevated, borderRadius: BorderRadius.circular(10), border: Border.all(color: ApexTheme.border)),
      child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
        Text(label, style: GoogleFonts.jetBrainsMono(color: ApexTheme.textBody, fontSize: 9, fontWeight: FontWeight.w700)),
        const SizedBox(height: 2),
        Text(value, style: GoogleFonts.jetBrainsMono(color: ApexTheme.textHeader, fontSize: 13, fontWeight: FontWeight.w700)),
      ]),
    );
  }
}
