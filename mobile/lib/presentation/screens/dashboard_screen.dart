import 'dart:async';
import 'dart:io';
import 'dart:math' as math;
import 'dart:typed_data';

import 'package:flutter/material.dart';
import 'package:flutter_blue_plus/flutter_blue_plus.dart';

import '../../analysis/deterministic_metrics.dart';
import '../../analysis/session_report_builder.dart';
import '../../sync/ble_gatt_transport_adapter.dart';
import '../../sync/flutter_blue_plus_gatt_client.dart';
import '../../api/api_config.dart';
import '../../api/paddle_api_client.dart';
import '../../api/paddle_upload_service.dart';
import '../../domain/entities/candidate_event.dart';
import '../../domain/entities/raw_sync_artifact.dart';
import '../../domain/entities/session.dart';
import '../../sync/sync_chunk.dart';
import '../../protocol/session_file_v0.dart';
import '../../domain/repositories/session_repository.dart';
import '../../domain/repositories/sync_artifact_repository.dart';
import '../theme/apex_theme.dart';
import 'session_report_screen.dart';

class DashboardScreen extends StatefulWidget {
  const DashboardScreen({
    super.key,
    required this.sessionRepository,
    this.syncArtifactRepository,
  });

  final SessionRepository sessionRepository;
  final SyncArtifactRepository? syncArtifactRepository;

  @override
  State<DashboardScreen> createState() => _DashboardScreenState();
}

class _DashboardScreenState extends State<DashboardScreen> {
  static const String targetName = 'PaddleLive';
  static final Guid serviceUuid = Guid('00000001-5044-4c45-8000-000000000000');
  static final Guid dataCharUuid = Guid('00000007-5044-4c45-8000-000000000000'); // LIVE_STREAM (not session-file DATA_CHUNK)

  SessionRepository get _sessionRepository => widget.sessionRepository;

  StreamSubscription<List<ScanResult>>? _scanSub;
  StreamSubscription<BluetoothConnectionState>? _connSub;
  StreamSubscription<List<int>>? _notifySub;
  Timer? _sessionTimer;
  BluetoothDevice? _device;
  BluetoothCharacteristic? _dataChar;

  String _status = 'Disconnected';
  String _lastError = '';
  bool _scanning = false;
  bool _connecting = false;
  bool _busy = false;
  bool _deviceSessionActive = false;
  String _phase = 'Ready';
  int _sessionDurationMinutes = 120; // default 2 hrs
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

  int _firmwareEventCount = 0;
  DateTime? _lastEventAt;
  int _micRms = 0;
  int _micPeak = 0;
  int _micConfirmedCount = 0;
  bool _lastMicConfirmed = false;

  int _phoneHitCandidates = 0;
  int _aboveCount = 0;
  int _cooldown = 0;
  static const int _accelThresholdMg = 2500; // DRAFT/TBD
  static const int _gyroThresholdMdps = 250000; // DRAFT/TBD
  static const int _minSamplesAbove = 2;
  static const int _cooldownSamples = 25; // ~0.5s at 50Hz
  bool _requireImuAndSound = true; // setting: default true

  final List<double> _accelMagHistory = <double>[];
  final List<double> _gyroMagHistory = <double>[];
  final List<int> _recentEventMs = <int>[];
  double _rollingPeakAccel = 0;
  double _rollingPeakGyro = 0;
  double _rollingRmsAccel = 0;
  double _rollingRmsGyro = 0;
  double _rollingJerkProxy = 0;
  double? _lastAccelMag;

  bool _recording = false;
  DateTime? _recordingStartedAt;
  final List<CandidateEvent> _recordedEvents = <CandidateEvent>[];
  final List<CandidateEvent> _liveEvents = <CandidateEvent>[];
  int _recordSeq = 0;
  String _recordingSessionId = 'live-session';

  Session? _lastSession;
  DeterministicMetrics _lastMetrics = DeterministicMetrics.empty;
  bool _loadingLast = true;

  @override
  void initState() {
    super.initState();
    _loadLastSession();
  }

  Future<void> _loadLastSession() async {
    setState(() => _loadingLast = true);
    try {
      final sessions = await _sessionRepository.listSessions();
      if (sessions.isEmpty) {
        if (!mounted) return;
        setState(() {
          _lastSession = null;
          _lastMetrics = DeterministicMetrics.empty;
          _loadingLast = false;
        });
        return;
      }
      // listSessions is sorted by startMonoMs asc; pick latest
      final last = sessions.last;
      final builder = SessionReportBuilder(
        sessionRepository: _sessionRepository,
        syncArtifactRepository: widget.syncArtifactRepository,
      );
      final report = await builder.build(last.sessionUuid);
      if (!mounted) return;
      setState(() {
        _lastSession = last;
        _lastMetrics = report?.deterministicMetrics ?? DeterministicMetrics.empty;
        _loadingLast = false;
      });
    } catch (_) {
      if (!mounted) return;
      setState(() => _loadingLast = false);
    }
  }

  @override
  void dispose() {
    _sessionTimer?.cancel();
    _notifySub?.cancel();
    _connSub?.cancel();
    _scanSub?.cancel();
    _device?.disconnect();
    super.dispose();
  }

