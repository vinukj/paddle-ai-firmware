import 'dart:typed_data';

import '../core/result.dart';
import 'candidate_event_record_v0.dart';

/// Versioned protocol decoder boundary.
///
/// TODO(protocol): implement registry keyed by schema/protocol version.
/// Unsupported versions must return a clear error; preserve raw bytes.
class ProtocolDecodeError {
  const ProtocolDecodeError(this.code, this.message, {this.details});

  final String code;
  final String message;
  final Map<String, Object?>? details;
}

abstract interface class ProtocolDecoder {
  Result<CandidateEventRecordV0Draft, ProtocolDecodeError> decodeCandidateEvent(
    Uint8List bytes,
  );
}

class DraftProtocolDecoder implements ProtocolDecoder {
  const DraftProtocolDecoder();

  @override
  Result<CandidateEventRecordV0Draft, ProtocolDecodeError> decodeCandidateEvent(
    Uint8List bytes,
  ) {
    try {
      return Ok(CandidateEventRecordV0Draft.decode(bytes));
    } on FormatException catch (e) {
      return Err(ProtocolDecodeError('invalid_record', e.message));
    } catch (e) {
      return Err(ProtocolDecodeError('decode_failed', '$e'));
    }
  }
}
