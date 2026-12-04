/// Draft BLE GATT transport adapter skeleton (§6).
///
/// Concrete adapter that maps [SyncTransport]/[BleTransport] operations to
/// documented GATT commands, resume/chunk/ack shapes as stubs/TODOs.
///
/// No unvalidated BLE package is imported. Real GATT I/O is delegated to
/// [BleGattClient], which will be backed by a BLE plugin after the
/// physical-device spike.
///
/// Grounded in docs/paddle.md §6:
/// - session index characteristic
/// - transfer control characteristic (request range/resume/ack/delete)
/// - data characteristic (chunked bytes + chunk index/offset/length/CRC)
/// - status/error characteristic
library;

import 'ble_gatt_client.dart';
import 'sync_chunk.dart';
import 'sync_transport.dart';

/// Concrete GATT-backed [SyncTransport] adapter.
///
/// Maps high-level sync operations to draft GATT command shapes:
/// - [listRemoteSessionIds] -> session index read
/// - [fetchChunk] -> transfer control requestRange/resume + data chunk read
/// - [sendCommitAck] -> transfer control commitAck
/// - [requestDeleteRemoteSession] -> transfer control deleteSession
///
/// TODO(ble-spike): wire [BleGattClient] to a validated BLE plugin;
/// negotiate MTU/chunk size; handle notify streams; add bounded retries/backoff;
/// validate per-chunk CRC using frozen protocol parameters.
class BleGattTransportAdapter implements SyncTransport {
  BleGattTransportAdapter({
    required this.gattClient,
    this.defaultChunkSizeHint,
  });

  /// Low-level GATT boundary (real plugin or fake for tests).
  final BleGattClient gattClient;

  /// Optional chunk size hint sent in transfer-control commands.
  ///
  /// TODO(protocol): negotiate from MTU/capabilities during discovery.
  final int? defaultChunkSizeHint;

  @override
  Future<List<String>> listRemoteSessionIds({required String deviceId}) async {
    // GATT mapping: read session index characteristic (§6 "Session index").
    // TODO(real): handle pagination/notification updates if index is large.
    final entries = await gattClient.readSessionIndex(deviceId: deviceId);
    final ids = entries.map((e) => e.sessionId).toList()..sort();
    return ids;
  }

  @override
  Future<ChunkPayload> fetchChunk(ChunkRequest request) async {
    // GATT mapping (§6 "Transfer control" + "Data characteristic(s)"):
    // 1. Write transfer control: requestRange/resume with session/chunk/cursor.
    // 2. Read/receive data chunk: session ID, chunk index/offset, length, CRC.
    //
    // TODO(real): use resume cursor semantics from device; support notify-driven
    // data characteristic; verify per-chunk CRC before returning payload.
    final controlCommand = BleGattTransferCommand(
      op: BleGattTransferOp.requestRange,
      deviceId: request.deviceId,
      sessionId: request.sessionId,
      chunkIndex: request.chunkIndex,
      offsetBytes: request.offsetBytes,
      lengthBytes: request.lengthBytes,
      chunkSizeHint: defaultChunkSizeHint,
      resumeCursor: request.chunkIndex, // draft: idempotent resume cursor
    );

    final status = await gattClient.writeTransferControl(controlCommand);
    _throwIfGattError(status, context: 'fetchChunk(${request.id})');

    final chunk = await gattClient.readDataChunk(
      deviceId: request.deviceId,
      sessionId: request.sessionId,
      chunkIndex: request.chunkIndex,
    );

    // Draft validation: enforce basic shape from §6 before exposing to orchestrator.
    // TODO(protocol): verify chunk CRC with frozen parameters; validate offset/length.
    if (chunk.sessionId != request.sessionId ||
        chunk.chunkIndex != request.chunkIndex) {
      throw StateError(
        'BleGattTransportAdapter: chunk identity mismatch for ${request.id}: '
        'got ${chunk.sessionId}:${chunk.chunkIndex}',
      );
    }

    return ChunkPayload(
      id: request.id,
      offsetBytes: chunk.offsetBytes,
      lengthBytes: chunk.lengthBytes,
      data: chunk.payload,
      chunkCrc: chunk.chunkCrc,
      isLast: chunk.isLast,
    );
  }

  @override
  Future<void> sendCommitAck({
    required String deviceId,
    required String sessionId,
  }) async {
    // GATT mapping (§6): transfer control phone-commit acknowledgement.
    // Caller/orchestrator must have durably committed+verified before this call.
    //
    // TODO(real): confirm device ACK status; handle retry/backoff on transient failure.
    final status = await gattClient.writeTransferControl(
      BleGattTransferCommand(
        op: BleGattTransferOp.commitAck,
        deviceId: deviceId,
        sessionId: sessionId,
      ),
    );
    _throwIfGattError(status, context: 'sendCommitAck($deviceId, $sessionId)');
  }

  @override
  Future<void> requestDeleteRemoteSession({
    required String deviceId,
    required String sessionId,
  }) async {
    // GATT mapping (§6): transfer control delete after verified+committed+ACK.
    // Caller MUST enforce policy before calling (orchestrator does).
    //
    // TODO(real): require authenticated/destructive-command safeguards per §9;
    // confirm deletion status and handle device busy/storage errors.
    final status = await gattClient.writeTransferControl(
      BleGattTransferCommand(
        op: BleGattTransferOp.deleteSession,
        deviceId: deviceId,
        sessionId: sessionId,
      ),
    );
    _throwIfGattError(
      status,
      context: 'requestDeleteRemoteSession($deviceId, $sessionId)',
    );
  }

  void _throwIfGattError(BleGattStatus status, {required String context}) {
    if (status.isOk) return;
    // TODO(protocol): map status codes to typed sync errors/recoverability.
    throw StateError(
      'BleGattTransportAdapter: GATT error during $context: '
      '${status.code.name}${status.message != null ? ' (${status.message})' : ''}',
    );
  }
}
