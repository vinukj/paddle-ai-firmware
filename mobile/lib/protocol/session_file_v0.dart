import 'dart:typed_data';

import 'candidate_event_record_v0.dart';
import 'protocol_constants.dart';
import 'session_header_v0.dart';

/// DRAFT / TBD / NOT FINAL session-file v0 framing and parsing.
///
/// Promoted from test-only parsing helpers so sync/report/debug paths can
/// inspect framed session artifacts using the same draft codecs as the
/// protocol golden vectors.
///
/// Framing (DRAFT/TBD, see docs/protocol/session-file-v0-golden.md):
///   [u16 frame_type][u16 payload_len][u32 seq_or_id][payload]
///   [u16 payload_crc][u16 frame_crc]
///
/// - payload_crc: placeholder CRC-16/CCITT-FALSE over payload. NOT protocol-final.
/// - frame_crc: placeholder CRC-16/CCITT-FALSE over bytes
///   [0 .. header+payload+payload_crc). NOT protocol-final.
/// - Checkpoint payload layout/semantics are DRAFT/TBD.
class SessionFileV0DraftFrameType {
  const SessionFileV0DraftFrameType._();

  static const int sessionHeader = 0x0001;
  static const int eventRecord = 0x0002;
  static const int checkpoint = 0x0003;
  static const int sessionTrailer = 0x0004;

  static String nameOf(int type) {
    switch (type) {
      case sessionHeader:
        return 'SESSION_HEADER';
      case eventRecord:
        return 'EVENT_RECORD';
      case checkpoint:
        return 'CHECKPOINT';
      case sessionTrailer:
        return 'SESSION_TRAILER';
      default:
        return 'UNKNOWN(0x${type.toRadixString(16)})';
    }
  }
}

/// Draft frame envelope constants. NOT protocol-final.
class SessionFileV0DraftFraming {
  const SessionFileV0DraftFraming._();

  static const int headerSize = 8;
  static const int footerSize = 4; // payload_crc(u16) + frame_crc(u16)
  static const int overhead = headerSize + footerSize;
  static const int frameTypeOffset = 0;
  static const int payloadLenOffset = 2;
  static const int seqOrIdOffset = 4;
}

/// Raw parsed draft session-file frame. NOT protocol-final.
class SessionFileV0DraftFrame {
  const SessionFileV0DraftFrame({
    required this.offset,
    required this.frameType,
    required this.payloadLen,
    required this.seqOrId,
    required this.payload,
    required this.payloadCrc16,
    required this.frameCrc16,
    required this.frameSize,
  });

  final int offset;
  final int frameType;
  final int payloadLen;
  final int seqOrId;
  final Uint8List payload;
  final int payloadCrc16;
  final int frameCrc16;
  final int frameSize;

  String get typeName => SessionFileV0DraftFrameType.nameOf(frameType);

  /// Placeholder payload CRC-16/CCITT-FALSE. NOT protocol-final.
  int get payloadCrc16ComputedPlaceholder => Crc16Placeholder.compute(payload);

  bool get payloadCrc16PlaceholderValid =>
      payloadCrc16 == payloadCrc16ComputedPlaceholder;
}

/// Draft session checkpoint payload (18 bytes). DRAFT/TBD/NOT FINAL.
class SessionCheckpointV0Draft {
  const SessionCheckpointV0Draft({
    required this.checkpointVersion,
    required this.flags,
    required this.committedEventCount,
    required this.nextSequence,
    required this.committedWritePos,
    required this.sessionDigestPartial,
    required this.rawBytes,
  });

  static const int payloadSize = 18;

  final int checkpointVersion; // u8
  final int flags; // u8
  final int committedEventCount; // u32
  final int nextSequence; // u32
  final int committedWritePos; // u32
  final int sessionDigestPartial; // u32, DRAFT/TBD
  final Uint8List rawBytes;

  static SessionCheckpointV0Draft decode(Uint8List bytes) {
    if (bytes.length != payloadSize) {
      throw FormatException(
        'Invalid session checkpoint payload length: ${bytes.length}, '
        'expected $payloadSize',
      );
    }
    final raw = Uint8List.fromList(bytes);
    final bd = ByteData.sublistView(raw);
    const le = Endian.little;
    return SessionCheckpointV0Draft(
      checkpointVersion: bd.getUint8(0),
      flags: bd.getUint8(1),
      committedEventCount: bd.getUint32(2, le),
      nextSequence: bd.getUint32(6, le),
      committedWritePos: bd.getUint32(10, le),
      sessionDigestPartial: bd.getUint32(14, le),
      rawBytes: raw,
    );
  }
}

/// Parsed draft session-file v0 artifact. DRAFT/TBD/NOT FINAL.
///
/// Contains framed payloads decoded with existing draft codecs where known.
/// Unknown frame types are preserved as raw frames for forward inspection.
class SessionFileV0Draft {
  const SessionFileV0Draft({
    required this.frames,
    required this.header,
    required this.events,
    required this.checkpoints,
    required this.trailer,
    required this.rawBytes,
  });

  final List<SessionFileV0DraftFrame> frames;
  final SessionHeaderV0Draft? header;
  final List<CandidateEventRecordV0Draft> events;
  final List<SessionCheckpointV0Draft> checkpoints;
  final SessionTrailerV0Draft? trailer;
  final Uint8List rawBytes;

