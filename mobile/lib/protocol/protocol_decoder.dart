import 'dart:typed_data';

import '../core/result.dart';
import 'candidate_event_record_v0.dart';
import 'protocol_constants.dart';

/// Versioned protocol decoder boundary.
///
/// Registry is keyed by schema/protocol version. Unsupported versions must
/// return a clear error and preserve raw bytes for future migration.
class ProtocolDecodeError {
  const ProtocolDecodeError(
    this.code,
    this.message, {
    this.details,
    this.rawBytes,
  });

  final String code;
  final String message;
  final Map<String, Object?>? details;

  /// Original bytes preserved for migration/debugging when decoding fails.
  final Uint8List? rawBytes;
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
      return Err(
        ProtocolDecodeError(
          'invalid_record',
          e.message,
          rawBytes: Uint8List.fromList(bytes),
        ),
      );
    } catch (e) {
      return Err(
        ProtocolDecodeError(
          'decode_failed',
          '$e',
          rawBytes: Uint8List.fromList(bytes),
        ),
      );
    }
  }
}

/// Skeleton registry for schema/protocol-versioned decoders.
///
/// TODO(protocol): key by (protocolVersion, schemaVersion) once header/session
/// negotiation is frozen; add migration hooks and raw-byte retention policy.
class ProtocolDecoderRegistry {
  ProtocolDecoderRegistry({Map<int, ProtocolDecoder>? schemaDecoders}) {
    if (schemaDecoders != null) {
      _schemaDecoders.addAll(schemaDecoders);
    }
  }

  final Map<int, ProtocolDecoder> _schemaDecoders = <int, ProtocolDecoder>{};

  void registerSchemaDecoder(int schemaVersion, ProtocolDecoder decoder) {
    _schemaDecoders[schemaVersion] = decoder;
  }

  ProtocolDecoder? decoderForSchemaVersion(int schemaVersion) {
    return _schemaDecoders[schemaVersion];
  }

  bool supportsSchemaVersion(int schemaVersion) {
    return _schemaDecoders.containsKey(schemaVersion);
  }

  /// Decodes a candidate event by peeking schema version at byte 0.
  ///
  /// Returns a clear error and preserves raw bytes for unsupported/invalid
  /// versions so callers can retain them for future migration.
  Result<CandidateEventRecordV0Draft, ProtocolDecodeError> decodeCandidateEvent(
    Uint8List bytes,
  ) {
    if (bytes.isEmpty) {
      return Err(
        ProtocolDecodeError(
          'invalid_record',
          'Candidate event bytes are empty',
          rawBytes: Uint8List.fromList(bytes),
        ),
      );
    }

    final schemaVersion = bytes[ProtocolV0Draft.schemaVersionOffset];
    final decoder = _schemaDecoders[schemaVersion];
    if (decoder == null) {
      return Err(
        ProtocolDecodeError(
          'unsupported_schema_version',
          'Unsupported candidate event schema version: $schemaVersion',
          details: <String, Object?>{
            'schemaVersion': schemaVersion,
            'supportedSchemaVersions': _schemaDecoders.keys.toList()..sort(),
          },
          rawBytes: Uint8List.fromList(bytes),
        ),
      );
    }
    return decoder.decodeCandidateEvent(bytes);
  }
}

/// Default draft registry with the v0 draft decoder registered.
ProtocolDecoderRegistry createDraftProtocolDecoderRegistry() {
  return ProtocolDecoderRegistry(
    schemaDecoders: <int, ProtocolDecoder>{
      ProtocolV0Draft.schemaVersion: const DraftProtocolDecoder(),
    },
  );
}
