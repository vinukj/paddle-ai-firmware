/// Session metadata (§7). Distinguish transferred/verified/committed/deleted.
enum SessionSyncState { discovered, transferring, transferred, verified, committed, deleted, failed }

class Session {
  const Session({
    required this.sessionUuid,
    required this.deviceId,
    required this.playerId,
    required this.setupId,
    required this.sport,
    required this.startMonoMs,
    this.endMonoMs,
    this.wallClockAnchor,
    required this.firmwareVersion,
    required this.protocolVersion,
    required this.schemaVersion,
    required this.eventCount,
    required this.expectedBytes,
    required this.digest,
    required this.integrityStatus,
    required this.syncState,
    this.overflowIncompleteFlags = const {},
    this.sensorConfig = const {},
    this.qualitySummary = const {},
  });

  final String sessionUuid;
  final String deviceId;
  final String playerId;
  final String setupId;
  final String sport;
  final int startMonoMs;
  final int? endMonoMs;
  final DateTime? wallClockAnchor;
  final String firmwareVersion;
  final String protocolVersion;
  final int schemaVersion;
  final int eventCount;
  final int expectedBytes;
  final String digest;
  final String integrityStatus; // TODO(domain): typed enum/status object.
  final SessionSyncState syncState;
  final Set<String> overflowIncompleteFlags;
  final Map<String, Object?> sensorConfig;
  final Map<String, Object?> qualitySummary;
}
