/// Draft BLE GATT client boundary and command shapes (§6).
///
/// This file documents the GATT-shaped operations a real BLE plugin
/// implementation must satisfy. No BLE package is imported; real radio I/O
/// comes after physical-device spike.
///
/// Grounded in docs/paddle.md §6:
/// - Device information: hardware/firmware/protocol/schema versions, battery, capabilities.
/// - Session index: session ID, start/end status, record count, byte length,
///   completion/overflow flags, content digest.
/// - Transfer control: request session/range, chunk size, resume cursor,
///   pause/cancel, phone-commit acknowledgement.
/// - Data characteristic(s): chunked immutable session bytes or explicit records,
///   with session ID, chunk index/offset, payload length and per-chunk CRC.
/// - Status/errors: busy, unsupported version, out-of-range cursor, CRC failure,
///   storage read failure, low battery, session incomplete.
library;

import 'dart:typed_data';

/// Draft GATT service/characteristic identifiers.
///
/// TODO(protocol): freeze UUIDs in protocol version document before
/// implementation. Values below are placeholders/documentation anchors only.
class BleGattUuids {
  BleGattUuids._();

  /// Custom Paddle sync service (placeholder UUID).
  static const String syncService = '00000000-0000-0000-0000-000000000000'; // TODO: assign

  /// Device info/capabilities characteristic (read).
  static const String deviceInfoCharacteristic = 'paddle-sync/device-info'; // TODO: UUID

  /// Session index characteristic (read/notify).
  static const String sessionIndexCharacteristic = 'paddle-sync/session-index'; // TODO: UUID

  /// Transfer control characteristic (write/notify): request range/resume/pause/cancel/ack/delete.
  static const String transferControlCharacteristic =
      'paddle-sync/transfer-control'; // TODO: UUID

  /// Data characteristic (read/notify): chunked session bytes with metadata + CRC.
  static const String dataCharacteristic = 'paddle-sync/data'; // TODO: UUID

  /// Status/error characteristic (read/notify).
  static const String statusCharacteristic = 'paddle-sync/status'; // TODO: UUID
}

/// Transfer-control command opcodes (draft, §6).
///
/// TODO(protocol): freeze opcodes and wire encoding.
enum BleGattTransferOp {
  /// Request session/range transfer; includes resume cursor/chunk size.
  requestRange,

  /// Resume from first missing chunk/record (idempotent).
  resume,

  /// Pause transfer (best-effort).
  pause,

  /// Cancel transfer.
  cancel,

  /// Phone-commit acknowledgement after durable local commit+verify.
  commitAck,

  /// Request deletion of device-side session copy (caller must enforce policy).
  deleteSession,
}

/// Draft GATT status/error codes (§6).
enum BleGattStatusCode {
  ok,
  busy,
  unsupportedVersion,
  outOfRangeCursor,
  crcFailure,
  storageReadFailure,
  lowBattery,
  sessionIncomplete,
  unknown,
}

/// A draft transfer-control command mapped to the GATT transfer control characteristic.
///
/// Wire encoding is NOT frozen. This shape documents the required fields from §6.
class BleGattTransferCommand {
  const BleGattTransferCommand({
    required this.op,
    required this.deviceId,
    required this.sessionId,
    this.chunkIndex,
    this.offsetBytes,
    this.lengthBytes,
    this.chunkSizeHint,
    this.resumeCursor,
  });

  final BleGattTransferOp op;
  final String deviceId;
  final String sessionId;

  /// Requested chunk index (requestRange/fetch).
  final int? chunkIndex;

  /// Requested byte offset (requestRange/fetch).
  final int? offsetBytes;

  /// Requested byte length (requestRange/fetch).
  final int? lengthBytes;

  /// Negotiated/chosen chunk size hint.
  final int? chunkSizeHint;

  /// Resume cursor: first missing chunk index / opaque cursor token (draft).
  final int? resumeCursor;

  Map<String, Object?> toDraftMap() => <String, Object?>{
        'op': op.name,
        'deviceId': deviceId,
        'sessionId': sessionId,
        if (chunkIndex != null) 'chunkIndex': chunkIndex,
        if (offsetBytes != null) 'offsetBytes': offsetBytes,
        if (lengthBytes != null) 'lengthBytes': lengthBytes,
        if (chunkSizeHint != null) 'chunkSizeHint': chunkSizeHint,
        if (resumeCursor != null) 'resumeCursor': resumeCursor,
      };
}

/// Draft session index entry as exposed by the GATT session index characteristic (§6).
class BleGattSessionIndexEntry {
  const BleGattSessionIndexEntry({
    required this.sessionId,
    this.startStatus,
    this.endStatus,
    this.recordCount,
    this.byteLength,
    this.complete,
    this.overflow,
    this.contentDigest,
  });

  final String sessionId;
  final String? startStatus;
  final String? endStatus;
  final int? recordCount;
  final int? byteLength;
  final bool? complete;
  final bool? overflow;
  final String? contentDigest;
}

/// Draft data-chunk shape as received from the GATT data characteristic (§6).
///
/// Required fields per §6: session ID, chunk index/offset, payload length,
/// per-chunk CRC.
class BleGattDataChunk {
  const BleGattDataChunk({
    required this.deviceId,
    required this.sessionId,
    required this.chunkIndex,
    required this.offsetBytes,
    required this.lengthBytes,
    required this.payload,
    this.chunkCrc,
    this.isLast = false,
  });

  final String deviceId;
  final String sessionId;
  final int chunkIndex;
  final int offsetBytes;
  final int lengthBytes;
  final Uint8List payload;

  /// Per-chunk CRC (draft; CRC parameters fixed in protocol spec).
  final int? chunkCrc;
  final bool isLast;
}

/// Draft GATT status/error response.
class BleGattStatus {
  const BleGattStatus({
    required this.code,
    this.message,
    this.sessionId,
    this.chunkIndex,
  });

  final BleGattStatusCode code;
  final String? message;
  final String? sessionId;
  final int? chunkIndex;

  bool get isOk => code == BleGattStatusCode.ok;
}

/// Low-level GATT client boundary.
///
/// A real implementation wraps a BLE plugin (flutter_blue_plus, etc.) and
/// performs actual characteristic read/write/notify operations. This boundary
/// keeps the adapter testable and free of unvalidated BLE dependencies.
abstract interface class BleGattClient {
  /// Reads session index entries from the session index characteristic.
  ///
  /// TODO(real): read/subscribe session index characteristic; parse entries.
  Future<List<BleGattSessionIndexEntry>> readSessionIndex({
    required String deviceId,
  });

  /// Writes a transfer-control command and returns status.
  ///
  /// TODO(real): write transfer control characteristic; handle busy/errors.
  Future<BleGattStatus> writeTransferControl(BleGattTransferCommand command);

  /// Reads/fetches a data chunk after transfer control has requested it.
  ///
  /// TODO(real): coordinate write+notify/read for data characteristic;
  /// validate per-chunk CRC, length, offset before returning.
  Future<BleGattDataChunk> readDataChunk({
    required String deviceId,
    required String sessionId,
    required int chunkIndex,
  });
}
