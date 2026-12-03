import 'dart:typed_data';

import 'protocol_constants.dart';

/// Draft session header (128 bytes) per protocol/schema/v0.md.
/// DRAFT / NOT FROZEN. Layout, CRC params, scales, and units are TBD.
class SessionHeaderV0Draft {
  const SessionHeaderV0Draft({
    required this.headerMagic,
    required this.headerVersion,
    required this.schemaVersion,
    required this.protocolVersion,
    required this.firmwareVersion,
    required this.featureAlgoVersion,
    required this.sensorProfileId,
    required this.imuAccelRangeG,
    required this.imuGyroRangeDps,
    required this.imuOdrHz,
    required this.accelScaleQ16,
    required this.gyroScaleQ16,
    required this.accelRmsScaleQ16,
    required this.gyroRmsScaleQ16,
    required this.jerkScaleQ16,
    required this.attitudeDeltaScaleQ16,
    required this.audioEnvScaleQ8,
    required this.audioTransientScaleQ8,
    required this.audioRingdownScaleQ8,
    required this.audioNoiseScaleQ8,
    required this.axisMapId,
    required this.calibrationId,
    required this.sportSelected,
    required this.reserved0,
    required this.sessionStartUnixMs,
    required this.deviceSessionUuid,
    required this.eventCount,
    required this.recordSizeBytes,
    required this.supportedFlagsMask,
    required this.sessionStatus,
    required this.reserved1,
    required this.headerCrc16,
    required this.reserved2,
    required this.rawBytes,
  });

  final String headerMagic; // 4 ASCII
  final int headerVersion; // u16
  final int schemaVersion; // u8
  final int protocolVersion; // u8
  final String firmwareVersion; // 16-byte fixed UTF-8, null-padded
  final int featureAlgoVersion; // u16
  final int sensorProfileId; // u16
  final int imuAccelRangeG; // u16
  final int imuGyroRangeDps; // u16
  final int imuOdrHz; // u16
  final int accelScaleQ16; // u32
  final int gyroScaleQ16; // u32
  final int accelRmsScaleQ16; // u32
  final int gyroRmsScaleQ16; // u32
  final int jerkScaleQ16; // u32
  final int attitudeDeltaScaleQ16; // u32
  final int audioEnvScaleQ8; // u16
  final int audioTransientScaleQ8; // u16
  final int audioRingdownScaleQ8; // u16
  final int audioNoiseScaleQ8; // u16
  final int axisMapId; // u16
  final String calibrationId; // 16-byte fixed UTF-8, null-padded
  final int sportSelected; // u8
  final Uint8List reserved0; // 3 bytes
  final int sessionStartUnixMs; // u64
  final Uint8List deviceSessionUuid; // 16 bytes
  final int eventCount; // u32
  final int recordSizeBytes; // u16
  final int supportedFlagsMask; // u16
  final int sessionStatus; // u8
  final Uint8List reserved1; // 3 bytes
  final int headerCrc16; // u16
  final Uint8List reserved2; // 2 bytes
  final Uint8List rawBytes;

  /// DRAFT placeholder CRC over bytes 0-123. NOT protocol-final.
  int get crc16ComputedPlaceholder => Crc16Placeholder.computeSessionHeader(rawBytes);

  /// Whether stored CRC matches draft placeholder CRC. NOT protocol-final.
  bool get crc16PlaceholderValid => headerCrc16 == crc16ComputedPlaceholder;

