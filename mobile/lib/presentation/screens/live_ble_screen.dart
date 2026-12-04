import 'dart:async';
import 'dart:io';

import 'package:flutter/material.dart';
import 'package:flutter_blue_plus/flutter_blue_plus.dart';

class LiveBleScreen extends StatefulWidget {
  const LiveBleScreen({super.key});

  @override
  State<LiveBleScreen> createState() => _LiveBleScreenState();
}

class _LiveBleScreenState extends State<LiveBleScreen> {
  static const String targetName = 'PaddleLive';
  static final Guid serviceUuid = Guid('00000001-5044-4c45-8000-000000000000');
  static final Guid dataCharUuid = Guid('00000005-5044-4c45-8000-000000000000');

  StreamSubscription<List<ScanResult>>? _scanSub;
  StreamSubscription<BluetoothConnectionState>? _connSub;
  StreamSubscription<List<int>>? _notifySub;
  BluetoothDevice? _device;
  BluetoothCharacteristic? _dataChar;

  String _status = 'Disconnected';
  String _lastError = '';
  bool _scanning = false;
  bool _connecting = false;
  int _packets = 0;
  DateTime? _lastPacketAt;

  int? _ms;
  int? _axMg;
  int? _ayMg;
  int? _azMg;
  int? _gxMdps;
  int? _gyMdps;
  int? _gzMdps;
  int? _seq;

  int _detectedEvents = 0;
  int? _lastPeakAx;
  int? _lastPeakAy;
  int? _lastPeakAz;
  int? _lastPeakGx;
  int? _lastPeakGy;
  int? _lastPeakGz;
  DateTime? _lastEventAt;

  @override
  void dispose() {
    _notifySub?.cancel();
    _connSub?.cancel();
    _scanSub?.cancel();
    _device?.disconnect();
    super.dispose();
  }

  Future<void> _startScan() async {
    setState(() {
      _lastError = '';
      _status = 'Scanning for $targetName...';
      _scanning = true;
    });

    try {
      if (Platform.isAndroid) {
        await FlutterBluePlus.turnOn();
      }
    } catch (_) {
      // ignore; user may enable manually
    }

    await _scanSub?.cancel();
    _scanSub = FlutterBluePlus.scanResults.listen((results) async {
      for (final r in results) {
        final name = r.device.platformName.isNotEmpty
            ? r.device.platformName
            : r.advertisementData.advName;
        final advertisesService = r.advertisementData.serviceUuids.contains(serviceUuid);
        if (name == targetName || advertisesService) {
          await FlutterBluePlus.stopScan();
          await _connect(r.device);
          break;
        }
      }
    });

    await FlutterBluePlus.startScan(timeout: const Duration(seconds: 12));
    if (mounted) {
      setState(() {
        _scanning = false;
        if (_device == null) _status = 'Scan finished. Device not found.';
      });
    }
  }

  Future<void> _connect(BluetoothDevice device) async {
    if (_connecting) return;
    setState(() {
      _connecting = true;
      _status = 'Connecting to ${device.platformName}...';
    });
    try {
      _device = device;
      _connSub?.cancel();
      _connSub = device.connectionState.listen((state) {
        if (!mounted) return;
        setState(() {
          _status = 'Connection: ${state.name}';
          if (state == BluetoothConnectionState.disconnected) {
            _dataChar = null;
          }
        });
      });
      await device.connect(license: License.nonprofit, timeout: const Duration(seconds: 12), autoConnect: false);
      final services = await device.discoverServices();
      BluetoothCharacteristic? dataChar;
      for (final s in services) {
        if (s.uuid == serviceUuid) {
          for (final c in s.characteristics) {
            if (c.uuid == dataCharUuid) {
              dataChar = c;
              break;
            }
          }
        }
      }
      dataChar ??= _findChar(services, dataCharUuid);
      if (dataChar == null) {
        throw Exception('Data characteristic not found ($dataCharUuid)');
      }
      _dataChar = dataChar;
      await dataChar.setNotifyValue(true);
      _notifySub?.cancel();
      _notifySub = dataChar.lastValueStream.listen(_onData);
      if (mounted) {
        setState(() {
          _status = 'Connected. Streaming live IMU data.';
        });
      }
    } catch (e) {
      if (mounted) {
        setState(() {
          _lastError = '$e';
          _status = 'Connection failed';
        });
      }
    } finally {
      if (mounted) setState(() => _connecting = false);
    }
  }

  BluetoothCharacteristic? _findChar(List<BluetoothService> services, Guid uuid) {
    for (final s in services) {
      for (final c in s.characteristics) {
        if (c.uuid == uuid) return c;
      }
    }
    return null;
  }

  int _i16le(List<int> b, int o) {
    final v = b[o] | (b[o + 1] << 8);
    return v >= 0x8000 ? v - 0x10000 : v;
  }

  int _u16le(List<int> b, int o) => b[o] | (b[o + 1] << 8);
  int _u32le(List<int> b, int o) =>
      b[o] | (b[o + 1] << 8) | (b[o + 2] << 16) | (b[o + 3] << 24);