  Future<void> _syncPendingFromDevice({bool deleteAfterCommit = true}) async {
    final device = _device;
    if (device == null) return;
    setState(() { _phase = 'Syncing pending data...'; });
    final gatt = FlutterBluePlusGattClient(device: device);
    final transport = BleGattTransportAdapter(gattClient: gatt);
    final deviceId = device.remoteId.str;
    List<String> remoteIds = const <String>[];
    try {
      remoteIds = await transport.listRemoteSessionIds(deviceId: deviceId);
    } catch (e) {
      setState(() { _phase = 'Could not read session index: $e'; });
      return;
    }
    if (remoteIds.isEmpty) {
      setState(() { _phase = 'No session data found on device.'; });
      return;
    }
    for (final sid in remoteIds) {
      setState(() { _phase = 'Syncing $sid...'; });
      Uint8List merged = Uint8List(0);
      int nextOffset = 0;
      for (int i = 0; i < 512; i++) {
        try {
          final chunk = await transport.fetchChunk(ChunkRequest(
            deviceId: deviceId,
            sessionId: sid,
            chunkIndex: i,
            offsetBytes: nextOffset,
            lengthBytes: 180,
          ));
          if (chunk.data.isNotEmpty) {
            final out = Uint8List(merged.length + chunk.data.length);
            out.setRange(0, merged.length, merged);
            out.setRange(merged.length, out.length, chunk.data);
            merged = out;
            nextOffset = merged.length;
            if (mounted) setState(() { _phase = 'Syncing ${sid.substring(0, sid.length > 8 ? 8 : sid.length)}… ${merged.length} bytes'; });
          }
          if (chunk.isLast) break;
        } catch (_) {
          break;
        }
      }
      if (merged.isEmpty) continue;

      await widget.syncArtifactRepository?.saveArtifact(RawSyncArtifact(
        sessionUuid: sid,
        pathOrBlobRef: 'ble/$sid.bin',
        byteLength: merged.length,
        contentDigest: 'ble-sync-${merged.length}',
        rawBytes: merged,
        committedAt: DateTime.now(),
        verifiedAt: DateTime.now(),
      ));

      try {
        final decoded = SessionFileV0Draft.parse(merged);
        final events = <CandidateEvent>[];
        for (final rec in decoded.events) {
          final e = rec;
          final peakAccel = e.peakAccelXyzRaw.isNotEmpty ? e.peakAccelXyzRaw.reduce((a, b) => a.abs() > b.abs() ? a : b).abs() : 0;
          final peakGyro = e.peakGyroXyzRaw.isNotEmpty ? e.peakGyroXyzRaw.reduce((a, b) => a.abs() > b.abs() ? a : b).abs() : 0;
          events.add(CandidateEvent(
            deviceId: deviceId,
            sessionUuid: sid,
            eventSeq: e.eventSequence,
            startMs: e.eventStartMs,
            durationMs: e.totalDurationMs,
            schemaVersion: e.schemaVersion,
            qualityFlags: e.qualityFlags,
            crcOk: e.crc16PlaceholderValid,
            rawBytes: e.rawBytes,
            decodedFeatures: {
              'total_event_duration_ms': e.totalDurationMs,
              'preparation_duration_ms': e.preparationDurationMs,
              'forward_duration_ms': e.forwardDurationMs,
              'follow_through_duration_ms': e.followThroughDurationMs,
              'peak_accel_x_mg': e.peakAccelXyzRaw.isNotEmpty ? e.peakAccelXyzRaw[0].abs() : 0,
              'peak_accel_y_mg': e.peakAccelXyzRaw.length > 1 ? e.peakAccelXyzRaw[1].abs() : 0,
              'peak_accel_z_mg': e.peakAccelXyzRaw.length > 2 ? e.peakAccelXyzRaw[2].abs() : 0,
              'peak_gyro_x_mdps': e.peakGyroXyzRaw.isNotEmpty ? e.peakGyroXyzRaw[0].abs() : 0,
              'peak_gyro_y_mdps': e.peakGyroXyzRaw.length > 1 ? e.peakGyroXyzRaw[1].abs() : 0,
              'peak_gyro_z_mdps': e.peakGyroXyzRaw.length > 2 ? e.peakGyroXyzRaw[2].abs() : 0,
              'rms_accel_mg': e.accelRmsXyzRaw.isNotEmpty ? e.accelRmsXyzRaw[0] : 0,
              'rms_gyro_mdps': e.gyroRmsXyzRaw.isNotEmpty ? e.gyroRmsXyzRaw[0] : 0,
              'peak_jerk_proxy': e.peakJerkProxyRaw,
              'mic_peak': e.audioEnvelopePeakRaw,
              'mic_rms_proxy': e.audioTransientBandEnergyRaw,
              'mic_confirmed': (e.audioEnvelopePeakRaw >= 1200 || e.audioTransientBandEnergyRaw >= 25),
              'peak_accel_mag_mg': peakAccel,
              'peak_gyro_mag_mdps': peakGyro,
            },
          ));
        }
        final header = decoded.header;
        final session = Session(
          sessionUuid: sid,
          deviceId: deviceId,
          playerId: 'local-player',
          setupId: 'ble-sync',
          sport: 'paddle',
          startMonoMs: header?.sessionStartUnixMs ?? 0,
          endMonoMs: (header?.sessionStartUnixMs ?? 0) + (events.isNotEmpty ? events.last.startMs + events.last.durationMs : 0),
          firmwareVersion: header?.firmwareVersion ?? 'unknown',
          protocolVersion: 'v0-draft',
          schemaVersion: header?.schemaVersion ?? 0,
          eventCount: events.length,
          expectedBytes: merged.length,
          digest: 'ble-sync-${merged.length}',
          integrityStatus: decoded.frames.isEmpty ? 'empty' : 'synced_unverified',
          syncState: SessionSyncState.committed,
          qualitySummary: {
            'source': 'ble_sync',
            'eventCount': events.length,
            'frames': decoded.frames.length,
            'crcPlaceholderChecked': 'no',
          },
        );
        await _sessionRepository.saveCommittedSession(session);
        await _sessionRepository.saveCandidateEvents(events);
        if (mounted) setState(() { _phase = 'Synced ${events.length} events. Processing analytics...'; });
      } catch (e) {
        if (mounted) setState(() { _phase = 'Synced bytes but decode failed: $e'; });
      }

      if (deleteAfterCommit) {
        try {
          await transport.requestDeleteRemoteSession(deviceId: deviceId, sessionId: sid);
        } catch (_) {}
      }
    }
    if (mounted) setState(() { _phase = 'Processing analytics...'; });
    await _loadLastSession();
  }

