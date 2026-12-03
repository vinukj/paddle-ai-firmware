import 'dart:typed_data';

import 'protocol_constants.dart';

/// Draft codec for the 64-byte candidate event record (§5, schema v0).
///
/// IMPORTANT:
/// - DRAFT / NOT FROZEN. Freeze only after schema review + golden vectors.
/// - Do not cast native structs; parse explicit offsets with fixed endianness.
/// - Preserve flags/sentinels; do not coerce invalid fields into normal numbers.
/// - Validate lengths before allocation/parsing.
/// - CRC-16 is a PLACEHOLDER computation until protocol params are frozen.
/// - Physical units/scales for raw sensor/audio fields are declared in the
///   session header, not hardcoded here.
class CandidateEventRecordV0Draft {
  CandidateEventRecordV0Draft({
    required this.schemaVersion,
    required this.eventFlags,
    required this.eventSequence,
    required this.eventStartMs,
    required this.totalDurationMs,
    required this.preparationDurationMs,
    required this.forwardDurationMs,
    required this.followThroughDurationMs,
    required this.peakGyroXyzRaw,
    required this.peakAccelXyzRaw,
    required this.gyroRmsXyzRaw,
    required this.accelRmsXyzRaw,
    required this.peakJerkProxyRaw,
    required this.attitudeDeltaXyzRaw,
    required this.audioEnvelopePeakRaw,
    required this.audioTransientBandEnergyRaw,
    required this.audioImuTransientOffsetMs,
    required this.postTransientRingdownRaw,
    required this.preEventNoiseEnergyRaw,
    required this.qualityFlags,
    required this.crc16,
    required this.rawBytes,
  });

  final int schemaVersion;
  final int eventFlags;
  final int eventSequence;
  final int eventStartMs;
  final int totalDurationMs;
  final int preparationDurationMs;
  final int forwardDurationMs;
  final int followThroughDurationMs;
  final List<int> peakGyroXyzRaw; // 3 x i16
  final List<int> peakAccelXyzRaw; // 3 x i16
  final List<int> gyroRmsXyzRaw; // 3 x u16
  final List<int> accelRmsXyzRaw; // 3 x u16
  final int peakJerkProxyRaw; // u16
  final List<int> attitudeDeltaXyzRaw; // 3 x i16, yaw drift-prone/invalid flag
  final int audioEnvelopePeakRaw; // u16, reserved/zero with flag if unavailable
  final int audioTransientBandEnergyRaw; // u16
  final int audioImuTransientOffsetMs; // i16, sentinel if unavailable (TBD)
  final int postTransientRingdownRaw; // u16
  final int preEventNoiseEnergyRaw; // u16
  final int qualityFlags;
  final int crc16;
  final Uint8List rawBytes;

  /// Computes the draft placeholder CRC over bytes 0-61.
  ///
  /// WARNING: placeholder only, NOT protocol-final.
  int get crc16ComputedPlaceholder => Crc16Placeholder.computeEventRecord(rawBytes);

  /// Whether the stored CRC matches the draft placeholder CRC.
  ///
  /// WARNING: this uses placeholder CRC params; do not treat as final protocol
  /// integrity validation.
  bool get crc16PlaceholderValid => crc16 == crc16ComputedPlaceholder;

  static CandidateEventRecordV0Draft decode(
    Uint8List bytes, {
    bool verifyCrc16Placeholder = false,
  }) {
    if (bytes.length != ProtocolV0Draft.candidateEventRecordBytes) {
      throw FormatException(
        'Invalid candidate event record length: ${bytes.length}, '
        'expected ${ProtocolV0Draft.candidateEventRecordBytes}',
      );
    }

    final bd = ByteData.sublistView(bytes);
    // Draft assumes little-endian as stated in §5/schema v0; confirm when frozen.
    const le = Endian.little;

    final raw = Uint8List.fromList(bytes);
    final storedCrc = bd.getUint16(ProtocolV0Draft.crcOffset, le);
    if (verifyCrc16Placeholder) {
      final computed = Crc16Placeholder.computeEventRecord(raw);
      if (storedCrc != computed) {
        throw FormatException(
          'Candidate event CRC16 placeholder mismatch: stored=0x'
          '${storedCrc.toRadixString(16)} computed=0x${computed.toRadixString(16)}. '
          'NOTE: CRC params are draft placeholders, not protocol-final.',
        );
      }
    }

    return CandidateEventRecordV0Draft(
      schemaVersion: bd.getUint8(ProtocolV0Draft.schemaVersionOffset),
      eventFlags: bd.getUint8(ProtocolV0Draft.flagsOffset),
      eventSequence: bd.getUint32(ProtocolV0Draft.eventSeqOffset, le),
      eventStartMs: bd.getUint32(ProtocolV0Draft.eventStartMsOffset, le),
      totalDurationMs: bd.getUint16(ProtocolV0Draft.totalDurationMsOffset, le),
      preparationDurationMs: bd.getUint16(ProtocolV0Draft.prepDurationMsOffset, le),
      forwardDurationMs: bd.getUint16(ProtocolV0Draft.forwardDurationMsOffset, le),
      followThroughDurationMs:
          bd.getUint16(ProtocolV0Draft.followThroughDurationMsOffset, le),
      peakGyroXyzRaw: _readInt16x3(bd, ProtocolV0Draft.peakGyroOffset, le),
      peakAccelXyzRaw: _readInt16x3(bd, ProtocolV0Draft.peakAccelOffset, le),
      gyroRmsXyzRaw: _readUint16x3(bd, ProtocolV0Draft.gyroRmsOffset, le),
      accelRmsXyzRaw: _readUint16x3(bd, ProtocolV0Draft.accelRmsOffset, le),
      peakJerkProxyRaw: bd.getUint16(ProtocolV0Draft.peakJerkOffset, le),
      attitudeDeltaXyzRaw:
          _readInt16x3(bd, ProtocolV0Draft.attitudeDeltaOffset, le),
      audioEnvelopePeakRaw: bd.getUint16(ProtocolV0Draft.audioPeakOffset, le),
      audioTransientBandEnergyRaw:
          bd.getUint16(ProtocolV0Draft.audioBandEnergyOffset, le),
      audioImuTransientOffsetMs:
          bd.getInt16(ProtocolV0Draft.audioImuTransientOffsetOffset, le),
      postTransientRingdownRaw: bd.getUint16(ProtocolV0Draft.ringdownOffset, le),
      preEventNoiseEnergyRaw:
          bd.getUint16(ProtocolV0Draft.preEventNoiseOffset, le),
      qualityFlags: bd.getUint16(ProtocolV0Draft.qualityFlagsOffset, le),
      crc16: storedCrc,
      rawBytes: raw,
    );
  }