  /// Parses draft framed session-file bytes.
  ///
  /// DRAFT/TBD: frame layout and CRC coverage are placeholders. When
  /// [verifyCrc16Placeholder] is true, payload/frame CRC mismatches throw a
  /// [FormatException]. Payload decoders also verify placeholder CRCs when
  /// supported.
  static SessionFileV0Draft parse(
    Uint8List bytes, {
    bool verifyCrc16Placeholder = false,
  }) {
    final raw = Uint8List.fromList(bytes);
    final frames = parseFrames(raw, verifyCrc16Placeholder: verifyCrc16Placeholder);

    SessionHeaderV0Draft? header;
    final events = <CandidateEventRecordV0Draft>[];
    final checkpoints = <SessionCheckpointV0Draft>[];
    SessionTrailerV0Draft? trailer;

    for (final frame in frames) {
      switch (frame.frameType) {
        case SessionFileV0DraftFrameType.sessionHeader:
          header = SessionHeaderV0Draft.decode(
            frame.payload,
            verifyCrc16Placeholder: verifyCrc16Placeholder,
          );
          break;
        case SessionFileV0DraftFrameType.eventRecord:
          events.add(
            CandidateEventRecordV0Draft.decode(
              frame.payload,
              verifyCrc16Placeholder: verifyCrc16Placeholder,
            ),
          );
          break;
        case SessionFileV0DraftFrameType.checkpoint:
          checkpoints.add(SessionCheckpointV0Draft.decode(frame.payload));
          break;
        case SessionFileV0DraftFrameType.sessionTrailer:
          trailer = SessionTrailerV0Draft.decode(
            frame.payload,
            verifyCrc16Placeholder: verifyCrc16Placeholder,
          );
          break;
        default:
          // Unknown frame types are preserved in [frames] for forward inspection.
          break;
      }
    }

    return SessionFileV0Draft(
      frames: List<SessionFileV0DraftFrame>.unmodifiable(frames),
      header: header,
      events: List<CandidateEventRecordV0Draft>.unmodifiable(events),
      checkpoints: List<SessionCheckpointV0Draft>.unmodifiable(checkpoints),
      trailer: trailer,
      rawBytes: raw,
    );
  }

  /// Parses draft frame envelopes without decoding known payload types.
  ///
  /// DRAFT/TBD: placeholder CRC-16/CCITT-FALSE checks only when enabled.
  static List<SessionFileV0DraftFrame> parseFrames(
    Uint8List bytes, {
    bool verifyCrc16Placeholder = false,
  }) {
    final frames = <SessionFileV0DraftFrame>[];
    var offset = 0;
    while (offset < bytes.length) {
      if (offset + SessionFileV0DraftFraming.headerSize > bytes.length) {
        throw FormatException(
          'Truncated session-file frame header at offset $offset '
          '(need ${SessionFileV0DraftFraming.headerSize} bytes, '
          'have ${bytes.length - offset})',
        );
      }

      final headerBd = ByteData.sublistView(
        bytes,
        offset,
        offset + SessionFileV0DraftFraming.headerSize,
      );
      const le = Endian.little;
      final frameType = headerBd.getUint16(
        SessionFileV0DraftFraming.frameTypeOffset,
        le,
      );
      final payloadLen = headerBd.getUint16(
        SessionFileV0DraftFraming.payloadLenOffset,
        le,
      );
      final seqOrId = headerBd.getUint32(
        SessionFileV0DraftFraming.seqOrIdOffset,
        le,
      );
      final frameSize = SessionFileV0DraftFraming.overhead + payloadLen;
      if (offset + frameSize > bytes.length) {
        throw FormatException(
          'Truncated session-file frame at offset $offset: '
          'frameSize=$frameSize, available=${bytes.length - offset}',
        );
      }

      final payloadStart = offset + SessionFileV0DraftFraming.headerSize;
      final payloadEnd = payloadStart + payloadLen;
      final payload = Uint8List.fromList(bytes.sublist(payloadStart, payloadEnd));

      final footerBd = ByteData.sublistView(bytes, payloadEnd, payloadEnd + 4);
      final payloadCrc = footerBd.getUint16(0, le);
      final frameCrc = footerBd.getUint16(2, le);

      if (verifyCrc16Placeholder) {
        final computedPayloadCrc = Crc16Placeholder.compute(payload);
        if (payloadCrc != computedPayloadCrc) {
          throw FormatException(
            'Session-file payload CRC16 placeholder mismatch at offset $offset: '
            'stored=0x${payloadCrc.toRadixString(16)} '
            'computed=0x${computedPayloadCrc.toRadixString(16)}. '
            'NOTE: CRC params are draft placeholders, not protocol-final.',
          );
        }
        // Frame CRC covers bytes [0 .. header+payload+payload_crc).
        final computedFrameCrc = Crc16Placeholder.compute(
          bytes,
          start: offset,
          end: payloadEnd + 2,
        );
        if (frameCrc != computedFrameCrc) {
          throw FormatException(
            'Session-file frame CRC16 placeholder mismatch at offset $offset: '
            'stored=0x${frameCrc.toRadixString(16)} '
            'computed=0x${computedFrameCrc.toRadixString(16)}. '
            'NOTE: CRC params are draft placeholders, not protocol-final.',
          );
        }
      }

      frames.add(
        SessionFileV0DraftFrame(
          offset: offset,
          frameType: frameType,
          payloadLen: payloadLen,
          seqOrId: seqOrId,
          payload: payload,
          payloadCrc16: payloadCrc,
          frameCrc16: frameCrc,
          frameSize: frameSize,
        ),
      );
      offset += frameSize;
    }
    return List<SessionFileV0DraftFrame>.unmodifiable(frames);
  }
}