  Future<void> _oneTapConnectSyncStart() async {
    if (_busy) return;
    setState(() { _busy = true; _phase = 'Connecting...'; });
    try {
      if (_device == null || _dataChar == null) {
        await _startScan();
      }
      if (_device == null) { setState(() { _phase = 'Device not found'; }); return; }
      await _syncPendingFromDevice(deleteAfterCommit: true);
      await _startDeviceSession();
      _sessionTimer?.cancel();
      _sessionTimer = Timer(Duration(minutes: _sessionDurationMinutes), () {
        if (mounted && _deviceSessionActive && !_busy) {
          _oneTapEndSyncView();
        }
      });
      setState(() { _deviceSessionActive = true; _phase = 'Session active (recording on device, ${_sessionDurationMinutes}m max)'; });
    } catch (e) {
      setState(() { _phase = 'Error: $e'; });
    } finally {
      setState(() { _busy = false; });
    }
  }

  Future<void> _oneTapEndSyncView() async {
    _sessionTimer?.cancel();
    if (_busy) return;
    setState(() { _busy = true; _phase = 'Connecting for sync...'; });
    try {
      if (_device == null || _dataChar == null) {
        await _startScan();
      }
      if (_device == null) {
        setState(() { _phase = 'Device not found. Bring phone near paddle and retry.'; });
        return;
      }
      // Stop session if still connected (best effort).
      try {
        setState(() { _phase = 'Stopping session...'; });
        await _stopDeviceSession();
        await Future<void>.delayed(const Duration(milliseconds: 600));
      } catch (_) {}
      setState(() { _phase = 'Syncing session data...'; });
      await _syncPendingFromDevice(deleteAfterCommit: true);
      setState(() { _phase = 'Processing analytics...'; });
      await _loadLastSession();
      setState(() { _deviceSessionActive = false; _phase = 'Synced. Ready.'; });
      if (mounted) {
        final sessions = await _sessionRepository.listSessions();
        if (sessions.isNotEmpty) {
          final latest = sessions.first;
          if (mounted) {
            await Navigator.of(context).push(MaterialPageRoute<void>(builder: (_) => SessionReportScreen(sessionUuid: latest.sessionUuid, sessionRepository: _sessionRepository, syncArtifactRepository: widget.syncArtifactRepository, title: 'Session Report')));
          }
        } else {
          if (mounted) ScaffoldMessenger.of(context).showSnackBar(const SnackBar(content: Text('Sync complete. No new session data found on device.')));
        }
      }
    } catch (e) {
      setState(() { _phase = 'Error: $e'; });
    } finally {
      setState(() { _busy = false; });
    }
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
    } catch (_) {}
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
            if (_deviceSessionActive) {
              _phase = 'Disconnected. Tap Connect & Sync when back in range.';
            } else {
              _phase = 'Disconnected.';
            }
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
  int _u32le(List<int> b, int o) => b[o] | (b[o + 1] << 8) | (b[o + 2] << 16) | (b[o + 3] << 24);

  void _onData(List<int> value) {
    if (value.isEmpty) return;
    final type = value[0];
    if (type == 1 && value.length >= 19) {
      final ax = _i16le(value, 5);
      final ay = _i16le(value, 7);
      final az = _i16le(value, 9);
      final gx = _i16le(value, 11);
      final gy = _i16le(value, 13);
      final gz = _i16le(value, 15);
      final ms = _u32le(value, 1);
      final micRms = value.length > 19 ? value[19] : 0;
      _ingestSample(ms: ms, ax: ax, ay: ay, az: az, gx: gx, gy: gy, gz: gz, seq: _u16le(value, 17), micRms: micRms);
    } else if (type == 2 && value.length >= 19) {
      setState(() {
        _ms = _u32le(value, 1);
        _firmwareEventCount = _u16le(value, 5);
        _micPeak = _u16le(value, 15);
        _micRms = value[17];
        _lastMicConfirmed = (value[18] & 0x02) != 0;
        if (_lastMicConfirmed) _micConfirmedCount++;
        _lastEventAt = DateTime.now();
        _packets++;
        _lastPacketAt = DateTime.now();
      });
    } else if (value.length >= 18) {
      _ingestSample(
        ms: _u32le(value, 0),
        ax: _i16le(value, 4), ay: _i16le(value, 6), az: _i16le(value, 8),
        gx: _i16le(value, 10), gy: _i16le(value, 12), gz: _i16le(value, 14),
        seq: _u16le(value, 16),
      );
    }
  }

