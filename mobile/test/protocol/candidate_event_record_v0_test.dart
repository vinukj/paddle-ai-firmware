import 'dart:typed_data';

import 'package:flutter_test/flutter_test.dart';
import 'package:paddle_mobile/protocol/candidate_event_record_v0.dart';
import 'package:paddle_mobile/protocol/protocol_constants.dart';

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
}