  static SessionHeaderV0Draft decode(
    Uint8List bytes, {
    bool verifyCrc16Placeholder = false,
  }) {
    if (bytes.length != SessionHeaderV0DraftLayout.size) {
      throw FormatException(
        'Invalid session header length: ${bytes.length}, '
        'expected ${SessionHeaderV0DraftLayout.size}',
      );
    }
    final raw = Uint8List.fromList(bytes);
    final bd = ByteData.sublistView(raw);
    const le = Endian.little;

    final storedCrc = bd.getUint16(SessionHeaderV0DraftLayout.crcOffset, le);
    if (verifyCrc16Placeholder) {
      final computed = Crc16Placeholder.computeSessionHeader(raw);
      if (storedCrc != computed) {
        throw FormatException(
          'Session header CRC16 placeholder mismatch: stored=0x'
          '${storedCrc.toRadixString(16)} computed=0x${computed.toRadixString(16)}. '
          'NOTE: CRC params are draft placeholders, not protocol-final.',
        );
      }
    }

    return SessionHeaderV0Draft(
      headerMagic: _readFixedAscii(raw, 0, 4),
      headerVersion: bd.getUint16(4, le),
      schemaVersion: bd.getUint8(6),
      protocolVersion: bd.getUint8(7),
      firmwareVersion: _readFixedAscii(raw, 8, 16),
      featureAlgoVersion: bd.getUint16(24, le),
      sensorProfileId: bd.getUint16(26, le),
      imuAccelRangeG: bd.getUint16(28, le),
      imuGyroRangeDps: bd.getUint16(30, le),
      imuOdrHz: bd.getUint16(32, le),
      accelScaleQ16: bd.getUint32(34, le),
      gyroScaleQ16: bd.getUint32(38, le),
      accelRmsScaleQ16: bd.getUint32(42, le),
      gyroRmsScaleQ16: bd.getUint32(46, le),
      jerkScaleQ16: bd.getUint32(50, le),
      attitudeDeltaScaleQ16: bd.getUint32(54, le),
      audioEnvScaleQ8: bd.getUint16(58, le),
      audioTransientScaleQ8: bd.getUint16(60, le),
      audioRingdownScaleQ8: bd.getUint16(62, le),
      audioNoiseScaleQ8: bd.getUint16(64, le),
      axisMapId: bd.getUint16(66, le),
      calibrationId: _readFixedAscii(raw, 68, 16),
      sportSelected: bd.getUint8(84),
      reserved0: Uint8List.fromList(raw.sublist(85, 88)),
      sessionStartUnixMs: bd.getUint64(88, le),
      deviceSessionUuid: Uint8List.fromList(raw.sublist(96, 112)),
      eventCount: bd.getUint32(112, le),
      recordSizeBytes: bd.getUint16(116, le),
      supportedFlagsMask: bd.getUint16(118, le),
      sessionStatus: bd.getUint8(120),
      reserved1: Uint8List.fromList(raw.sublist(121, 124)),
      headerCrc16: storedCrc,
      reserved2: Uint8List.fromList(raw.sublist(126, 128)),
      rawBytes: raw,
    );
  }

  Uint8List encode({int? crc16Override}) {
    final bytes = Uint8List(SessionHeaderV0DraftLayout.size);
    final bd = ByteData.sublistView(bytes);
    const le = Endian.little;

    _writeFixedAscii(bytes, 0, 4, headerMagic);
    bd.setUint16(4, headerVersion, le);
    bd.setUint8(6, schemaVersion);
    bd.setUint8(7, protocolVersion);
    _writeFixedAscii(bytes, 8, 16, firmwareVersion);
    bd.setUint16(24, featureAlgoVersion, le);
    bd.setUint16(26, sensorProfileId, le);
    bd.setUint16(28, imuAccelRangeG, le);
    bd.setUint16(30, imuGyroRangeDps, le);
    bd.setUint16(32, imuOdrHz, le);
    bd.setUint32(34, accelScaleQ16, le);
    bd.setUint32(38, gyroScaleQ16, le);
    bd.setUint32(42, accelRmsScaleQ16, le);
    bd.setUint32(46, gyroRmsScaleQ16, le);
    bd.setUint32(50, jerkScaleQ16, le);
    bd.setUint32(54, attitudeDeltaScaleQ16, le);
    bd.setUint16(58, audioEnvScaleQ8, le);
    bd.setUint16(60, audioTransientScaleQ8, le);
    bd.setUint16(62, audioRingdownScaleQ8, le);
    bd.setUint16(64, audioNoiseScaleQ8, le);
    bd.setUint16(66, axisMapId, le);
    _writeFixedAscii(bytes, 68, 16, calibrationId);
    bd.setUint8(84, sportSelected);
    _writeFixedBytes(bytes, 85, 3, reserved0);
    bd.setUint64(88, sessionStartUnixMs, le);
    _writeFixedBytes(bytes, 96, 16, deviceSessionUuid);
    bd.setUint32(112, eventCount, le);
    bd.setUint16(116, recordSizeBytes, le);
    bd.setUint16(118, supportedFlagsMask, le);
    bd.setUint8(120, sessionStatus);
    _writeFixedBytes(bytes, 121, 3, reserved1);

    final crc = crc16Override ?? Crc16Placeholder.computeSessionHeader(bytes);
    bd.setUint16(SessionHeaderV0DraftLayout.crcOffset, crc, le);
    _writeFixedBytes(bytes, 126, 2, reserved2);
    return bytes;
  }
}

