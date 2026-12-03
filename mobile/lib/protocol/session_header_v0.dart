import 'dart:typed_data';

/// Draft session header/trailer concepts from docs/paddle.md §5.
///
/// DRAFT / NOT FROZEN. Actual binary layout, sizes, and CRC/digest params
/// must be defined in the shared protocol spec and validated by golden vectors.
class SessionHeaderV0Draft {
  const SessionHeaderV0Draft({
    required this.schemaVersion,
    required this.firmwareVersion,
    required this.protocolVersion,
    required this.sessionId,
    required this.eventCount,
    required this.recordSizeBytes,
    required this.sensorConfig,
    required this.rawBytes,
  });

  final int schemaVersion;
  final String firmwareVersion;
  final String protocolVersion;
  final String sessionId;
  final int eventCount;
  final int recordSizeBytes;
  final Map<String, Object?> sensorConfig;
  final Uint8List rawBytes;

  static SessionHeaderV0Draft decode(Uint8List bytes) {
    // TODO(protocol): replace with explicit fixed-endian field parsing once
    // header layout is frozen. Header must include schema/firmware/protocol
    // versions, sensor/profile config, units/scales, calibration ID,
    // sport (if available), session start metadata, event count/record size,
    // supported flags.
    throw UnimplementedError(
      'SessionHeaderV0Draft.decode is a scaffold stub; freeze header layout first.',
    );
  }
}

class SessionTrailerV0Draft {
  const SessionTrailerV0Draft({
    required this.finalEventCount,
    required this.firstSequence,
    required this.lastSequence,
    required this.sessionDigest,
    required this.isComplete,
  });

  final int finalEventCount;
  final int firstSequence;
  final int lastSequence;
  final Uint8List sessionDigest;
  final bool isComplete;

  static SessionTrailerV0Draft decode(Uint8List bytes) {
    // TODO(protocol): parse final count, sequence range, session CRC/digest,
    // complete/incomplete status per frozen spec.
    throw UnimplementedError(
      'SessionTrailerV0Draft.decode is a scaffold stub; freeze trailer layout first.',
    );
  }
}
