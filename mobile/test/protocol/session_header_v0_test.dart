import 'dart:typed_data';

import 'package:flutter_test/flutter_test.dart';
import 'package:paddle_mobile/protocol/protocol_constants.dart';
import 'package:paddle_mobile/protocol/session_header_v0.dart';

import '../helpers/protocol_artifact_loader.dart';

void main() {
  group('SessionHeaderV0Draft', () {
    test('decodes draft golden session header with expected fields', () {
      final bytes = ProtocolArtifactLoader.loadSessionHeaderV0ExampleBin();
      final json = ProtocolArtifactLoader.loadSessionHeaderV0ExampleJson();
      final fields = json['fields'] as Map<String, Object?>;

      expect(bytes.length, SessionHeaderV0DraftLayout.size);

      final header = SessionHeaderV0Draft.decode(bytes, verifyCrc16Placeholder: true);

      expect(header.headerMagic, fields['header_magic']);
      expect(header.headerVersion, fields['header_version']);
      expect(header.schemaVersion, fields['schema_version']);
      expect(header.protocolVersion, fields['protocol_version']);
      expect(header.firmwareVersion, fields['firmware_version']);
      expect(header.featureAlgoVersion, fields['feature_algo_version']);
      expect(header.sensorProfileId, fields['sensor_profile_id']);
      expect(header.imuAccelRangeG, fields['imu_accel_range_g']);
      expect(header.imuGyroRangeDps, fields['imu_gyro_range_dps']);
      expect(header.imuOdrHz, fields['imu_odr_hz']);
      expect(header.accelScaleQ16, fields['accel_scale_q16']);
      expect(header.gyroScaleQ16, fields['gyro_scale_q16']);
      expect(header.accelRmsScaleQ16, fields['accel_rms_scale_q16']);
      expect(header.gyroRmsScaleQ16, fields['gyro_rms_scale_q16']);
      expect(header.jerkScaleQ16, fields['jerk_scale_q16']);
      expect(header.attitudeDeltaScaleQ16, fields['attitude_delta_scale_q16']);
      expect(header.audioEnvScaleQ8, fields['audio_env_scale_q8']);
      expect(header.audioTransientScaleQ8, fields['audio_transient_scale_q8']);
      expect(header.audioRingdownScaleQ8, fields['audio_ringdown_scale_q8']);
      expect(header.audioNoiseScaleQ8, fields['audio_noise_scale_q8']);
      expect(header.axisMapId, fields['axis_map_id']);
      expect(header.calibrationId, fields['calibration_id']);
      expect(header.sportSelected, fields['sport_selected']);
      expect(header.sessionStartUnixMs, fields['session_start_unix_ms']);
      expect(_uuidBytesToString(header.deviceSessionUuid), fields['device_session_uuid']);
      expect(header.eventCount, fields['event_count']);
      expect(header.recordSizeBytes, fields['record_size_bytes']);
      expect(header.supportedFlagsMask, fields['supported_flags_mask']);
      expect(header.sessionStatus, fields['session_status']);
      expect(header.headerCrc16, fields['header_crc16']);
      expect(header.reserved0, [0, 0, 0]);
      expect(header.reserved1, [0, 0, 0]);
      expect(header.reserved2, [0, 0]);
      // DRAFT placeholder CRC only - NOT protocol-final.
      expect(header.crc16PlaceholderValid, isTrue);
    });

    test('encodes draft golden session header to identical bytes', () {
      final bytes = ProtocolArtifactLoader.loadSessionHeaderV0ExampleBin();
      final header = SessionHeaderV0Draft.decode(bytes);
      expect(header.encode(), bytes);
    });

    test('encode/decode round-trip preserves fields and placeholder CRC', () {
      final original = SessionHeaderV0Draft.decode(
        ProtocolArtifactLoader.loadSessionHeaderV0ExampleBin(),
      );
      final encoded = original.encode();
      final decoded = SessionHeaderV0Draft.decode(encoded, verifyCrc16Placeholder: true);
      expect(decoded.headerMagic, original.headerMagic);
      expect(decoded.firmwareVersion, original.firmwareVersion);
      expect(decoded.deviceSessionUuid, original.deviceSessionUuid);
      expect(decoded.sessionStartUnixMs, original.sessionStartUnixMs);
      expect(decoded.eventCount, original.eventCount);
      expect(decoded.headerCrc16, original.headerCrc16);
      expect(decoded.crc16PlaceholderValid, isTrue);
    });

    test('placeholder CRC verification fails on corrupted byte (draft params)', () {
      final bytes = Uint8List.fromList(ProtocolArtifactLoader.loadSessionHeaderV0ExampleBin());
      bytes[8] ^= 0x01;
      expect(
        () => SessionHeaderV0Draft.decode(bytes, verifyCrc16Placeholder: true),
        throwsA(isA<FormatException>()),
      );
    });

    test('rejects invalid header length', () {
      expect(
        () => SessionHeaderV0Draft.decode(Uint8List(SessionHeaderV0DraftLayout.size - 1)),
        throwsA(isA<FormatException>()),
      );
    });
  });
}

String _uuidBytesToString(Uint8List bytes) {
  final hex = bytes.map((b) => b.toRadixString(16).padLeft(2, '0')).join();
  return '${hex.substring(0, 8)}-${hex.substring(8, 12)}-${hex.substring(12, 16)}-${hex.substring(16, 20)}-${hex.substring(20, 32)}';
}
