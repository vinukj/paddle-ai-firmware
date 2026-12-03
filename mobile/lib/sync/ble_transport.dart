/// BLE transport abstraction for Paddle sync.
///
/// This defines the transport boundary that a real BLE GATT implementation will
/// satisfy after a physical-device spike. No unvalidated BLE package is imported
/// here; implementations may be mock/stubbed for tests and protocol wiring.
library;

import 'sync_chunk.dart';

/// GATT-shaped transport boundary for session sync.
///
/// The real implementation will back this with BLE characteristics:
/// - device info / capabilities
/// - session index
/// - transfer control (request range/resume/ack/delete)
/// - data chunks with per-chunk CRC
/// - status/errors
abstract interface class BleTransport {
  /// Lists session IDs available on the connected device.
  Future<List<String>> listRemoteSessionIds({required String deviceId});

  /// Fetches one chunk payload from the device.
  Future<ChunkPayload> fetchChunk(ChunkRequest request);

  /// Sends a durable-commit acknowledgement for [sessionId] to the device.
  Future<void> sendCommitAck({
    required String deviceId,
    required String sessionId,
  });

  /// Requests deletion of the device-side session copy.
  ///
  /// Callers MUST enforce verified+committed+ACK before calling.
  Future<void> requestDeleteRemoteSession({
    required String deviceId,
    required String sessionId,
  });
}