/// Draft session trailer/checkpoint (64 bytes) per protocol/schema/v0.md.
/// DRAFT / NOT FROZEN. Layout, CRC/digest params, and coverage are TBD.
class SessionTrailerV0Draft {
  const SessionTrailerV0Draft({
    required this.trailerMagic,
    required this.trailerVersion,
    required this.schemaVersion,
    required this.sessionStatus,
    required this.deviceSessionUuid,
    required this.finalEventCount,
    required this.firstEventSeq,
    required this.lastEventSeq,
    required this.sessionBytes,
    required this.sessionCrc32Placeholder,
    required this.checkpointIndex,
    required this.checkpointOffset,
    required this.flags,
    required this.reserved0,
    required this.reserved1,
    required this.trailerCrc16,
    required this.reserved2,
    required this.rawBytes,
  });

  final String trailerMagic; // 4 ASCII
  final int trailerVersion; // u16
  final int schemaVersion; // u8
  final int sessionStatus; // u8
  final Uint8List deviceSessionUuid; // 16 bytes
  final int finalEventCount; // u32
  final int firstEventSeq; // u32
  final int lastEventSeq; // u32
  final int sessionBytes; // u32
  final int sessionCrc32Placeholder; // u32 DRAFT/NOT FINAL
  final int checkpointIndex; // u32
  final int checkpointOffset; // u32
  final int flags; // u16
  final Uint8List reserved0; // 2 bytes
  final Uint8List reserved1; // 4 bytes
  final int trailerCrc16; // u16
  final Uint8List reserved2; // 2 bytes
  final Uint8List rawBytes;

  /// DRAFT placeholder CRC16 over bytes 0-59. NOT protocol-final.
  int get crc16ComputedPlaceholder => Crc16Placeholder.computeSessionTrailer(rawBytes);
  bool get crc16PlaceholderValid => trailerCrc16 == crc16ComputedPlaceholder;

  /// DRAFT example digest coverage only (bytes 0-39 with digest+CRC16 zeroed).
  /// NOT protocol-final.
  int get sessionDigestComputedPlaceholder => Crc32Placeholder.computeSessionTrailerDigest(rawBytes);