  /// Encodes this record to 64 bytes using explicit little-endian layout.
  ///
  /// Computes CRC-16 using the draft PLACEHOLDER params unless [crc16Override]
  /// is provided. CRC params are NOT protocol-final.
  Uint8List encode({int? crc16Override}) {
    final bytes = Uint8List(ProtocolV0Draft.candidateEventRecordBytes);
    final bd = ByteData.sublistView(bytes);
    const le = Endian.little;

    bd.setUint8(ProtocolV0Draft.schemaVersionOffset, schemaVersion);
    bd.setUint8(ProtocolV0Draft.flagsOffset, eventFlags);
    bd.setUint32(ProtocolV0Draft.eventSeqOffset, eventSequence, le);
    bd.setUint32(ProtocolV0Draft.eventStartMsOffset, eventStartMs, le);
    bd.setUint16(ProtocolV0Draft.totalDurationMsOffset, totalDurationMs, le);
    bd.setUint16(ProtocolV0Draft.prepDurationMsOffset, preparationDurationMs, le);
    bd.setUint16(ProtocolV0Draft.forwardDurationMsOffset, forwardDurationMs, le);
    bd.setUint16(
      ProtocolV0Draft.followThroughDurationMsOffset,
      followThroughDurationMs,
      le,
    );
    _writeInt16x3(bd, ProtocolV0Draft.peakGyroOffset, peakGyroXyzRaw, le);
    _writeInt16x3(bd, ProtocolV0Draft.peakAccelOffset, peakAccelXyzRaw, le);
    _writeUint16x3(bd, ProtocolV0Draft.gyroRmsOffset, gyroRmsXyzRaw, le);
    _writeUint16x3(bd, ProtocolV0Draft.accelRmsOffset, accelRmsXyzRaw, le);
    bd.setUint16(ProtocolV0Draft.peakJerkOffset, peakJerkProxyRaw, le);
    _writeInt16x3(bd, ProtocolV0Draft.attitudeDeltaOffset, attitudeDeltaXyzRaw, le);
    bd.setUint16(ProtocolV0Draft.audioPeakOffset, audioEnvelopePeakRaw, le);
    bd.setUint16(
      ProtocolV0Draft.audioBandEnergyOffset,
      audioTransientBandEnergyRaw,
      le,
    );
    bd.setInt16(
      ProtocolV0Draft.audioImuTransientOffsetOffset,
      audioImuTransientOffsetMs,
      le,
    );
    bd.setUint16(ProtocolV0Draft.ringdownOffset, postTransientRingdownRaw, le);
    bd.setUint16(ProtocolV0Draft.preEventNoiseOffset, preEventNoiseEnergyRaw, le);
    bd.setUint16(ProtocolV0Draft.qualityFlagsOffset, qualityFlags, le);

    final crc = crc16Override ?? Crc16Placeholder.computeEventRecord(bytes);
    bd.setUint16(ProtocolV0Draft.crcOffset, crc, le);
    return bytes;
  }

  static List<int> _readInt16x3(ByteData bd, int offset, Endian endian) {
    return List<int>.unmodifiable(<int>[
      bd.getInt16(offset, endian),
      bd.getInt16(offset + 2, endian),
      bd.getInt16(offset + 4, endian),
    ]);
  }

  static List<int> _readUint16x3(ByteData bd, int offset, Endian endian) {
    return List<int>.unmodifiable(<int>[
      bd.getUint16(offset, endian),
      bd.getUint16(offset + 2, endian),
      bd.getUint16(offset + 4, endian),
    ]);
  }

  static void _writeInt16x3(ByteData bd, int offset, List<int> values, Endian endian) {
    if (values.length != 3) {
      throw ArgumentError('Expected 3 values at offset $offset, got ${values.length}');
    }
    bd.setInt16(offset, values[0], endian);
    bd.setInt16(offset + 2, values[1], endian);
    bd.setInt16(offset + 4, values[2], endian);
  }

  static void _writeUint16x3(ByteData bd, int offset, List<int> values, Endian endian) {
    if (values.length != 3) {
      throw ArgumentError('Expected 3 values at offset $offset, got ${values.length}');
    }
    bd.setUint16(offset, values[0], endian);
    bd.setUint16(offset + 2, values[1], endian);
    bd.setUint16(offset + 4, values[2], endian);
  }
}
