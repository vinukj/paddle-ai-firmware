import 'dart:typed_data';

import 'package:flutter_test/flutter_test.dart';
import 'package:paddle_mobile/protocol/candidate_event_record_v0.dart';
import 'package:paddle_mobile/protocol/session_header_v0.dart';

import '../helpers/protocol_artifact_loader.dart';

// Frame types from generate_v0_session_file.py (DRAFT/TBD, NOT protocol-final).
const int _kFrameHeader = 0x0001;
const int _kFrameEvent = 0x0002;
const int _kFrameCheckpoint = 0x0003;
const int _kFrameTrailer = 0x0004;

class _Frame {
  const _Frame({
    required this.frameType,
    required this.payloadLen,
    required this.seqOrId,
    required this.payload,
    required this.payloadCrc,
    required this.frameCrc,
  });

  final int frameType;
  final int payloadLen;
  final int seqOrId;
  final Uint8List payload;
  final int payloadCrc;
  final int frameCrc;
}

List<_Frame> _parseFrames(Uint8List bytes) {
  final frames = <_Frame>[];
  var offset = 0;
  while (offset < bytes.length) {
    if (offset + 8 > bytes.length) {
      throw FormatException('Frame header truncated at offset $offset');
    }
    final bd = ByteData.sublistView(bytes, offset, offset + 8);
    const le = Endian.little;
    final frameType = bd.getUint16(0, le);
    final payloadLen = bd.getUint16(2, le);
    final seqOrId = bd.getUint32(4, le);
    final frameSize = 8 + payloadLen + 4; // header + payload + payload_crc + frame_crc
    if (offset + frameSize > bytes.length) {
      throw FormatException('Frame truncated at offset $offset');
    }
    final payload = Uint8List.fromList(
      bytes.sublist(offset + 8, offset + 8 + payloadLen),
    );
    final footerBd = ByteData.sublistView(
      bytes,
      offset + 8 + payloadLen,
      offset + frameSize,
    );
    frames.add(_Frame(
      frameType: frameType,
      payloadLen: payloadLen,
      seqOrId: seqOrId,
      payload: payload,
      payloadCrc: footerBd.getUint16(0, le),
      frameCrc: footerBd.getUint16(2, le),
    ));
    offset += frameSize;
  }
  return frames;
}

Map<String, int> _parseCheckpointPayload(Uint8List payload) {
  if (payload.length != 18) {
    throw FormatException('Checkpoint payload length ${payload.length} != 18');
  }
  final bd = ByteData.sublistView(payload);
  const le = Endian.little;
  return <String, int>{
    'checkpoint_version': bd.getUint8(0),
    'flags': bd.getUint8(1),
    'committed_event_count': bd.getUint32(2, le),
    'next_sequence': bd.getUint32(6, le),
    'committed_write_pos': bd.getUint32(10, le),
    'session_digest_partial': bd.getUint32(14, le),
  };
}

String _uuidBytesToString(Uint8List bytes) {
  final hex = bytes.map((b) => b.toRadixString(16).padLeft(2, '0')).join();
  return '${hex.substring(0, 8)}-${hex.substring(8, 12)}-'
      '${hex.substring(12, 16)}-${hex.substring(16, 20)}-'
      '${hex.substring(20, 32)}';
}

void main() {
  group('session-file-v0-example.bin parity (DRAFT/TBD)', () {
    test('parses into header/events/checkpoint/trailer using existing draft codecs', () {
      final bytes = ProtocolArtifactLoader.loadSessionFileV0ExampleBin();
      final json = ProtocolArtifactLoader.loadSessionFileV0ExampleJson();
      final framesJson = (json['frames'] as List<dynamic>).cast<Map<String, dynamic>>();

      expect(bytes.length, json['total_size_bytes']);

      final frames = _parseFrames(bytes);
      expect(frames.length, framesJson.length);

      // Frame 0: SESSION_HEADER
      final headerFrameJson = framesJson[0];
      expect(headerFrameJson['type'], 'SESSION_HEADER');
      final headerFrame = frames[0];
      expect(headerFrame.frameType, _kFrameHeader);
      expect(headerFrame.seqOrId, headerFrameJson['seq_or_id']);
      expect(headerFrame.payloadLen, headerFrameJson['payload_size']);

      final header = SessionHeaderV0Draft.decode(
        headerFrame.payload,
        verifyCrc16Placeholder: true,
      );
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
      expect(eventFrameJson['type'], 'EVENT_RECORD');
      final eventFrame = frames[1];
      expect(eventFrame.frameType, _kFrameEvent);
      expect(eventFrame.seqOrId, eventFrameJson['seq_or_id']);

      final event = CandidateEventRecordV0Draft.decode(
        eventFrame.payload,
        verifyCrc16Placeholder: true,
      );
      final eventFields = eventFrameJson['fields'] as Map<String, dynamic>;
      expect(event.schemaVersion, eventFields['schema_version']);
      expect(event.eventFlags, eventFields['event_flags']);
      expect(event.eventSequence, eventFields['event_sequence']);
      expect(event.eventStartMs, eventFields['event_start_ms']);
      expect(event.totalDurationMs, eventFields['total_event_duration_ms']);
      expect(event.preparationDurationMs, eventFields['preparation_duration_ms']);
      expect(event.forwardDurationMs, eventFields['forward_phase_duration_ms']);
      expect(event.followThroughDurationMs, eventFields['follow_through_duration_ms']);
      expect(event.peakGyroXyzRaw, eventFields['peak_gyro_xyz_raw']);
      expect(event.peakAccelXyzRaw, eventFields['peak_accel_xyz_raw']);
      expect(event.qualityFlags, eventFields['quality_flags']);

      // Frame 2: CHECKPOINT
      final checkpointFrameJson = framesJson[2];
      expect(checkpointFrameJson['type'], 'CHECKPOINT');
      final checkpointFrame = frames[2];
      expect(checkpointFrame.frameType, _kFrameCheckpoint);
      expect(checkpointFrame.seqOrId, checkpointFrameJson['seq_or_id']);
      expect(checkpointFrame.payloadLen, checkpointFrameJson['payload_size']);

      final checkpoint = _parseCheckpointPayload(checkpointFrame.payload);
      final checkpointFields = checkpointFrameJson['fields'] as Map<String, dynamic>;
      expect(checkpoint['checkpoint_version'], checkpointFields['checkpoint_version']);
      expect(checkpoint['flags'], checkpointFields['flags']);
      expect(checkpoint['committed_event_count'], checkpointFields['committed_event_count']);
      expect(checkpoint['next_sequence'], checkpointFields['next_sequence']);
      expect(checkpoint['committed_write_pos'], checkpointFields['committed_write_pos']);
      expect(checkpoint['session_digest_partial'], checkpointFields['session_digest_partial']);

      // Frame 3: SESSION_TRAILER
      final trailerFrameJson = framesJson[3];
      expect(trailerFrameJson['type'], 'SESSION_TRAILER');
      final trailerFrame = frames[3];
      expect(trailerFrame.frameType, _kFrameTrailer);
      expect(trailerFrame.seqOrId, trailerFrameJson['seq_or_id']);

      final trailer = SessionTrailerV0Draft.decode(
        trailerFrame.payload,
        verifyCrc16Placeholder: true,
      );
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
