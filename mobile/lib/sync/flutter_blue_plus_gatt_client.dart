import 'dart:async';
import 'dart:typed_data';

import 'package:flutter_blue_plus/flutter_blue_plus.dart';

import 'ble_gatt_client.dart';

/// Real BLE GATT client using flutter_blue_plus.
///
/// Maps the draft Paddle BLE contract to the actual firmware UUIDs/characteristics
/// currently exposed by ble_gatt_demo / ble_service:
/// - service:      00000001-5044-4c45-8000-000000000000
/// - device info:  00000002-... (read)
/// - session idx:  00000003-... (read)
/// - transfer ctl: 00000004-... (write)
/// - data chunk:   00000005-... (read/notify)
/// - status/err:   00000006-... (read/notify)
///
/// This is a real transport (no dummy/synthetic data). It only returns data
/// read from the connected device.
class FlutterBluePlusGattClient implements BleGattClient {
  FlutterBluePlusGattClient({required this.device});

  final BluetoothDevice device;

  static final Guid serviceUuid = Guid('00000001-5044-4c45-8000-000000000000');
  static final Guid deviceInfoUuid = Guid('00000002-5044-4c45-8000-000000000000');
  static final Guid sessionIndexUuid = Guid('00000003-5044-4c45-8000-000000000000');
  static final Guid transferCtrlUuid = Guid('00000004-5044-4c45-8000-000000000000');
  static final Guid dataChunkUuid = Guid('00000005-5044-4c45-8000-000000000000');
  static final Guid statusUuid = Guid('00000006-5044-4c45-8000-000000000000');

  List<BluetoothService>? _services;

  Future<List<BluetoothService>> _ensureServices({bool force = false}) async {
    if (force) _services = null;
    _services ??= await device.discoverServices();
    return _services!;
  }

  Future<BluetoothCharacteristic?> _char(Guid uuid, {bool forceDiscover = false}) async {
    final services = await _ensureServices(force: forceDiscover);
    for (final s in services) {
      if (s.uuid == serviceUuid) {
        for (final c in s.characteristics) {
          if (c.uuid == uuid) return c;
        }
      }
    }
    for (final s in services) {
      for (final c in s.characteristics) {
        if (c.uuid == uuid) return c;
      }
    }
    return null;
  }

  bool _isGatt133(Object e) {
    final s = e.toString();
    return s.contains('133') || s.contains('GATT_ERROR');
  }

  Future<List<int>> _readWithRetry(BluetoothCharacteristic c, {int attempts = 4}) async {
    Object? last;
    for (var attempt = 0; attempt < attempts; attempt++) {
      try {
        // Small settle delay helps on Android after connect/discovery.
        await Future<void>.delayed(Duration(milliseconds: 120 * (attempt + 1)));
        return await c.read().timeout(const Duration(seconds: 6));
      } catch (e) {
        last = e;
        if (attempt == attempts - 1) break;
        // On GATT 133 / transient failures, rediscover once and retry.
        if (_isGatt133(e)) {
          try {
            _services = await device.discoverServices();
          } catch (_) {}
        }
      }
    }
    throw last ?? StateError('BLE read failed');
  }

  @override
  Future<List<BleGattSessionIndexEntry>> readSessionIndex({
    required String deviceId,
  }) async {
    BluetoothCharacteristic? c = await _char(sessionIndexUuid);
    if (c == null) {
      // One rediscovery attempt (services may not be ready yet).
      c = await _char(sessionIndexUuid, forceDiscover: true);
    }
    if (c == null) {
      throw StateError('Session index characteristic not found. Is the paddle firmware updated?');
    }
    final bytes = await _readWithRetry(c);
    return _parseSessionIndex(bytes);
  }

