import 'dart:typed_data';

/// Immutable decoded device observation (§5, §7). No firmware truth label.
class CandidateEvent {
  const CandidateEvent({
    required this.deviceId,
    required this.sessionUuid,
    required this.eventSeq,
    required this.startMs,
    required this.durationMs,
    required this.schemaVersion,
    required this.qualityFlags,
    required this.crcOk,
    required this.rawBytes,
    this.decodedFeatures = const {},
  });

  final String deviceId;
  final String sessionUuid;
  final int eventSeq;
  final int startMs;
  final int durationMs;
  final int schemaVersion;
  final int qualityFlags;
  final bool crcOk;
  final Uint8List rawBytes;
  final Map<String, Object?> decodedFeatures; // TODO(protocol): typed feature model.

  String get key => '$deviceId:$sessionUuid:$eventSeq';
}
