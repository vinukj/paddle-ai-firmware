import 'package:flutter_test/flutter_test.dart';
import 'package:paddle_mobile/protocol/session_file_v0.dart';

import '../helpers/protocol_artifact_loader.dart';

String _uuidBytesToString(List<int> bytes) {
  final hex = bytes.map((b) => b.toRadixString(16).padLeft(2, '0')).join();
  return '${hex.substring(0, 8)}-${hex.substring(8, 12)}-'
      '${hex.substring(12, 16)}-${hex.substring(16, 20)}-'
      '${hex.substring(20, 32)}';
}

void main() {
  group('session-file-v0-example.bin parity (DRAFT/TBD)', () {
    test('parses framed session file into header/events/checkpoint/trailer', () {
      final bytes = ProtocolArtifactLoader.loadSessionFileV0ExampleBin();
      final json = ProtocolArtifactLoader.loadSessionFileV0ExampleJson();
      final framesJson =
          (json['frames'] as List<dynamic>).cast<Map<String, dynamic>>();

      expect(bytes.length, json['total_size_bytes']);

      final parsed = SessionFileV0Draft.parse(
        bytes,
        verifyCrc16Placeholder: true,
      );

      expect(parsed.frames.length, framesJson.length);
      expect(parsed.header, isNotNull);
      expect(parsed.events, hasLength(1));
      expect(parsed.checkpoints, hasLength(1));
      expect(parsed.trailer, isNotNull);

      // Frame 0: SESSION_HEADER
      final headerFrameJson = framesJson[0];
      final headerFrame = parsed.frames[0];
      expect(headerFrameJson['type'], 'SESSION_HEADER');
      expect(headerFrame.frameType, SessionFileV0DraftFrameType.sessionHeader);
      expect(headerFrame.seqOrId, headerFrameJson['seq_or_id']);
      expect(headerFrame.payloadLen, headerFrameJson['payload_size']);
      expect(headerFrame.payloadCrc16PlaceholderValid, isTrue);

      final header = parsed.header!;
      final headerFields = headerFrameJson['fields'] as Map<String, dynamic>;
      expect(header.headerMagic, headerFields['header_magic']);
      expect(header.headerVersion, headerFields['header_version']);
      expect(header.schemaVersion, headerFields['schema_version']);
      expect(header.protocolVersion, headerFields['protocol_version']);
      expect(header.firmwareVersion, headerFields['firmware_version']);
      expect(header.eventCount, headerFields['event_count']);
      expect(header.recordSizeBytes, headerFields['record_size_bytes']);
      expect(header.sessionStatus, headerFields['session_status']);
      expect(
        _uuidBytesToString(header.deviceSessionUuid),
        headerFields['device_session_uuid'],
      );

      // Frame 1: EVENT_RECORD (decoded with existing draft codec)
      final eventFrameJson = framesJson[1];
      final eventFrame = parsed.frames[1];
      expect(eventFrameJson['type'], 'EVENT_RECORD');
      expect(eventFrame.frameType, SessionFileV0DraftFrameType.eventRecord);
      expect(eventFrame.seqOrId, eventFrameJson['seq_or_id']);
      expect(eventFrame.payloadCrc16PlaceholderValid, isTrue);

      final event = parsed.events.single;
      final eventFields = eventFrameJson['fields'] as Map<String, dynamic>;
      expect(event.schemaVersion, eventFields['schema_version']);
      expect(event.eventFlags, eventFields['event_flags']);
      expect(event.eventSequence, eventFields['event_sequence']);
      expect(event.eventStartMs, eventFields['event_start_ms']);
      expect(event.totalDurationMs, eventFields['total_event_duration_ms']);
      expect(
        event.preparationDurationMs,
        eventFields['preparation_duration_ms'],
      );
      expect(
        event.forwardDurationMs,
        eventFields['forward_phase_duration_ms'],
      );
      expect(
        event.followThroughDurationMs,
        eventFields['follow_through_duration_ms'],
      );
      expect(event.peakGyroXyzRaw, eventFields['peak_gyro_xyz_raw']);
      expect(event.peakAccelXyzRaw, eventFields['peak_accel_xyz_raw']);
      expect(event.qualityFlags, eventFields['quality_flags']);

      // Frame 2: CHECKPOINT
      final checkpointFrameJson = framesJson[2];
      final checkpointFrame = parsed.frames[2];
      expect(checkpointFrameJson['type'], 'CHECKPOINT');
      expect(
        checkpointFrame.frameType,
        SessionFileV0DraftFrameType.checkpoint,
      );
      expect(checkpointFrame.seqOrId, checkpointFrameJson['seq_or_id']);
      expect(checkpointFrame.payloadLen, checkpointFrameJson['payload_size']);

      final checkpoint = parsed.checkpoints.single;
      final checkpointFields =
          checkpointFrameJson['fields'] as Map<String, dynamic>;
      expect(
        checkpoint.checkpointVersion,
        checkpointFields['checkpoint_version'],
      );
      expect(checkpoint.flags, checkpointFields['flags']);
      expect(
        checkpoint.committedEventCount,
        checkpointFields['committed_event_count'],
      );
      expect(checkpoint.nextSequence, checkpointFields['next_sequence']);
      expect(
        checkpoint.committedWritePos,
        checkpointFields['committed_write_pos'],
      );
      expect(
        checkpoint.sessionDigestPartial,
        checkpointFields['session_digest_partial'],
      );

      // Frame 3: SESSION_TRAILER
      final trailerFrameJson = framesJson[3];
      final trailerFrame = parsed.frames[3];
      expect(trailerFrameJson['type'], 'SESSION_TRAILER');
      expect(
        trailerFrame.frameType,
        SessionFileV0DraftFrameType.sessionTrailer,
      );
      expect(trailerFrame.seqOrId, trailerFrameJson['seq_or_id']);

      final trailer = parsed.trailer!;
      final trailerFields = trailerFrameJson['fields'] as Map<String, dynamic>;
      expect(trailer.trailerMagic, trailerFields['trailer_magic']);
      expect(trailer.trailerVersion, trailerFields['trailer_version']);
      expect(trailer.schemaVersion, trailerFields['schema_version']);
      expect(trailer.sessionStatus, trailerFields['session_status']);
      expect(
        _uuidBytesToString(trailer.deviceSessionUuid),
        trailerFields['device_session_uuid'],
      );
      expect(trailer.finalEventCount, trailerFields['final_event_count']);
      expect(trailer.firstEventSeq, trailerFields['first_event_seq']);
      expect(trailer.lastEventSeq, trailerFields['last_event_seq']);
      expect(trailer.sessionBytes, trailerFields['session_bytes']);

      // Sanity: header/trailer agree on session identity/count.
      expect(header.deviceSessionUuid, trailer.deviceSessionUuid);
      expect(header.eventCount, trailer.finalEventCount);
    });
  });
}