  /// Parses the draft session-index page serialized by firmware.
  /// Format is draft/TBD; we parse defensively and only expose real fields.
  List<BleGattSessionIndexEntry> _parseSessionIndex(List<int> bytes) {
    if (bytes.isEmpty) return const <BleGattSessionIndexEntry>[];
    // Matches firmware ble_service.c page serializer:
    // ver@0 flags@1 total@2 offset@4 count@6 reserved@8 entries@12, then checksum.
    try {
      if (bytes.length < 12) return const <BleGattSessionIndexEntry>[];
      final b = Uint8List.fromList(bytes);
      final bd = ByteData.sublistView(b);
      final ver = bd.getUint8(0);
      if (ver != 0) return const <BleGattSessionIndexEntry>[];
      final entryCount = bd.getUint16(6, Endian.little);
      const entrySize = 96;
      const entriesOffset = 12;
      final out = <BleGattSessionIndexEntry>[];
      var off = entriesOffset;
      for (var i = 0; i < entryCount && off + entrySize <= b.length; i++) {
        final e = _parseSessionIndexEntry(b.sublist(off, off + entrySize));
        if (e != null) out.add(e);
        off += entrySize;
      }
      return out;
    } catch (_) {
      return const <BleGattSessionIndexEntry>[];
    }
  }

  BleGattSessionIndexEntry? _parseSessionIndexEntry(Uint8List bytes) {
    if (bytes.length < 96) return null;
    final bd = ByteData.sublistView(bytes);
    final ver = bd.getUint8(0);
    if (ver != 0) return null;
    final state = bd.getUint8(2);
    final startMs = bd.getUint32(4, Endian.little);
    final eventCount = bd.getUint32(12, Endian.little);
    final byteLength = bd.getUint32(16, Endian.little);
    final sessionIdBytes = bytes.sublist(28, 44);
    final sessionId = sessionIdBytes.map((x) => x.toRadixString(16).padLeft(2, '0')).join();
    // Ignore all-zero session IDs (empty slot).
    if (sessionIdBytes.every((b) => b == 0)) return null;
    final digestBytes = bytes.sublist(44, 60);
    final digest = digestBytes.map((x) => x.toRadixString(16).padLeft(2, '0')).join();
    final stateName = switch (state) {
      1 => 'recording',
      2 => 'complete',
      3 => 'incomplete',
      4 => 'overflowed',
      _ => 'unknown',
    };
    return BleGattSessionIndexEntry(
      sessionId: sessionId,
      startStatus: startMs > 0 ? 'started' : null,
      endStatus: stateName,
      recordCount: eventCount,
      byteLength: byteLength,
      complete: state == 2,
      overflow: state == 4,
      contentDigest: digest,
    );
  }

  @override
  Future<BleGattStatus> writeTransferControl(BleGattTransferCommand command) async {
    final c = await _char(transferCtrlUuid) ?? await _char(transferCtrlUuid, forceDiscover: true);
    if (c == null) {
      return const BleGattStatus(code: BleGattStatusCode.unknown, message: 'transfer control characteristic not found');
    }
    final payload = _encodeTransferCommand(command);
    await c.write(payload, withoutResponse: false).timeout(const Duration(seconds: 6));
    final s = await _char(statusUuid);
    if (s != null) {
      try {
        final sb = await s.read().timeout(const Duration(seconds: 3));
        return _parseStatus(sb, command.sessionId, command.chunkIndex);
      } catch (_) {}
    }
    return BleGattStatus(code: BleGattStatusCode.ok, sessionId: command.sessionId, chunkIndex: command.chunkIndex);
  }

  Uint8List _encodeTransferCommand(BleGattTransferCommand command) {
    final out = Uint8List(32);
    final bd = ByteData.sublistView(out);
    final op = switch (command.op) {
      BleGattTransferOp.requestRange => 1,
      BleGattTransferOp.resume => 2,
      BleGattTransferOp.pause => 3,
      BleGattTransferOp.cancel => 4,
      BleGattTransferOp.commitAck => 5,
      BleGattTransferOp.deleteSession => 6,
    };
    bd.setUint8(0, op);
    bd.setUint8(1, 0);
    bd.setUint16(2, command.chunkIndex ?? 0, Endian.little);
    bd.setUint32(4, command.offsetBytes ?? 0, Endian.little);
    bd.setUint16(8, command.lengthBytes ?? command.chunkSizeHint ?? 0, Endian.little);
    bd.setUint16(10, command.resumeCursor ?? 0, Endian.little);
    final sid = _sessionIdBytes(command.sessionId);
    for (var i = 0; i < 16 && i < sid.length; i++) {
      out[12 + i] = sid[i];
    }
    return out;
  }

