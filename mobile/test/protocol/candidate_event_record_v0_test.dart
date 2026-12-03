import 'dart:io';
import 'dart:typed_data';

import 'package:flutter_test/flutter_test.dart';
import 'package:paddle_mobile/protocol/candidate_event_record_v0.dart';
import 'package:paddle_mobile/protocol/protocol_constants.dart';

Uint8List _hexToBytes(String hex) {
  final clean = hex.replaceAll(RegExp(r'\s+'), '');
  final out = Uint8List(clean.length ~/ 2);
  for (var i = 0; i < out.length; i++) {
    out[i] = int.parse(clean.substring(i * 2, i * 2 + 2), radix: 16);
  }
  return out;
}

// DRAFT golden vector - NOT protocol-final. CRC uses placeholder params.
// Source: protocol/golden/candidate-event-v0-example.{json,bin}
const String _goldenHex =
    '00000100000039300000a40178008c00a000e80338ff2c01a00f6400'
    'e0fc2c0178005a008403c8002c01c2010a00fbff1400000000000080'
    '0000000000004b99';

void main() {
  test('decodes draft v0 candidate event fixed fields', () {
    final bytes = Uint8List(ProtocolV0Draft.candidateEventRecordBytes);
    final bd = ByteData.sublistView(bytes);
    const le = Endian.little;

    bd.setUint8(0, 1); // schema version
    bd.setUint8(1, 0x2A); // event flags
    bd.setUint32(2, 42, le); // event seq
    bd.setUint32(6, 123456, le); // start ms
    bd.setUint16(10, 900, le); // total duration
    bd.setUint16(60, 0x0003, le); // quality flags
    bd.setUint16(62, 0xBEEF, le); // crc placeholder value

    final record = CandidateEventRecordV0Draft.decode(bytes);

    expect(record.schemaVersion, 1);
    expect(record.eventFlags, 0x2A);
    expect(record.eventSequence, 42);
    expect(record.eventStartMs, 123456);
    expect(record.totalDurationMs, 900);
    expect(record.qualityFlags, 0x0003);
    expect(record.crc16, 0xBEEF);
  });

  test('rejects invalid record length', () {
    expect(
      () => CandidateEventRecordV0Draft.decode(Uint8List(63)),
      throwsA(isA<FormatException>()),
    );
  });

  test('decodes draft golden candidate event with all fields', () {
    final bytes = _hexToBytes(_goldenHex);
    expect(bytes.length, ProtocolV0Draft.candidateEventRecordBytes);

    final record = CandidateEventRecordV0Draft.decode(bytes);

    expect(record.schemaVersion, 0);
    expect(record.eventFlags, 0);
    expect(record.eventSequence, 1);
    expect(record.eventStartMs, 12345);
    expect(record.totalDurationMs, 420);
    expect(record.preparationDurationMs, 120);
    expect(record.forwardDurationMs, 140);
    expect(record.followThroughDurationMs, 160);
    expect(record.peakGyroXyzRaw, [1000, -200, 300]);
    expect(record.peakAccelXyzRaw, [4000, 100, -800]);
    expect(record.gyroRmsXyzRaw, [300, 120, 90]);
    expect(record.accelRmsXyzRaw, [900, 200, 300]);
    expect(record.peakJerkProxyRaw, 450);
    expect(record.attitudeDeltaXyzRaw, [10, -5, 20]);
    expect(record.audioEnvelopePeakRaw, 0);
    expect(record.audioTransientBandEnergyRaw, 0);
    expect(record.audioImuTransientOffsetMs, -32768); // sentinel candidate, TBD
    expect(record.postTransientRingdownRaw, 0);
    expect(record.preEventNoiseEnergyRaw, 0);
    expect(record.qualityFlags, 0);
    expect(record.crc16, 0x994B);
    // Placeholder CRC only - NOT protocol-final.
    expect(record.crc16PlaceholderValid, isTrue);
  });

  test('encodes draft golden candidate event to identical bytes', () {
    final expected = _hexToBytes(_goldenHex);
    final record = CandidateEventRecordV0Draft.decode(expected);

    final encoded = record.encode();
    expect(encoded, expected);
  });

  test('encode/decode round-trip preserves all fields and placeholder CRC', () {
    final original = CandidateEventRecordV0Draft(
      schemaVersion: 0,
      eventFlags: 0x03,
      eventSequence: 0xDEADBEEF,
      eventStartMs: 1000,
      totalDurationMs: 500,
      preparationDurationMs: 100,
      forwardDurationMs: 200,
      followThroughDurationMs: 200,
      peakGyroXyzRaw: const [-32768, 0, 32767],
      peakAccelXyzRaw: const [-1, 2, -3],
      gyroRmsXyzRaw: const [0, 65535, 1234],
      accelRmsXyzRaw: const [10, 20, 30],
      peakJerkProxyRaw: 999,
      attitudeDeltaXyzRaw: const [1, -2, 3],
      audioEnvelopePeakRaw: 55,
      audioTransientBandEnergyRaw: 66,
      audioImuTransientOffsetMs: -32768,
      postTransientRingdownRaw: 77,
      preEventNoiseEnergyRaw: 88,
      qualityFlags: 0xFFFF,
      crc16: 0, // ignored by encode; placeholder computed
      rawBytes: Uint8List(ProtocolV0Draft.candidateEventRecordBytes),
    );

    final encoded = original.encode();
    expect(encoded.length, 64);

    final decoded = CandidateEventRecordV0Draft.decode(
      encoded,
      verifyCrc16Placeholder: true,
    );
    expect(decoded.schemaVersion, original.schemaVersion);
    expect(decoded.eventFlags, original.eventFlags);
    expect(decoded.eventSequence, original.eventSequence);
    expect(decoded.eventStartMs, original.eventStartMs);
    expect(decoded.totalDurationMs, original.totalDurationMs);
    expect(decoded.preparationDurationMs, original.preparationDurationMs);
    expect(decoded.forwardDurationMs, original.forwardDurationMs);
    expect(decoded.followThroughDurationMs, original.followThroughDurationMs);
    expect(decoded.peakGyroXyzRaw, original.peakGyroXyzRaw);
    expect(decoded.peakAccelXyzRaw, original.peakAccelXyzRaw);
    expect(decoded.gyroRmsXyzRaw, original.gyroRmsXyzRaw);
    expect(decoded.accelRmsXyzRaw, original.accelRmsXyzRaw);
    expect(decoded.peakJerkProxyRaw, original.peakJerkProxyRaw);
    expect(decoded.attitudeDeltaXyzRaw, original.attitudeDeltaXyzRaw);
    expect(decoded.audioEnvelopePeakRaw, original.audioEnvelopePeakRaw);
    expect(decoded.audioTransientBandEnergyRaw, original.audioTransientBandEnergyRaw);
    expect(decoded.audioImuTransientOffsetMs, original.audioImuTransientOffsetMs);
    expect(decoded.postTransientRingdownRaw, original.postTransientRingdownRaw);
    expect(decoded.preEventNoiseEnergyRaw, original.preEventNoiseEnergyRaw);
    expect(decoded.qualityFlags, original.qualityFlags);
    expect(decoded.crc16PlaceholderValid, isTrue);
  });

  test('placeholder CRC verification fails on corrupted byte (draft params)', () {
    final bytes = _hexToBytes(_goldenHex);
    bytes[10] ^= 0x01; // corrupt total duration
    expect(
      () => CandidateEventRecordV0Draft.decode(bytes, verifyCrc16Placeholder: true),
      throwsA(isA<FormatException>()),
    );
  });

  test('golden .bin file matches embedded draft vector when present', () {
    // Test runs from mobile/ package dir in normal flutter test; golden is at
    // ../protocol/golden/candidate-event-v0-example.bin.
    final file = File('../protocol/golden/candidate-event-v0-example.bin');
    if (!file.existsSync()) {
      // Keep test suite portable when run from unexpected working dirs.
      return;
    }
    final bytes = file.readAsBytesSync();
    expect(bytes, _hexToBytes(_goldenHex));
    final record = CandidateEventRecordV0Draft.decode(Uint8List.fromList(bytes));
    expect(record.crc16PlaceholderValid, isTrue);
  });
}
