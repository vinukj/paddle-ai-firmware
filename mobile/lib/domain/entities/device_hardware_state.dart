/// Real device hardware state snapshot. All fields optional because they are
/// only known when reported by device/OS; no synthetic values.
class DeviceHardwareState {
  const DeviceHardwareState({
    required this.deviceId,
    this.firmwareVersion,
    this.hardwareRevision,
    this.batteryPercent,
    this.batteryCharging,
    this.rssiDbm,
    this.connectionState, // e.g. connected/disconnected/unknown
    this.lastSeenAt,
    this.mtuBytes,
    this.imuOdrHz,
    this.audioEnabled,
    this.notes,
  });

  final String deviceId;
  final String? firmwareVersion;
  final String? hardwareRevision;
  final int? batteryPercent; // 0-100 when known
  final bool? batteryCharging;
  final int? rssiDbm;
  final String? connectionState;
  final DateTime? lastSeenAt;
  final int? mtuBytes;
  final int? imuOdrHz;
  final bool? audioEnabled;
  final String? notes;

  bool get hasRealBattery => batteryPercent != null;
  bool get hasRealSignal => rssiDbm != null;

  Map<String, Object?> toJson() => <String, Object?>{
        'deviceId': deviceId,
        'firmwareVersion': firmwareVersion,
        'hardwareRevision': hardwareRevision,
        'batteryPercent': batteryPercent,
        'batteryCharging': batteryCharging,
        'rssiDbm': rssiDbm,
        'connectionState': connectionState,
        'lastSeenAtMs': lastSeenAt?.millisecondsSinceEpoch,
        'mtuBytes': mtuBytes,
        'imuOdrHz': imuOdrHz,
        'audioEnabled': audioEnabled,
        'notes': notes,
      };

  static DeviceHardwareState fromJson(Map<String, dynamic> json) {
    final lastSeenAtMs = json['lastSeenAtMs'];
    return DeviceHardwareState(
      deviceId: json['deviceId'] as String,
      firmwareVersion: json['firmwareVersion'] as String?,
      hardwareRevision: json['hardwareRevision'] as String?,
      batteryPercent: (json['batteryPercent'] as num?)?.toInt(),
      batteryCharging: json['batteryCharging'] as bool?,
      rssiDbm: (json['rssiDbm'] as num?)?.toInt(),
      connectionState: json['connectionState'] as String?,
      lastSeenAt: lastSeenAtMs is num
          ? DateTime.fromMillisecondsSinceEpoch(lastSeenAtMs.toInt())
          : null,
      mtuBytes: (json['mtuBytes'] as num?)?.toInt(),
      imuOdrHz: (json['imuOdrHz'] as num?)?.toInt(),
      audioEnabled: json['audioEnabled'] as bool?,
      notes: json['notes'] as String?,
    );
  }
}
