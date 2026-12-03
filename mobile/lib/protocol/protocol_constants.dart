/// Protocol v0 draft constants grounded in docs/paddle.md §5.
///
/// DRAFT / NOT FROZEN: freeze only after first device-to-app prototype,
/// schema review, and shared golden vectors passing in firmware and Dart.
class ProtocolV0Draft {
  const ProtocolV0Draft._();

  static const int schemaVersion = 0; // TODO: confirm actual v0 value when frozen.
  static const int candidateEventRecordBytes = 64;
  static const int crcCoverStart = 0;
  static const int crcCoverEndExclusive = 62; // bytes 0-61
  static const int crcOffset = 62;
  static const int crcBytes = 2;

  // Candidate event record offsets (bytes), per paddle.md §5 draft table.
  static const int schemaVersionOffset = 0;
  static const int flagsOffset = 1;
  static const int eventSeqOffset = 2;
  static const int eventStartMsOffset = 6;
  static const int totalDurationMsOffset = 10;
  static const int prepDurationMsOffset = 12;
  static const int forwardDurationMsOffset = 14;
  static const int followThroughDurationMsOffset = 16;
  static const int peakGyroOffset = 18; // 3 x i16
  static const int peakAccelOffset = 24; // 3 x i16
  static const int gyroRmsOffset = 30; // 3 x u16
  static const int accelRmsOffset = 36; // 3 x u16
  static const int peakJerkOffset = 42; // u16
  static const int attitudeDeltaOffset = 44; // 3 x i16, yaw drift-prone/invalid flag
  static const int audioPeakOffset = 50; // u16
  static const int audioBandEnergyOffset = 52; // u16
  static const int audioImuTransientOffsetOffset = 54; // i16
  static const int ringdownOffset = 56; // u16
  static const int preEventNoiseOffset = 58; // u16
  static const int qualityFlagsOffset = 60; // u16
}

/// PLACEHOLDER CRC-16 parameters - NOT PROTOCOL-FINAL.
///
/// The protocol spec must pin polynomial, init, refin/refout, xorout, and a
/// canonical check value before Phase 1 release. Until then, this placeholder
/// keeps codec/tests deterministic and clearly marked as draft.
///
/// Placeholder: CRC-16/CCITT-FALSE-like params (NOT final protocol choice).
class Crc16Placeholder {
  const Crc16Placeholder._();

  static const String name = 'CRC-16/CCITT-FALSE';
  static const int poly = 0x1021;
  static const int init = 0xFFFF;
  static const bool refin = false;
  static const bool refout = false;
  static const int xorout = 0x0000;
  static const bool isFinal = false;

  /// Computes the draft placeholder CRC-16 over [bytes].
  ///
  /// WARNING: NOT protocol-final. Replace when protocol/schema/v0.md fixes
  /// CRC parameters and golden vectors are regenerated.
  static int compute(List<int> bytes, {int start = 0, int? end}) {
    final endIndex = end ?? bytes.length;
    var crc = init;
    for (var i = start; i < endIndex; i++) {
      crc ^= (bytes[i] & 0xFF) << 8;
      for (var bit = 0; bit < 8; bit++) {
        if ((crc & 0x8000) != 0) {
          crc = ((crc << 1) ^ poly) & 0xFFFF;
        } else {
          crc = (crc << 1) & 0xFFFF;
        }
      }
    }
    return crc ^ xorout;
  }

  /// Computes placeholder CRC over the canonical event-record coverage.
  static int computeEventRecord(List<int> bytes) {
    return compute(
      bytes,
      start: ProtocolV0Draft.crcCoverStart,
      end: ProtocolV0Draft.crcCoverEndExclusive,
    );
  }
}
