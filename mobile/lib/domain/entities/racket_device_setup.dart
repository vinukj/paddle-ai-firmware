/// Racket/device setup entity (§7). Comparable trends require similar setup.
class RacketDeviceSetup {
  const RacketDeviceSetup({
    required this.id,
    required this.playerId,
    this.racketId,
    this.sport,
    this.racketType,
    required this.deviceId,
    required this.mountingProfile,
    required this.calibrationProfileId,
    required this.axisMap,
    required this.calibrationAt,
    required this.firmwareVersion,
  });

  final String id;
  final String playerId;
  final String? racketId;
  final String? sport;
  final String? racketType;
  final String deviceId;
  final String mountingProfile;
  final String calibrationProfileId;
  final Map<String, int> axisMap; // TODO(domain): typed axis mapping.
  final DateTime calibrationAt;
  final String firmwareVersion;
}
