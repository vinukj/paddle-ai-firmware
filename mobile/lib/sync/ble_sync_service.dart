import 'sync_state.dart';

/// Sync/ingest boundary (§6). BLE transport implementation selected after spike.
///
/// TODO(M2): implement behind repository/service boundary so UI does not talk
/// directly to GATT characteristics.
abstract interface class BleSyncService {
  Stream<SyncState> get state;
  Future<void> connect(String deviceId);
  Future<void> discoverAndNegotiate();
  Future<void> listSessions();
  Future<void> startOrResumeSessionTransfer(String sessionId);
  Future<void> cancelTransfer();
  Future<void> acknowledgeCommitted(String sessionId);
  Future<void> deleteDeviceSessionAfterAck(String sessionId);
}

/// TODO(M2): protocol negotiation, chunk CRC verification, whole-session digest,
/// durable local commit before ACK, bounded retries/backoff, resume cursor.
class UnimplementedBleSyncService implements BleSyncService {
  @override
  Stream<SyncState> get state => const Stream<SyncState>.empty();

  @override
  Future<void> acknowledgeCommitted(String sessionId) async =>
      throw UnimplementedError('BLE sync spike required');

  @override
  Future<void> cancelTransfer() async => throw UnimplementedError('BLE sync spike required');

  @override
  Future<void> connect(String deviceId) async => throw UnimplementedError('BLE sync spike required');

  @override
  Future<void> deleteDeviceSessionAfterAck(String sessionId) async =>
      throw UnimplementedError('BLE sync spike required');

  @override
  Future<void> discoverAndNegotiate() async => throw UnimplementedError('BLE sync spike required');

  @override
  Future<void> listSessions() async => throw UnimplementedError('BLE sync spike required');

  @override
  Future<void> startOrResumeSessionTransfer(String sessionId) async =>
      throw UnimplementedError('BLE sync spike required');
}
