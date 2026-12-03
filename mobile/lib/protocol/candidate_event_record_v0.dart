import 'dart:typed_data';

import 'protocol_constants.dart';

/// Draft decoder for the 64-byte candidate event record (§5).
///
/// IMPORTANT:
/// - This is a scaffold stub, not a frozen/validated decoder.
/// - Do not cast native structs; parse explicit offsets with fixed endianness.
/// - Preserve flags/sentinels; do not coerce invalid fields into normal numbers.
/// - Validate lengths before allocation/parsing.
/// - Golden vectors in shared protocol/testdata must pass in firmware and Dart
///   before this is trusted.
class CandidateEventRecordV0Draft {
  CandidateEventRecordV0Draft({
    required this.schemaVersion,
    required this.eventFlags,
    required this.eventSequence,
    required this.eventStartMs,
    required this.totalDurationMs,
    required this.qualityFlags,
    required this.crc16,
    required this.rawBytes,
  });

  final int schemaVersion;
  final int eventFlags;
  final int eventSequence;
  final int eventStartMs;
  final int totalDurationMs;
  final int qualityFlags;
  final int crc16;
  final Uint8List rawBytes;

  static CandidateEventRecordV0Draft decode(Uint8List bytes) {
    if (bytes.length != ProtocolV0Draft.candidateEventRecordBytes) {
      throw FormatException(
        'Invalid candidate event record length: ${bytes.length}, '
        'expected ${ProtocolV0Draft.candidateEventRecordBytes}',
      );
    }

    final bd = ByteData.sublistView(bytes);
    // Draft assumes little-endian as stated in §5; confirm in frozen spec.
    const le = Endian.little;

    final record = CandidateEventRecordV0Draft(
      schemaVersion: bd.getUint8(ProtocolV0Draft.schemaVersionOffset),
      eventFlags: bd.getUint8(ProtocolV0Draft.flagsOffset),
      eventSequence: bd.getUint32(ProtocolV0Draft.eventSeqOffset, le),
      eventStartMs: bd.getUint32(ProtocolV0Draft.eventStartMsOffset, le),
      totalDurationMs: bd.getUint16(ProtocolV0Draft.totalDurationMsOffset, le),
      qualityFlags: bd.getUint16(ProtocolV0Draft.qualityFlagsOffset, le),
      crc16: bd.getUint16(ProtocolV0Draft.crcOffset, le),
      rawBytes: Uint8List.fromList(bytes),
    );

    // TODO(protocol): verify CRC-16 over bytes 0-61 using frozen params.
    // TODO(protocol): decode all fields (durations, peaks, RMS, jerk, attitude,
    // audio features, transient offsets, ringdown, pre-noise) with unit/scales
    // from session header.
    // TODO(protocol): preserve invalid/sentinel semantics via typed quality model.
    return record;
  }
}