  Uint8List _sessionIdBytes(String sessionId) {
    final hex = sessionId.replaceAll('-', '');
    if (RegExp(r'^[0-9a-fA-F]{32}$').hasMatch(hex)) {
      final out = Uint8List(16);
      for (var i = 0; i < 16; i++) {
        out[i] = int.parse(hex.substring(i * 2, i * 2 + 2), radix: 16);
      }
      return out;
    }
    final ascii = Uint8List(16);
    final b = sessionId.codeUnits;
    for (var i = 0; i < b.length && i < 16; i++) {
      ascii[i] = b[i];
    }
    return ascii;
  }

  BleGattStatus _parseStatus(List<int> bytes, String? sessionId, int? chunkIndex) {
    if (bytes.isEmpty) return BleGattStatus(code: BleGattStatusCode.ok, sessionId: sessionId, chunkIndex: chunkIndex);
    final code = bytes[0];
    final mapped = switch (code) {
      0 => BleGattStatusCode.ok,
      1 => BleGattStatusCode.busy,
      2 => BleGattStatusCode.unsupportedVersion,
      3 => BleGattStatusCode.outOfRangeCursor,
      4 => BleGattStatusCode.crcFailure,
      5 => BleGattStatusCode.storageReadFailure,
      6 => BleGattStatusCode.lowBattery,
      7 => BleGattStatusCode.sessionIncomplete,
      _ => BleGattStatusCode.unknown,
    };
    return BleGattStatus(code: mapped, sessionId: sessionId, chunkIndex: chunkIndex);
  }

  @override
  Future<BleGattDataChunk> readDataChunk({
    required String deviceId,
    required String sessionId,
    required int chunkIndex,
  }) async {
    BluetoothCharacteristic? c = await _char(dataChunkUuid);
    c ??= await _char(dataChunkUuid, forceDiscover: true);
    if (c == null) {
      throw StateError('Data chunk characteristic not found');
    }
    final bytes = await _readWithRetry(c, attempts: 4);
    return _parseDataChunk(bytes, deviceId: deviceId, sessionId: sessionId, requestedChunkIndex: chunkIndex);
  }

  BleGattDataChunk _parseDataChunk(
    List<int> bytes, {
    required String deviceId,
    required String sessionId,
    required int requestedChunkIndex,
  }) {
    final b = Uint8List.fromList(bytes);
    if (b.length < 12) {
      return BleGattDataChunk(
        deviceId: deviceId,
        sessionId: sessionId,
        chunkIndex: requestedChunkIndex,
        offsetBytes: 0,
        lengthBytes: b.length,
        payload: b,
        isLast: b.isEmpty,
      );
    }
    final bd = ByteData.sublistView(b);
    final ver = bd.getUint8(0);
    if (ver != 0) {
      return BleGattDataChunk(
        deviceId: deviceId,
        sessionId: sessionId,
        chunkIndex: requestedChunkIndex,
        offsetBytes: 0,
        lengthBytes: b.length,
        payload: b,
      );
    }
    final flags = bd.getUint8(1);
    final chunkIndex = bd.getUint16(2, Endian.little);
    final offset = bd.getUint32(4, Endian.little);
    final payloadLen = bd.getUint16(8, Endian.little);
    final crc = bd.getUint16(10, Endian.little);
    final payloadStart = 12;
    final payloadEnd = (payloadStart + payloadLen) <= b.length ? (payloadStart + payloadLen) : b.length;
    final payload = b.sublist(payloadStart, payloadEnd);
    return BleGattDataChunk(
      deviceId: deviceId,
      sessionId: sessionId,
      chunkIndex: chunkIndex,
      offsetBytes: offset,
      lengthBytes: payload.length,
      payload: payload,
      chunkCrc: crc,
      isLast: (flags & 0x01) != 0,
    );
  }
}
