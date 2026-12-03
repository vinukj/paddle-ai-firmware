import 'dart:typed_data';

import 'package:flutter_test/flutter_test.dart';
import 'package:paddle_mobile/protocol/protocol_constants.dart';
import 'package:paddle_mobile/protocol/session_header_v0.dart';

import '../helpers/protocol_artifact_loader.dart';

void main() {
  group('SessionTrailerV0Draft', () {
    test('decodes draft golden session trailer with expected fields', () {
      final bytes = ProtocolArtifactLoader.loadSessionTrailerV0ExampleBin();
      final json = ProtocolArtifactLoader.loadSessionTrailerV0ExampleJson();
      final fields = json['fields'] as Map<String, Object?>;

      expect(bytes.length, SessionTrailerV0DraftLayout.size);

      final trailer = SessionTrailerV0Draft.decode(bytes, verifyCrc16Placeholder: true);

      expect(trailer.trailerMagic, fields['trailer_magic']);
      expect(trailer.trailerVersion, fields['trailer_version']);
      expect(trailer.schemaVersion, fields['schema_version']);
      expect(trailer.sessionStatus, fields['session_status']);
      expect(_uuidBytesToString(trailer.deviceSessionUuid), fields['device_session_uuid']);
      expect(trailer.finalEventCount, fields['final_event_count']);
      expect(trailer.firstEventSeq, fields['first_event_seq']);
      expect(trailer.lastEventSeq, fields['last_event_seq']);
      expect(trailer.sessionBytes, fields['session_bytes']);
      expect(trailer.sessionCrc32Placeholder, fields['session_crc32_placeholder']);
      expect(trailer.checkpointIndex, fields['checkpoint_index']);
      expect(trailer.checkpointOffset, fields['checkpoint_offset']);
      expect(trailer.flags, fields['flags']);
      expect(trailer.trailerCrc16, fields['trailer_crc16']);
      expect(trailer.reserved0, [0, 0]);
      expect(trailer.reserved1, [0, 0, 0, 0]);
      expect(trailer.reserved2, [0, 0]);
      // DRAFT placeholder CRC only - NOT protocol-final.
      expect(trailer.crc16PlaceholderValid, isTrue);
      expect(trailer.sessionDigestComputedPlaceholder, fields['session_crc32_placeholder']);
    });

    test('encodes draft golden session trailer to identical bytes', () {
      final bytes = ProtocolArtifactLoader.loadSessionTrailerV0ExampleBin();
      final trailer = SessionTrailerV0Draft.decode(bytes);
      expect(trailer.encode(), bytes);
    });

    test('encode/decode round-trip preserves fields and placeholder CRC', () {
      final original = SessionTrailerV0Draft.decode(
        ProtocolArtifactLoader.loadSessionTrailerV0ExampleBin(),
      );
      final encoded = original.encode();
      final decoded = SessionTrailerV0Draft.decode(encoded, verifyCrc16Placeholder: true);
      expect(decoded.trailerMagic, original.trailerMagic);
      expect(decoded.deviceSessionUuid, original.deviceSessionUuid);
      expect(decoded.finalEventCount, original.finalEventCount);
      expect(decoded.sessionCrc32Placeholder, original.sessionCrc32Placeholder);
      expect(decoded.trailerCrc16, original.trailerCrc16);
      expect(decoded.crc16PlaceholderValid, isTrue);
    });

    test('placeholder CRC verification fails on corrupted byte (draft params)', () {
      final bytes = Uint8List.fromList(ProtocolArtifactLoader.loadSessionTrailerV0ExampleBin());
      bytes[24] ^= 0x01; // corrupt final_event_count area affecting CRC
      expect(
        () => SessionTrailerV0Draft.decode(bytes, verifyCrc16Placeholder: true),
        throwsA(isA<FormatException>()),
      );
    });

    test('rejects invalid trailer length', () {
      expect(
        () => SessionTrailerV0Draft.decode(Uint8List(SessionTrailerV0DraftLayout.size - 1)),
        throwsA(isA<FormatException>()),
      );
    });
  });
}

String _uuidBytesToString(Uint8List bytes) {
  final hex = bytes.map((b) => b.toRadixString(16).padLeft(2, '0')).join();
  return '${hex.substring(0, 8)}-${hex.substring(8, 12)}-${hex.substring(12, 16)}-${hex.substring(16, 20)}-${hex.substring(20, 32)}';
}