  void _ingestSample({required int ms, required int ax, required int ay, required int az, required int gx, required int gy, required int gz, required int seq, int micRms = 0}) {
    final accelMag = math.sqrt(ax * ax + ay * ay + az * az).toDouble();
    final gyroMag = math.sqrt(gx * gx + gy * gy + gz * gz).toDouble();
    final jerk = _lastAccelMag == null ? 0.0 : (accelMag - _lastAccelMag!).abs();
    _lastAccelMag = accelMag;

    _accelMagHistory.add(accelMag);
    _gyroMagHistory.add(gyroMag);
    if (_accelMagHistory.length > 100) _accelMagHistory.removeAt(0);
    if (_gyroMagHistory.length > 100) _gyroMagHistory.removeAt(0);

    final rmsA = math.sqrt(_accelMagHistory.map((v) => v * v).reduce((a, b) => a + b) / _accelMagHistory.length);
    final rmsG = math.sqrt(_gyroMagHistory.map((v) => v * v).reduce((a, b) => a + b) / _gyroMagHistory.length);

    final above = ax.abs() >= _accelThresholdMg || ay.abs() >= _accelThresholdMg || az.abs() >= _accelThresholdMg ||
        gx.abs() >= _gyroThresholdMdps || gy.abs() >= _gyroThresholdMdps || gz.abs() >= _gyroThresholdMdps;
    var detected = false;
    if (_cooldown > 0) {
      _cooldown--;
      _aboveCount = 0;
    } else if (above) {
      _aboveCount++;
      if (_aboveCount >= _minSamplesAbove) {
        final micConfirmedNow = micRms >= 25; // DRAFT threshold
        _lastMicConfirmed = micConfirmedNow;
        if (_requireImuAndSound && !micConfirmedNow) {
          // IMU crossed threshold but sound confirmation missing; do not count.
          _aboveCount = 0;
          _cooldown = _cooldownSamples;
        } else {
        detected = true;
        _phoneHitCandidates++;
        _cooldown = _cooldownSamples;
        _aboveCount = 0;
        _recentEventMs.add(ms);
        if (_recentEventMs.length > 200) _recentEventMs.removeAt(0);
        _lastEventAt = DateTime.now();
        if (_lastMicConfirmed) _micConfirmedCount++;

        final event = CandidateEvent(
          deviceId: _device?.remoteId.str ?? 'unknown-device',
          sessionUuid: _recording ? _recordingSessionId : 'live-window',
          eventSeq: _recordSeq++,
          startMs: ms,
          durationMs: 100, // DRAFT placeholder window
          schemaVersion: 0,
          qualityFlags: 0,
          crcOk: true,
          rawBytes: Uint8List(0),
          decodedFeatures: {
            'peak_accel_x_mg': ax.abs(),
            'peak_accel_y_mg': ay.abs(),
            'peak_accel_z_mg': az.abs(),
            'peak_gyro_x_mdps': gx.abs(),
            'peak_gyro_y_mdps': gy.abs(),
            'peak_gyro_z_mdps': gz.abs(),
            'rms_accel_mg': rmsA.round(),
            'rms_gyro_mdps': rmsG.round(),
            'jerk_proxy': jerk.round(),
            'intensity_proxy': DeterministicMetrics.intensityProxyFor(peakAccelMg: accelMag, peakGyroMdps: gyroMag, durationMs: 100),
            'mic_rms': micRms,
            'mic_confirmed': micRms >= 25,
            'source': 'phone_live_detector_draft',
          },
        );
        _liveEvents.add(event);
        if (_liveEvents.length > 500) _liveEvents.removeAt(0);
        if (_recording) {
          _recordedEvents.add(event);
        }
        }
      }
    } else {
      _aboveCount = 0;
    }

    setState(() {
      _ms = ms;
      _axMg = ax;
      _ayMg = ay;
      _azMg = az;
      _gxMdps = gx;
      _gyMdps = gy;
      _gzMdps = gz;
      _seq = seq;
      _micRms = micRms;
      _packets++;
      _lastPacketAt = DateTime.now();
      _rollingPeakAccel = math.max(_rollingPeakAccel, accelMag);
      _rollingPeakGyro = math.max(_rollingPeakGyro, gyroMag);
      _rollingRmsAccel = rmsA;
      _rollingRmsGyro = rmsG;
      _rollingJerkProxy = jerk;
    });
    // detected used for side effects above
    if (detected && !_recording) {}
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

  void _startRecording() {
    setState(() {
      _recording = true;
      _recordingStartedAt = DateTime.now();
      _recordedEvents.clear();
      _recordSeq = 0;
      _recordingSessionId = 'live-${DateTime.now().millisecondsSinceEpoch}';
      _phoneHitCandidates = 0;
      _firmwareEventCount = 0;
      _rollingPeakAccel = 0;
      _rollingPeakGyro = 0;
      _recentEventMs.clear();
      _liveEvents.clear();
    });
  }

  Future<void> _sendDeviceCommand(int op) async {
    final device = _device;
    if (device == null) return;
    final services = await device.discoverServices();
    BluetoothCharacteristic? ctrl;
    for (final s in services) {
      for (final c in s.characteristics) {
        if (c.uuid == Guid('00000004-5044-4c45-8000-000000000000')) { ctrl = c; break; }
      }
      if (ctrl != null) break;
    }
    if (ctrl == null) throw Exception('Transfer control characteristic not found');
    final payload = Uint8List(32);
    payload[0] = op; // 0x10=start, 0x11=stop
    await ctrl.write(payload, withoutResponse: false);
  }

  Future<void> _startDeviceSession() async {
    try {
      await _sendDeviceCommand(0x10);
      if (!mounted) return;
      ScaffoldMessenger.of(context).showSnackBar(const SnackBar(content: Text('Device session started (recording on NRF).')));
    } catch (e) {
      if (!mounted) return;
      ScaffoldMessenger.of(context).showSnackBar(SnackBar(content: Text('Start session failed: $e')));
    }
  }

  Future<void> _stopDeviceSession() async {
    try {
      await _sendDeviceCommand(0x11);
      if (!mounted) return;
      ScaffoldMessenger.of(context).showSnackBar(const SnackBar(content: Text('Device session stopped. Use Sync Center to sync & view report.')));
    } catch (e) {
      if (!mounted) return;
      ScaffoldMessenger.of(context).showSnackBar(SnackBar(content: Text('Stop session failed: $e')));
    }
  }

  Future<void> _stopAndOpenReport() async {
    final endedAt = DateTime.now();
    final start = _recordingStartedAt ?? endedAt;
    final recordedEvents = List<CandidateEvent>.unmodifiable(_recordedEvents);
    final session = Session(
      sessionUuid: _recordingSessionId,
      deviceId: _device?.remoteId.str ?? 'live-device',
      playerId: 'local-player',
      setupId: 'live-setup',
      sport: 'paddle',
      startMonoMs: 0,
      endMonoMs: endedAt.difference(start).inMilliseconds,
      wallClockAnchor: start,
      firmwareVersion: 'live-ble-capture',
      protocolVersion: 'live-v0',
      schemaVersion: 0,
      eventCount: recordedEvents.length,
      expectedBytes: 0,
      digest: 'live-local-unverified',
      integrityStatus: 'live_capture_unverified',
      syncState: SessionSyncState.committed,
      sensorConfig: const {'source': 'live_ble', 'capture': 'phone_live_stream'},
      qualitySummary: {
        'note': 'Recorded from real live BLE stream on phone; metrics are deterministic/proxy and DRAFT (not validated).',
        'eventCount': recordedEvents.length,
      },
    );
    await _sessionRepository.saveCommittedSession(session);
    await _sessionRepository.saveCandidateEvents(recordedEvents);
    setState(() {
      _recording = false;
    });
    await _loadLastSession();
    // Best-effort real upload to backend (no fake data). Safe if server is down.
    try {
      final report = await SessionReportBuilder(sessionRepository: _sessionRepository).build(session.sessionUuid);
      if (report != null) {
        final upload = PaddleUploadService(
          client: PaddleApiClient(config: const PaddleApiConfig(baseUrl: 'http://127.0.0.1:8000')),
        );
        await upload.uploadSessionSummary(report, events: recordedEvents);
        upload.client.close();
      }
    } catch (_) {}
    if (!mounted) return;
    await Navigator.of(context).push(MaterialPageRoute<void>(
      builder: (_) => SessionReportScreen(
        sessionUuid: session.sessionUuid,
        sessionRepository: _sessionRepository,
        syncArtifactRepository: widget.syncArtifactRepository,
        title: 'Live Session Report',
      ),
    ));
  }
  @override
  Widget build(BuildContext context) {
    final elapsed = _recordingStartedAt == null ? 0 : DateTime.now().difference(_recordingStartedAt!).inSeconds;
    final hits = math.max(_firmwareEventCount, _phoneHitCandidates);
    final eventsPerMin = elapsed > 0 ? (hits / (elapsed / 60.0)) : 0.0;
    final intensity = DeterministicMetrics.intensityProxyFor(
      peakAccelMg: _rollingPeakAccel,
      peakGyroMdps: _rollingPeakGyro,
      durationMs: 100,
    );
    final connected = _device != null && _dataChar != null;
    final liveMetrics = DeterministicMetrics.fromEvents(_recording ? _recordedEvents : _liveEvents);

    return Scaffold(
      appBar: AppBar(
        title: const Text('Session'),
        actions: [
          IconButton(
            tooltip: 'Refresh last session',
            onPressed: _loadLastSession,
            icon: const Icon(Icons.refresh),
          ),
        ],
      ),
      body: ListView(
        padding: const EdgeInsets.all(16),
        children: [
          _deviceCard(connected),
          const SizedBox(height: 12),
          _captureControls(connected, elapsed),
          if (_recording) ...[
            const SizedBox(height: 12),
            _recordingBanner(elapsed),
          ],
          const SizedBox(height: 16),
          Wrap(crossAxisAlignment: WrapCrossAlignment.center, spacing: 6, runSpacing: 4, children: [
            const ApexSectionLabel('Performance'),
            Container(width: 8, height: 8, decoration: BoxDecoration(shape: BoxShape.circle, color: connected ? Colors.greenAccent : Colors.orangeAccent)),
            Text(connected ? 'live' : 'synced/offline', style: Theme.of(context).textTheme.bodySmall),
          ]),
          const SizedBox(height: 8),
          Text(
            'Computed from real sensor data. Ball-hit candidates are IMU+sound threshold crossings (DRAFT), not validated ball-contact truth.',
            style: Theme.of(context).textTheme.bodySmall,
          ),
          const SizedBox(height: 10),
          _liveMetricGrid(hits, eventsPerMin, intensity, liveMetrics),
          const SizedBox(height: 16),
          const ApexSectionLabel('Last session summary'),
          const SizedBox(height: 8),
          if (_loadingLast)
            const Padding(
              padding: EdgeInsets.all(24),
              child: Center(child: CircularProgressIndicator()),
            )
          else if (_lastSession == null)
            _emptyState(
              icon: Icons.sports_tennis,
              title: 'No sessions yet',
              body: 'Connect your paddle, start a live capture, and stop to save a real session. Your summary will appear here.',
            )
          else
            _lastSessionCard(_lastSession!, _lastMetrics),
          const SizedBox(height: 16),
          const ApexSectionLabel('Live signal (real)'),
          const SizedBox(height: 8),
          _liveSignalCard(),
          const SizedBox(height: 16),
          _rawImuCard(),
          if (_lastError.isNotEmpty) ...[
            const SizedBox(height: 12),
            Text(_lastError, style: const TextStyle(color: Colors.redAccent)),
          ],
        ],
      ),
    );
  }

  Widget _deviceCard(bool connected) {
    final color = connected ? ApexTheme.accentSecondary : ApexTheme.textBody;
    return ApexCard(
      child: Column(
        crossAxisAlignment: CrossAxisAlignment.start,
        children: [
          Wrap(
            crossAxisAlignment: WrapCrossAlignment.center,
            spacing: 8,
            runSpacing: 8,
            children: [
              Row(mainAxisSize: MainAxisSize.min, children: [
                Container(width: 10, height: 10, decoration: BoxDecoration(color: color, shape: BoxShape.circle)),
                const SizedBox(width: 8),
                Text('Paddle sensor', style: Theme.of(context).textTheme.titleMedium),
              ]),
              _pill(connected ? 'CONNECTED' : 'NOT CONNECTED', color),
            ],
          ),
          const SizedBox(height: 8),
          Text(_status, style: Theme.of(context).textTheme.bodySmall),
          const SizedBox(height: 4),
          Text(
            connected
                ? 'Device: ${_device?.platformName ?? targetName} • packets $_packets'
                : 'Target: $targetName. Connect to stream real IMU/mic data.',
            style: Theme.of(context).textTheme.bodySmall,
          ),
        ],
      ),
    );
  }

  Widget _captureControls(bool connected, int elapsed) {
    final bool needsSync = _deviceSessionActive && !connected;
    final String label;
    final IconData icon;
    if (_deviceSessionActive && connected) {
      label = 'End Session & Sync';
      icon = Icons.stop_circle;
    } else if (needsSync) {
      label = 'Connect & Sync';
      icon = Icons.sync;
    } else {
      label = 'Connect & Start Session';
      icon = Icons.play_circle_fill;
    }
    return Column(
      crossAxisAlignment: CrossAxisAlignment.start,
      children: [
        SizedBox(
          width: double.infinity,
          child: FilledButton.icon(
            key: const Key('dashboard-primary-action'),
            onPressed: _busy ? null : (_deviceSessionActive ? _oneTapEndSyncView : _oneTapConnectSyncStart),
            icon: Icon(icon),
            label: Text(_busy ? _phase : label),
          ),
        ),
        const SizedBox(height: 8),
        Row(
          children: [
            Expanded(child: Text(_phase, style: Theme.of(context).textTheme.bodySmall, overflow: TextOverflow.ellipsis, maxLines: 2)),
          ],
        ),
        const SizedBox(height: 4),
        Wrap(spacing: 8, runSpacing: 4, crossAxisAlignment: WrapCrossAlignment.center, children: [
          const Text('IMU+Sound', style: TextStyle(fontSize: 12)),
          SizedBox(height: 28, child: FittedBox(child: Switch(key: const Key('dashboard-imu-sound-switch'), value: _requireImuAndSound, onChanged: (v) => setState(() => _requireImuAndSound = v)))),
          const SizedBox(width: 8),
          const Text('Duration', style: TextStyle(fontSize: 12)),
          DropdownButton<int>(
            key: const Key('dashboard-session-duration'),
            value: _sessionDurationMinutes,
            isDense: true,
            items: const [30,60,90,120,150,180].map((m) => DropdownMenuItem(value: m, child: Text('${m}m'))).toList(),
            onChanged: (v) { if (v != null) setState(() => _sessionDurationMinutes = v); },
          ),
        ]),
      ],
    );
  }

  Widget _recordingBanner(int elapsed) {
    return Container(
      key: const Key('dashboard-recording-banner'),
      padding: const EdgeInsets.all(12),
      decoration: BoxDecoration(
        color: Colors.red.withValues(alpha: 0.10),
        borderRadius: BorderRadius.circular(12),
        border: Border.all(color: Colors.redAccent.withValues(alpha: 0.4)),
      ),
      child: Row(
        children: [
          const Icon(Icons.fiber_manual_record, color: Colors.redAccent, size: 18),
          const SizedBox(width: 8),
          Expanded(
            child: Text(
              'Recording live session • ${elapsed}s • ${_recordedEvents.length} hit candidates captured',
              style: const TextStyle(fontWeight: FontWeight.w600),
            ),
          ),
        ],
      ),
    );
  }

  Widget _liveMetricGrid(int hits, double eventsPerMin, double intensity, DeterministicMetrics m) {
    // "Performance / hits / momentum / speed" mapped to real computed metrics.
    return LayoutBuilder(builder: (context, c) {
      final w = (c.maxWidth - 12) / 2;
      return Wrap(
        spacing: 12,
        runSpacing: 12,
        children: [
          _metricTile(width: w, label: 'HITS', value: '$hits', hint: 'candidates (DRAFT)', color: ApexTheme.accentSecondary),
          _metricTile(width: w, label: 'SPEED', value: eventsPerMin.toStringAsFixed(1), hint: 'events/min', color: ApexTheme.accentPrimary),
          _metricTile(width: w, label: 'MOMENTUM', value: intensity.toStringAsFixed(2), hint: 'intensity proxy', color: const Color(0xFFFF7A45)),
          _metricTile(width: w, label: 'PERFORMANCE', value: m.avgPeakAccelMg.toStringAsFixed(0), hint: 'avg peak accel (mg)', color: const Color(0xFF7DD3FC)),
        ],
      );
    });
  }

  Widget _lastSessionCard(Session session, DeterministicMetrics m) {
    final hasData = m.candidateCount > 0;
    return ApexCard(
      child: Column(
        crossAxisAlignment: CrossAxisAlignment.start,
        children: [
          Row(
            children: [
              Expanded(child: Text('Last session', style: Theme.of(context).textTheme.titleMedium)),
              TextButton(
                onPressed: () {
                  Navigator.of(context).push(MaterialPageRoute<void>(
                    builder: (_) => SessionReportScreen(
                      sessionUuid: session.sessionUuid,
                      sessionRepository: _sessionRepository,
                      syncArtifactRepository: widget.syncArtifactRepository,
                    ),
                  ));
                },
                child: const Text('View report'),
              ),
            ],
          ),
          Text(
            session.sessionUuid,
            style: Theme.of(context).textTheme.bodySmall,
            maxLines: 1,
            overflow: TextOverflow.ellipsis,
          ),
          const SizedBox(height: 4),
          Text(
            'Sync: ${session.syncState.name} • Integrity: ${session.integrityStatus}',
            style: Theme.of(context).textTheme.bodySmall,
          ),
          const SizedBox(height: 12),
          if (!hasData)
            Text(
              'Session saved, but no hit candidates were recorded. Metrics will appear when real events are captured.',
              style: Theme.of(context).textTheme.bodySmall,
            )
          else
            LayoutBuilder(builder: (context, c) {
              final w = (c.maxWidth - 12) / 2;
              return Wrap(
                spacing: 12,
                runSpacing: 12,
                children: [
                  _metricTile(width: w, label: 'HITS', value: '${m.candidateCount}', hint: 'candidates', color: ApexTheme.accentSecondary),
                  _metricTile(width: w, label: 'SPEED', value: m.eventsPerMinute.toStringAsFixed(1), hint: 'events/min', color: ApexTheme.accentPrimary),
                  _metricTile(width: w, label: 'MOMENTUM', value: m.avgIntensityProxy.toStringAsFixed(2), hint: 'avg intensity proxy', color: const Color(0xFFFF7A45)),
                  _metricTile(width: w, label: 'PERFORMANCE', value: m.maxPeakAccelMg.toStringAsFixed(0), hint: 'max peak accel (mg)', color: const Color(0xFF7DD3FC)),
                ],
              );
            }),
          const SizedBox(height: 10),
          Wrap(
            spacing: 8,
            runSpacing: 8,
            children: [
              _miniStat('Duration', m.elapsedMs > 0 ? '${(m.elapsedMs / 1000).toStringAsFixed(1)} s' : 'n/a'),
              _miniStat('Avg interval', m.avgInterEventMs > 0 ? '${m.avgInterEventMs.toStringAsFixed(0)} ms' : 'n/a'),
              _miniStat('Consistency', m.candidateCount > 1 ? '${m.peakAccelStdDevMg.toStringAsFixed(0)} mg σ' : 'n/a'),
            ],
          ),
        ],
      ),
    );
  }
  Widget _liveSignalCard() {
    final accelMag = math.sqrt((_axMg ?? 0) * (_axMg ?? 0) + (_ayMg ?? 0) * (_ayMg ?? 0) + (_azMg ?? 0) * (_azMg ?? 0)).toDouble();
    final gyroMag = math.sqrt((_gxMdps ?? 0) * (_gxMdps ?? 0) + (_gyMdps ?? 0) * (_gyMdps ?? 0) + (_gzMdps ?? 0) * (_gzMdps ?? 0)).toDouble();
    return ApexCard(
      child: Column(
        crossAxisAlignment: CrossAxisAlignment.start,
        children: [
          _bar('Accel magnitude', accelMag, 4000, ApexTheme.accentSecondary, 'mg'),
          _bar('Gyro magnitude', gyroMag, 500000, ApexTheme.accentPrimary, 'mdps'),
          _bar('RMS accel (rolling)', _rollingRmsAccel, 4000, const Color(0xFF7DD3FC), 'mg'),
          _bar('RMS gyro (rolling)', _rollingRmsGyro, 500000, const Color(0xFFC084FC), 'mdps'),
          _bar('Jerk proxy', _rollingJerkProxy, 2000, const Color(0xFFFF7A45), 'mg'),
          _bar('Mic level (RMS)', _micRms.toDouble(), 255, ApexTheme.accentSecondary, 'u8'),
          _bar('Mic peak', _micPeak.toDouble(), 8000, ApexTheme.accentPrimary, 'raw'),
          const SizedBox(height: 8),
          Text(
            'Packets: $_packets • Seq: ${_seq ?? '-'} • Last event: ${_lastEventAt?.toLocal().toIso8601String() ?? '-'}',
            style: Theme.of(context).textTheme.bodySmall,
          ),
          Text(
            'Last packet: ${_lastPacketAt?.toLocal().toIso8601String() ?? '-'}',
            style: Theme.of(context).textTheme.bodySmall,
          ),
        ],
      ),
    );
  }

  Widget _rawImuCard() {
    Widget m(String label, String value) => SizedBox(
          width: 150,
          child: Padding(
            padding: const EdgeInsets.only(bottom: 8),
            child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
              Text(label, style: Theme.of(context).textTheme.bodySmall),
              const SizedBox(height: 2),
              Text(value, style: const TextStyle(fontWeight: FontWeight.w700)),
            ]),
          ),
        );
    return ApexCard(
      child: Column(
        crossAxisAlignment: CrossAxisAlignment.start,
        children: [
          Text('Raw IMU (real stream)', style: Theme.of(context).textTheme.titleMedium),
          const SizedBox(height: 8),
          Wrap(children: [
            m('Accel X (mg)', '${_axMg ?? '-'}'),
            m('Gyro X (mdps)', '${_gxMdps ?? '-'}'),
            m('Accel Y (mg)', '${_ayMg ?? '-'}'),
            m('Gyro Y (mdps)', '${_gyMdps ?? '-'}'),
            m('Accel Z (mg)', '${_azMg ?? '-'}'),
            m('Gyro Z (mdps)', '${_gzMdps ?? '-'}'),
            m('Device ms', '${_ms ?? '-'}'),
            m('Mic confirmed', '$_micConfirmedCount'),
          ]),
        ],
      ),
    );
  }

  Widget _bar(String label, double value, double max, Color color, String unit) {
    final frac = max <= 0 ? 0.0 : (value / max).clamp(0.0, 1.0);
    return Padding(
      padding: const EdgeInsets.symmetric(vertical: 4),
      child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
        Row(children: [
          Expanded(child: Text(label, style: Theme.of(context).textTheme.bodySmall)),
          Text('${value.toStringAsFixed(0)} $unit', style: Theme.of(context).textTheme.bodySmall),
        ]),
        const SizedBox(height: 4),
        ClipRRect(
          borderRadius: BorderRadius.circular(6),
          child: LinearProgressIndicator(
            value: frac,
            minHeight: 8,
            color: color,
            backgroundColor: color.withValues(alpha: 0.12),
          ),
        ),
      ]),
    );
  }

  Widget _metricTile({required double width, required String label, required String value, required String hint, required Color color}) {
    return Container(
      width: width.clamp(140, 260),
      padding: const EdgeInsets.all(14),
      decoration: BoxDecoration(
        color: ApexTheme.surfaceElevated,
        borderRadius: BorderRadius.circular(14),
        border: Border.all(color: color.withValues(alpha: 0.25)),
      ),
      child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
        Text(label, style: Theme.of(context).textTheme.labelMedium?.copyWith(color: ApexTheme.textBody, fontSize: 10, letterSpacing: 0.8)),
        const SizedBox(height: 6),
        Text(value, style: Theme.of(context).textTheme.headlineSmall?.copyWith(color: color, fontWeight: FontWeight.w800)),
        const SizedBox(height: 2),
        Text(hint, style: Theme.of(context).textTheme.bodySmall),
      ]),
    );
  }

  Widget _miniStat(String label, String value) {
    return Container(
      padding: const EdgeInsets.symmetric(horizontal: 10, vertical: 8),
      decoration: BoxDecoration(
        color: ApexTheme.surfaceElevated,
        borderRadius: BorderRadius.circular(10),
        border: Border.all(color: ApexTheme.border),
      ),
      child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
        Text(label.toUpperCase(), style: Theme.of(context).textTheme.labelSmall?.copyWith(color: ApexTheme.textBody, fontSize: 9)),
        const SizedBox(height: 2),
        Text(value, style: Theme.of(context).textTheme.bodyMedium?.copyWith(fontWeight: FontWeight.w700, color: ApexTheme.textHeader)),
      ]),
    );
  }

  Widget _pill(String text, Color color) {
    return Container(
      padding: const EdgeInsets.symmetric(horizontal: 8, vertical: 4),
      decoration: BoxDecoration(
        color: color.withValues(alpha: 0.12),
        borderRadius: BorderRadius.circular(999),
        border: Border.all(color: color.withValues(alpha: 0.3)),
      ),
      child: Text(text, style: TextStyle(color: color, fontSize: 10, fontWeight: FontWeight.w700)),
    );
  }

  Widget _emptyState({required IconData icon, required String title, required String body}) {
    return ApexCard(
      child: Padding(
        padding: const EdgeInsets.symmetric(vertical: 12),
        child: Column(
          children: [
            Icon(icon, size: 40, color: ApexTheme.textBody),
            const SizedBox(height: 10),
            Text(title, style: Theme.of(context).textTheme.titleMedium),
            const SizedBox(height: 6),
            Text(body, textAlign: TextAlign.center, style: Theme.of(context).textTheme.bodySmall),
          ],
        ),
      ),
    );
  }
}
