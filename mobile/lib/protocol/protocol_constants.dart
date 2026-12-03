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

/// CRC parameters are intentionally undefined until protocol spec is frozen.
/// TODO(protocol): define CRC-16 polynomial/init/refin/refout/xorout/check.
class Crc16SpecPlaceholder {
  const Crc16SpecPlaceholder._();
}