  void _onData(List<int> value) {
    if (value.isEmpty) return;
    final type = value[0];
    if (type == 1 && value.length >= 19) {
      setState(() {
        _ms = _u32le(value, 1);
        _axMg = _i16le(value, 5);
        _ayMg = _i16le(value, 7);
        _azMg = _i16le(value, 9);
        _gxMdps = _i16le(value, 11);
        _gyMdps = _i16le(value, 13);
        _gzMdps = _i16le(value, 15);
        _seq = _u16le(value, 17);
        _packets++;
        _lastPacketAt = DateTime.now();
      });
    } else if (type == 2 && value.length >= 19) {
      setState(() {
        _ms = _u32le(value, 1);
        _detectedEvents = _u16le(value, 5);
        _lastPeakAx = _u16le(value, 7);
        _lastPeakAy = _u16le(value, 9);
        _lastPeakAz = _u16le(value, 11);
        _lastPeakGx = _u16le(value, 13);
        _lastPeakGy = _u16le(value, 15);
        _lastPeakGz = _u16le(value, 17);
        _lastEventAt = DateTime.now();
        _packets++;
        _lastPacketAt = DateTime.now();
      });
    } else if (value.length >= 18) {
      // Backward compat: old format without type byte
      setState(() {
        _ms = _u32le(value, 0);
        _axMg = _i16le(value, 4);
        _ayMg = _i16le(value, 6);
        _azMg = _i16le(value, 8);
        _gxMdps = _i16le(value, 10);
        _gyMdps = _i16le(value, 12);
        _gzMdps = _i16le(value, 14);
        _seq = _u16le(value, 16);
        _packets++;
        _lastPacketAt = DateTime.now();
      });
    }
  }

  Future<void> _disconnect() async {
    try {
      await _notifySub?.cancel();
      _notifySub = null;
      await _device?.disconnect();
    } catch (_) {}
    if (mounted) {
      setState(() {
        _status = 'Disconnected';
        _device = null;
        _dataChar = null;
      });
    }
  }

  Widget _metric(String label, String value) {
    return Card(
      child: Padding(
        padding: const EdgeInsets.all(12),
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            Text(label, style: Theme.of(context).textTheme.labelMedium),
            const SizedBox(height: 4),
            Text(value, style: Theme.of(context).textTheme.headlineSmall),
          ],
        ),
      ),
    );
  }

  @override
  Widget build(BuildContext context) {
    return Scaffold(
      appBar: AppBar(title: const Text('Paddle Live (BLE)')),
      body: ListView(
        padding: const EdgeInsets.all(16),
        children: [
          Text('Device: $targetName', style: Theme.of(context).textTheme.titleMedium),
          const SizedBox(height: 8),
          Text(_status),
          if (_lastError.isNotEmpty) ...[
            const SizedBox(height: 8),
            Text(_lastError, style: const TextStyle(color: Colors.red)),
          ],
          const SizedBox(height: 12),
          Wrap(
            spacing: 8,
            runSpacing: 8,
            children: [
              FilledButton.icon(
                onPressed: _scanning || _connecting ? null : _startScan,
                icon: const Icon(Icons.bluetooth_searching),
                label: const Text('Scan & Connect'),
              ),
              OutlinedButton.icon(
                onPressed: _device == null ? null : _disconnect,
                icon: const Icon(Icons.bluetooth_disabled),
                label: const Text('Disconnect'),
              ),
            ],
          ),
          const SizedBox(height: 16),
          Text('Paddle metrics (real device)', style: Theme.of(context).textTheme.titleMedium),
          const SizedBox(height: 8),
          GridView.count(
            crossAxisCount: 2,
            shrinkWrap: true,
            physics: const NeverScrollableScrollPhysics(),
            childAspectRatio: 1.8,
            children: [
              _metric('Detected events', '$_detectedEvents'),
              _metric('Last event', _lastEventAt == null ? '-' : 'just now'),
              _metric('Peak accel X', '${_lastPeakAx ?? '-'} mg'),
              _metric('Peak gyro X', '${_lastPeakGx ?? '-'} mdps'),
              _metric('Peak accel Y', '${_lastPeakAy ?? '-'} mg'),
              _metric('Peak gyro Y', '${_lastPeakGy ?? '-'} mdps'),
              _metric('Peak accel Z', '${_lastPeakAz ?? '-'} mg'),
              _metric('Peak gyro Z', '${_lastPeakGz ?? '-'} mdps'),
            ],
          ),
          const SizedBox(height: 16),
          Text('Live IMU data (real stream)', style: Theme.of(context).textTheme.titleMedium),
          const SizedBox(height: 8),
          GridView.count(
            crossAxisCount: 2,
            shrinkWrap: true,
            physics: const NeverScrollableScrollPhysics(),
            childAspectRatio: 1.8,
            children: [
              _metric('Accel X (mg)', '${_axMg ?? '-'}'),
              _metric('Gyro X (mdps)', '${_gxMdps ?? '-'}'),
              _metric('Accel Y (mg)', '${_ayMg ?? '-'}'),
              _metric('Gyro Y (mdps)', '${_gyMdps ?? '-'}'),
              _metric('Accel Z (mg)', '${_azMg ?? '-'}'),
              _metric('Gyro Z (mdps)', '${_gzMdps ?? '-'}'),
            ],
          ),
          const SizedBox(height: 8),
          Card(
            child: Padding(
              padding: const EdgeInsets.all(12),
              child: Column(
                crossAxisAlignment: CrossAxisAlignment.start,
                children: [
                  Text('Packets: $_packets'),
                  Text('Seq: ${_seq ?? '-'}'),
                  Text('Device ms: ${_ms ?? '-'}'),
                  Text('Last packet: ${_lastPacketAt?.toIso8601String() ?? '-'}'),
                  Text('Char: ${_dataChar?.uuid.str ?? '-'}'),
                ],
              ),
            ),
          ),
        ],
      ),
    );
  }
}
