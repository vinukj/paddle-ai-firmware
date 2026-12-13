/// Racket calibration / mounting profile (real captured metadata only).
class RacketCalibration {
  const RacketCalibration({
    required this.calibrationId,
    required this.deviceId,
    this.playerId,
    this.racketId,
    this.mountingProfile,
    this.axisMap = const <String, int>{},
    this.calibratedAt,
    this.qualityScore, // 0..1 measured/derived from calibration routine, null if unknown
    this.status = 'unknown', // unknown/pending/valid/invalid
    this.notes,
  });

  final String calibrationId;
  final String deviceId;
  final String? playerId;
  final String? racketId;
  final String? mountingProfile;
  final Map<String, int> axisMap;
  final DateTime? calibratedAt;
  final double? qualityScore;
  final String status;
  final String? notes;

  bool get isValid => status == 'valid';

  Map<String, Object?> toJson() => <String, Object?>{
        'calibrationId': calibrationId,
        'deviceId': deviceId,
        'playerId': playerId,
        'racketId': racketId,
        'mountingProfile': mountingProfile,
        'axisMap': axisMap,
        'calibratedAtMs': calibratedAt?.millisecondsSinceEpoch,
        'qualityScore': qualityScore,
        'status': status,
        'notes': notes,
      };

  static RacketCalibration fromJson(Map<String, dynamic> json) {
    final calMs = json['calibratedAtMs'];
    return RacketCalibration(
      calibrationId: json['calibrationId'] as String,
      deviceId: json['deviceId'] as String,
      playerId: json['playerId'] as String?,
      racketId: json['racketId'] as String?,
      mountingProfile: json['mountingProfile'] as String?,
      axisMap: Map<String, int>.from(
        (json['axisMap'] as Map?)?.map((k, v) => MapEntry(k.toString(), (v as num).toInt())) ??
            const <String, int>{},
      ),
      calibratedAt:
          calMs is num ? DateTime.fromMillisecondsSinceEpoch(calMs.toInt()) : null,
      qualityScore: (json['qualityScore'] as num?)?.toDouble(),
      status: (json['status'] as String?) ?? 'unknown',
      notes: json['notes'] as String?,
    );
  }
}
