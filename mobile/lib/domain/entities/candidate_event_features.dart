import 'candidate_event.dart';

/// Typed view over real decoded candidate-event features.
/// Missing values remain null (unknown) - never fabricated.
class CandidateEventFeatures {
  const CandidateEventFeatures({
    this.peakAccelXMg,
    this.peakAccelYMg,
    this.peakAccelZMg,
    this.peakGyroXMdps,
    this.peakGyroYMdps,
    this.peakGyroZMdps,
    this.rmsAccelMg,
    this.rmsGyroMdps,
    this.jerkProxyMgPerS,
    this.prepMs,
    this.fwdMs,
    this.followMs,
    this.intensityProxy,
    this.attitudeDeltaXDeg,
    this.attitudeDeltaYDeg,
    this.attitudeDeltaZDeg,
  });

  final int? peakAccelXMg;
  final int? peakAccelYMg;
  final int? peakAccelZMg;
  final int? peakGyroXMdps;
  final int? peakGyroYMdps;
  final int? peakGyroZMdps;
  final double? rmsAccelMg;
  final double? rmsGyroMdps;
  final double? jerkProxyMgPerS;
  final double? prepMs;
  final double? fwdMs;
  final double? followMs;
  final double? intensityProxy;
  final double? attitudeDeltaXDeg;
  final double? attitudeDeltaYDeg;
  final double? attitudeDeltaZDeg;

  static int? _int(Map<String, Object?> f, String k) {
    final v = f[k];
    if (v is int) return v;
    if (v is num) return v.toInt();
    return null;
  }

  static double? _dbl(Map<String, Object?> f, String k) {
    final v = f[k];
    if (v is num) return v.toDouble();
    return null;
  }

  factory CandidateEventFeatures.fromDecodedFeatures(Map<String, Object?> f) {
    return CandidateEventFeatures(
      peakAccelXMg: _int(f, 'peak_accel_x_mg'),
      peakAccelYMg: _int(f, 'peak_accel_y_mg'),
      peakAccelZMg: _int(f, 'peak_accel_z_mg'),
      peakGyroXMdps: _int(f, 'peak_gyro_x_mdps'),
      peakGyroYMdps: _int(f, 'peak_gyro_y_mdps'),
      peakGyroZMdps: _int(f, 'peak_gyro_z_mdps'),
      rmsAccelMg: _dbl(f, 'rms_accel_mg'),
      rmsGyroMdps: _dbl(f, 'rms_gyro_mdps'),
      jerkProxyMgPerS: _dbl(f, 'jerk_proxy'),
      prepMs: _dbl(f, 'prep_ms'),
      fwdMs: _dbl(f, 'fwd_ms'),
      followMs: _dbl(f, 'follow_ms'),
      intensityProxy: _dbl(f, 'intensity_proxy'),
      attitudeDeltaXDeg: _dbl(f, 'attitude_delta_x_deg'),
      attitudeDeltaYDeg: _dbl(f, 'attitude_delta_y_deg'),
      attitudeDeltaZDeg: _dbl(f, 'attitude_delta_z_deg'),
    );
  }

  factory CandidateEventFeatures.fromEvent(CandidateEvent event) {
    return CandidateEventFeatures.fromDecodedFeatures(event.decodedFeatures);
  }

  /// Max absolute peak accel across axes (mg). Null if no axes present.
  double? get peakAccelMagnitudeMg {
    final vals = <int?>[peakAccelXMg, peakAccelYMg, peakAccelZMg]
        .whereType<int>()
        .toList();
    if (vals.isEmpty) return null;
    return vals.map((e) => e.abs()).reduce((a, b) => a > b ? a : b).toDouble();
  }

  /// Max absolute peak gyro across axes (mdps). Null if no axes present.
  double? get peakGyroMagnitudeMdps {
    final vals = <int?>[peakGyroXMdps, peakGyroYMdps, peakGyroZMdps]
        .whereType<int>()
        .toList();
    if (vals.isEmpty) return null;
    return vals.map((e) => e.abs()).reduce((a, b) => a > b ? a : b).toDouble();
  }

  bool get hasAnyRealFeature =>
      peakAccelMagnitudeMg != null || peakGyroMagnitudeMdps != null || intensityProxy != null;
}