  static SessionTrailerV0Draft decode(
    Uint8List bytes, {
    bool verifyCrc16Placeholder = false,
  }) {
    if (bytes.length != SessionTrailerV0DraftLayout.size) {
      throw FormatException(
        'Invalid session trailer length: ${bytes.length}, '
        'expected ${SessionTrailerV0DraftLayout.size}',
      );
    }
    final raw = Uint8List.fromList(bytes);
    final bd = ByteData.sublistView(raw);
    const le = Endian.little;

    final storedCrc = bd.getUint16(SessionTrailerV0DraftLayout.crc16Offset, le);
    if (verifyCrc16Placeholder) {
      final computed = Crc16Placeholder.computeSessionTrailer(raw);
      if (storedCrc != computed) {
        throw FormatException(
          'Session trailer CRC16 placeholder mismatch: stored=0x'
          '${storedCrc.toRadixString(16)} computed=0x${computed.toRadixString(16)}. '
          'NOTE: CRC params are draft placeholders, not protocol-final.',
        );
      }
    }

    return SessionTrailerV0Draft(
      trailerMagic: _readFixedAscii(raw, 0, 4),
      trailerVersion: bd.getUint16(4, le),
      schemaVersion: bd.getUint8(6),
      sessionStatus: bd.getUint8(7),
      deviceSessionUuid: Uint8List.fromList(raw.sublist(8, 24)),
      finalEventCount: bd.getUint32(24, le),
      firstEventSeq: bd.getUint32(28, le),
      lastEventSeq: bd.getUint32(32, le),
      sessionBytes: bd.getUint32(36, le),
      sessionCrc32Placeholder: bd.getUint32(40, le),
      checkpointIndex: bd.getUint32(44, le),
      checkpointOffset: bd.getUint32(48, le),
      flags: bd.getUint16(52, le),
      reserved0: Uint8List.fromList(raw.sublist(54, 56)),
      reserved1: Uint8List.fromList(raw.sublist(56, 60)),
      trailerCrc16: storedCrc,
      reserved2: Uint8List.fromList(raw.sublist(62, 64)),
      rawBytes: raw,
    );
  }

  Uint8List encode({int? crc16Override}) {
    final bytes = Uint8List(SessionTrailerV0DraftLayout.size);
    final bd = ByteData.sublistView(bytes);
    const le = Endian.little;

    _writeFixedAscii(bytes, 0, 4, trailerMagic);
    bd.setUint16(4, trailerVersion, le);
    bd.setUint8(6, schemaVersion);
    bd.setUint8(7, sessionStatus);
    _writeFixedBytes(bytes, 8, 16, deviceSessionUuid);
    bd.setUint32(24, finalEventCount, le);
    bd.setUint32(28, firstEventSeq, le);
    bd.setUint32(32, lastEventSeq, le);
    bd.setUint32(36, sessionBytes, le);
    bd.setUint32(40, sessionCrc32Placeholder, le);
    bd.setUint32(44, checkpointIndex, le);
    bd.setUint32(48, checkpointOffset, le);
    bd.setUint16(52, flags, le);
    _writeFixedBytes(bytes, 54, 2, reserved0);
    _writeFixedBytes(bytes, 56, 4, reserved1);

    final crc = crc16Override ?? Crc16Placeholder.computeSessionTrailer(bytes);
    bd.setUint16(SessionTrailerV0DraftLayout.crc16Offset, crc, le);
    _writeFixedBytes(bytes, 62, 2, reserved2);
    return bytes;
  }
}

String _readFixedAscii(Uint8List bytes, int offset, int length) {
  final end = offset + length;
  var nul = end;
  for (var i = offset; i < end; i++) {
    if (bytes[i] == 0) {
      nul = i;
      break;
    }
  }
  return String.fromCharCodes(bytes.sublist(offset, nul));
}

void _writeFixedAscii(Uint8List bytes, int offset, int length, String value) {
  final codeUnits = value.codeUnits;
  final n = codeUnits.length < length ? codeUnits.length : length;
  for (var i = 0; i < n; i++) {
    bytes[offset + i] = codeUnits[i] & 0xFF;
  }
  for (var i = n; i < length; i++) {
    bytes[offset + i] = 0;
  }
}

void _writeFixedBytes(Uint8List bytes, int offset, int length, List<int> value) {
  final n = value.length < length ? value.length : length;
  for (var i = 0; i < n; i++) {
    bytes[offset + i] = value[i] & 0xFF;
  }
  for (var i = n; i < length; i++) {
    bytes[offset + i] = 0;
  }
}
