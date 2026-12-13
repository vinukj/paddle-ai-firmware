import 'session.dart';

/// A session discovered on device but not yet durably committed locally.
/// Represents real transfer state; no synthetic progress.
class PendingDeviceSession {
  const PendingDeviceSession({
    required this.deviceId,
    required this.sessionUuid,
    required this.syncState,
    this.startMonoMs,
    this.endMonoMs,
    this.expectedBytes,
    this.receivedBytes,
    this.eventCount,
    this.lastError,
    this.discoveredAt,
    this.updatedAt,
  });

  final String deviceId;
  final String sessionUuid;
  final SessionSyncState syncState;
  final int? startMonoMs;
  final int? endMonoMs;
  final int? expectedBytes;
  final int? receivedBytes;
  final int? eventCount;
  final String? lastError;
  final DateTime? discoveredAt;
  final DateTime? updatedAt;

  double? get transferProgress {
    final expected = expectedBytes;
    final received = receivedBytes;
    if (expected == null || expected <= 0 || received == null) return null;
    final p = received / expected;
    if (p < 0) return 0;
    if (p > 1) return 1;
    return p;
  }

  Map<String, Object?> toJson() => <String, Object?>{
        'deviceId': deviceId,
        'sessionUuid': sessionUuid,
        'syncState': syncState.name,
        'startMonoMs': startMonoMs,
        'endMonoMs': endMonoMs,
        'expectedBytes': expectedBytes,
        'receivedBytes': receivedBytes,
        'eventCount': eventCount,
        'lastError': lastError,
        'discoveredAtMs': discoveredAt?.millisecondsSinceEpoch,
        'updatedAtMs': updatedAt?.millisecondsSinceEpoch,
      };

  static PendingDeviceSession fromJson(Map<String, dynamic> json) {
    DateTime? dt(Object? v) =>
        v is num ? DateTime.fromMillisecondsSinceEpoch(v.toInt()) : null;
    return PendingDeviceSession(
      deviceId: json['deviceId'] as String,
      sessionUuid: json['sessionUuid'] as String,
      syncState: SessionSyncState.values.byName(json['syncState'] as String),
      startMonoMs: (json['startMonoMs'] as num?)?.toInt(),
      endMonoMs: (json['endMonoMs'] as num?)?.toInt(),
      expectedBytes: (json['expectedBytes'] as num?)?.toInt(),
      receivedBytes: (json['receivedBytes'] as num?)?.toInt(),
      eventCount: (json['eventCount'] as num?)?.toInt(),
      lastError: json['lastError'] as String?,
      discoveredAt: dt(json['discoveredAtMs']),
      updatedAt: dt(json['updatedAtMs']),
    );
  }
}
