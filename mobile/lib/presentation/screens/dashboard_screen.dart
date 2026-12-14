import 'dart:async';
import 'dart:io';
import 'dart:math' as math;
import 'dart:typed_data';

import 'package:flutter/material.dart';
import 'package:flutter_blue_plus/flutter_blue_plus.dart';

import '../../analysis/deterministic_metrics.dart';
import '../../analysis/session_report_builder.dart';
import '../../domain/entities/candidate_event.dart';
import '../../domain/entities/raw_sync_artifact.dart';
import '../../domain/entities/session.dart';
import '../../protocol/session_file_v0.dart';
import '../../domain/repositories/session_repository.dart';
import '../../domain/repositories/sync_artifact_repository.dart';
import '../../sync/ble_gatt_transport_adapter.dart';
import '../../sync/flutter_blue_plus_gatt_client.dart';
import '../../sync/sync_chunk.dart';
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

class PaddleSessionSettings {
  static bool requireImuAndSound = true;
  static int sessionDurationMinutes = 120;
}

class _SyncOutcome {
  const _SyncOutcome({required this.ok, required this.message, this.syncedSessions = 0, this.syncedEvents = 0});
  final bool ok;
  final String message;
  final int syncedSessions;
  final int syncedEvents;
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
  bool _connecting = false;
  bool _busy = false;
  bool _deviceSessionActive = false;
  String _phase = 'Ready';
  DateTime? _deviceSessionStartedAt;
  int get _sessionDurationMinutes => PaddleSessionSettings.sessionDurationMinutes;
  DateTime? _lastPacketAt;


  int _confirmedHits = 0; // type-2 packets (device IMU+sound confirmed)
  String _storageWarning = '';
  Timer? _storageTimer;
  static const int _deviceStorageCapBytes = 1536 * 1024; // QSPI region on device
  final List<CandidateEvent> _confirmedEvents = []; // device window features per confirmed hit

  int _aboveCount = 0;
  int _cooldown = 0;
  static const int _accelThresholdMg = 2500; // DRAFT/TBD
  static const int _gyroThresholdMdps = 250000; // DRAFT/TBD
  static const int _minSamplesAbove = 2;
  static const int _cooldownSamples = 25; // ~0.5s at 50Hz
  bool get _requireImuAndSound => PaddleSessionSettings.requireImuAndSound;

  final List<double> _accelMagHistory = <double>[];
  final List<double> _gyroMagHistory = <double>[];
  final List<int> _recentEventMs = <int>[];
  double _rollingPeakAccel = 0;
  double _rollingPeakGyro = 0;
  double? _lastAccelMag;

  final List<CandidateEvent> _recordedEvents = <CandidateEvent>[];
  final List<CandidateEvent> _liveEvents = <CandidateEvent>[];
  int _recordSeq = 0;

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
    _storageTimer?.cancel();
    _notifySub?.cancel();
    _connSub?.cancel();
    _scanSub?.cancel();
    _device?.disconnect();
    super.dispose();
  }

  void _setPhase(String phase) {
    if (!mounted) return;
    setState(() => _phase = phase);
  }

  Future<void> _refreshStorageWarning() async {
    final device = _device;
    if (device == null) return;
    try {
      final gatt = FlutterBluePlusGattClient(device: device);
      final entries = await gatt.readSessionIndex(deviceId: device.remoteId.str);
      var maxBytes = 0;
      for (final e in entries) {
        final bl = e.byteLength ?? 0;
        if (bl > maxBytes) maxBytes = bl;
      }
      final pct = (_deviceStorageCapBytes <= 0) ? 0 : (maxBytes * 100 ~/ _deviceStorageCapBytes);
      if (!mounted) return;
      setState(() {
        _storageWarning = pct >= 80
            ? 'Paddle storage $pct% full — connect & sync soon so data is not lost when it fills.'
            : '';
      });
    } catch (_) {
      // Best effort only; never disrupt the session flow.
    }
  }

  Future<_SyncOutcome> _syncPendingFromDevice({bool deleteAfterCommit = true}) async {
    final device = _device;
    if (device == null) {
      return const _SyncOutcome(ok: false, message: 'Not connected to device.');
    }
    _setPhase('Checking device for saved sessions...');
    final gatt = FlutterBluePlusGattClient(device: device);
    final transport = BleGattTransportAdapter(gattClient: gatt);
    final deviceId = device.remoteId.str;
    List<String> remoteIds = const <String>[];
    try {
      remoteIds = await transport.listRemoteSessionIds(deviceId: deviceId);
    } catch (e) {
      final msg = 'Could not read session list from device. ${_friendlyBleError(e)}';
      _setPhase(msg);
      return _SyncOutcome(ok: false, message: msg);
    }
    unawaited(_refreshStorageWarning());
    if (remoteIds.isEmpty) {
      const msg = 'No saved session found on device. Record a session on the paddle, then sync.';
      _setPhase(msg);
      return const _SyncOutcome(ok: true, message: msg, syncedSessions: 0, syncedEvents: 0);
    }

    var syncedSessions = 0;
    var syncedEvents = 0;
    for (var si = 0; si < remoteIds.length; si++) {
      final sid = remoteIds[si];
      final shortId = sid.length > 8 ? sid.substring(0, 8) : sid;
      _setPhase('Syncing session ${si + 1}/${remoteIds.length} ($shortId)...');
      Uint8List merged = Uint8List(0);
      int nextOffset = 0;
      bool sawLast = false;
      for (int i = 0; i < 2048; i++) {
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
            _setPhase('Syncing $shortId: ${merged.length} bytes received...');
          }
          if (chunk.isLast) { sawLast = true; break; }
          if (chunk.data.isEmpty) break;
        } catch (e) {
          _setPhase('Sync stopped at ${merged.length} bytes: ${_friendlyBleError(e)}');
          break;
        }
      }
      if (merged.isEmpty) {
        continue;
      }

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
        _setPhase('Processing ${merged.length} bytes from $shortId...');
        final decoded = SessionFileV0Draft.parse(merged);
        final events = <CandidateEvent>[];
        for (final e in decoded.events) {
          final peakAccel = e.peakAccelXyzRaw.isNotEmpty ? e.peakAccelXyzRaw.map((v) => v.abs()).reduce(math.max) : 0;
          final peakGyro = e.peakGyroXyzRaw.isNotEmpty ? e.peakGyroXyzRaw.map((v) => v.abs()).reduce(math.max) : 0;
          final rmsA = e.accelRmsXyzRaw.isNotEmpty ? e.accelRmsXyzRaw[0] : 0;
          final rmsG = e.gyroRmsXyzRaw.isNotEmpty ? e.gyroRmsXyzRaw[0] : 0;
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
              'rms_accel_mg': rmsA,
              'rms_gyro_mdps': rmsG,
              'peak_jerk_proxy': e.peakJerkProxyRaw,
              'mic_peak': e.audioEnvelopePeakRaw,
              'mic_rms_proxy': e.audioTransientBandEnergyRaw,
              'mic_confirmed': (e.audioEnvelopePeakRaw >= 2500),
              'peak_accel_mag_mg': peakAccel,
              'peak_gyro_mag_mdps': peakGyro,
              'intensity_proxy': DeterministicMetrics.intensityProxyFor(
                peakAccelMg: peakAccel.toDouble(),
                peakGyroMdps: peakGyro.toDouble(),
                durationMs: e.totalDurationMs.toDouble(),
              ),
            },
          ));
        }
        final header = decoded.header;
        // Honest hit count: only IMU+sound confirmed events (when the
        // setting is on). Raw session bytes remain in the saved artifact.
        final hitEvents = _requireImuAndSound
            ? events.where((e) => e.decodedFeatures['mic_confirmed'] == true).toList()
            : events;
        final durEvents = hitEvents.isNotEmpty ? hitEvents : events;
        final durationMs = durEvents.isEmpty ? 0 : (durEvents.last.startMs + durEvents.last.durationMs - durEvents.first.startMs);
        final session = Session(
          sessionUuid: sid,
          deviceId: deviceId,
          playerId: 'local-player',
          setupId: 'ble-sync',
          sport: 'paddle',
          startMonoMs: header?.sessionStartUnixMs ?? 0,
          endMonoMs: ((header?.sessionStartUnixMs ?? 0) > 0)
              ? (header!.sessionStartUnixMs + durationMs)
              : null,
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
            'startedUnixMs': header?.sessionStartUnixMs ?? 0,
            'durationMs': durationMs,
            'eventCount': events.length,
            'frames': decoded.frames.length,
            'crcPlaceholderChecked': 'no',
          },
        );
        await _sessionRepository.saveCommittedSession(session);
        await _sessionRepository.saveCandidateEvents(hitEvents);
        syncedSessions++;
        syncedEvents += hitEvents.length;
        _setPhase('Saved session $shortId (${hitEvents.length} hits).');
      } catch (e) {
        _setPhase('Downloaded $shortId but could not read session file: $e');
        return _SyncOutcome(ok: false, message: 'Downloaded data but decode failed: $e', syncedSessions: syncedSessions, syncedEvents: syncedEvents);
      }

      if (deleteAfterCommit) {
        try {
          await transport.sendCommitAck(deviceId: deviceId, sessionId: sid);
        } catch (_) {
          // Best-effort; continue to delete attempt.
        }
        try {
          await transport.requestDeleteRemoteSession(deviceId: deviceId, sessionId: sid);
        } catch (_) {
          // Deletion is best-effort; data is already committed locally.
        }
      }
      if (!sawLast) {
        // Partial transfer; keep local data but report.
        _setPhase('Session $shortId sync may be incomplete (${merged.length} bytes).');
      }
    }

    await _loadLastSession();
    if (syncedSessions == 0) {
      const msg = 'Found device session entries, but no readable session data was downloaded.';
      _setPhase(msg);
      return const _SyncOutcome(ok: false, message: msg);
    }
    final msg = 'Synced $syncedSessions session(s), $syncedEvents hit(s).';
    _setPhase(msg);
    return _SyncOutcome(ok: true, message: msg, syncedSessions: syncedSessions, syncedEvents: syncedEvents);
  }

  String _friendlyBleError(Object e) {
    final s = e.toString();
    if (s.contains('GATT_ERROR') || s.contains('133') || s.contains('status=133')) {
      return 'Bluetooth read failed (GATT 133). Keep phone close, wait a moment, and tap again.';
    }
    if (s.contains('not connected') || s.contains('disconnect')) {
      return 'Bluetooth disconnected. Tap Connect & Sync and try again.';
    }
    return s;
  }

  Future<bool> _ensureConnected() async {
    if (_device != null && _dataChar != null) return true;
    // Clean stale state after BLE toggle/disconnect.
    await _cleanupConnection();
    Object? lastErr;
    for (var attempt = 1; attempt <= 3; attempt++) {
      try {
        _setPhase(attempt == 1 ? 'Scanning for $targetName...' : 'Retrying connection ($attempt/3)...');
        await _startScan();
        if (_device != null && _dataChar != null) return true;
        lastErr = 'Device not found';
      } catch (e) {
        lastErr = e;
        _setPhase('Connection attempt $attempt failed. Retrying...');
        await _cleanupConnection();
        await Future<void>.delayed(Duration(seconds: attempt));
      }
    }
    if (lastErr != null) {
      _lastError = '$lastErr';
      _status = 'Could not connect. Make sure paddle is on and nearby, then try again.';
    }
    return _device != null && _dataChar != null;
  }

  Future<void> _cleanupConnection() async {
    try { await _notifySub?.cancel(); } catch (_) {}
    _notifySub = null;
    try { await _connSub?.cancel(); } catch (_) {}
    _connSub = null;
    final d = _device;
    _device = null;
    _dataChar = null;
    if (d != null) {
      try { await d.disconnect(timeout: 5); } catch (_) {}
    }
    try { await FlutterBluePlus.stopScan(); } catch (_) {}
    // Give Android BLE stack a moment after disconnect/scan stop.
    await Future<void>.delayed(const Duration(milliseconds: 400));
  }

  Future<void> _oneTapConnectSyncStart() async {
    if (_busy) return;
    setState(() {
      _busy = true;
      _lastError = '';
      _phase = 'Connecting...';
    });
    try {
      final connected = await _ensureConnected();
      if (!connected || _device == null) {
        _setPhase('Device not found. Turn paddle on, keep it close, then try again.');
        return;
      }

      // Best-effort sync before starting a new session.
      final sync = await _syncPendingFromDevice(deleteAfterCommit: true);
      if (!sync.ok) {
        // Show sync issue but still allow starting a new session.
        if (mounted) {
          ScaffoldMessenger.of(context).showSnackBar(SnackBar(content: Text(sync.message)));
        }
      }

      _setPhase('Starting session on paddle...');
      final started = await _startDeviceSession();
      if (!started) {
        _setPhase('Connected, but could not start session. Check Bluetooth and try again.');
        return;
      }
      _deviceSessionStartedAt = DateTime.now();
      _confirmedHits = 0;
      _confirmedEvents.clear();
      _liveEvents.clear();
      _recordedEvents.clear();
      _recentEventMs.clear();
      _rollingPeakAccel = 0;
      _rollingPeakGyro = 0;
      _storageTimer?.cancel();
      _storageTimer = Timer.periodic(const Duration(seconds: 30), (_) {
        unawaited(_refreshStorageWarning());
      });
      unawaited(_refreshStorageWarning());
      _sessionTimer?.cancel();
      _sessionTimer = Timer(Duration(minutes: _sessionDurationMinutes), () {
        if (mounted && _deviceSessionActive && !_busy) {
          _oneTapEndSyncView();
        }
      });
      if (!mounted) return;
      setState(() {
        _deviceSessionActive = true;
        _phase = 'Session active (recording on device, ${_sessionDurationMinutes}m max)';
      });
    } catch (e) {
      _setPhase('Error: $e');
    } finally {
      if (mounted) setState(() => _busy = false);
    }
  }

  Future<void> _oneTapEndSyncView() async {
    _sessionTimer?.cancel();
    _storageTimer?.cancel();
    if (_busy) return;
    setState(() {
      _busy = true;
      _lastError = '';
      _phase = 'Connecting for sync...';
    });
    try {
      final connected = await _ensureConnected();
      if (!connected || _device == null) {
        _setPhase('Device not found. Bring phone near paddle and tap Connect & Sync.');
        return;
      }

      // Stop session if still connected (best effort).
      _setPhase('Stopping session on paddle...');
      final stopped = await _stopDeviceSession();
      if (!stopped) {
        // Continue to sync anyway; session may already be stopped.
        _setPhase('Stop command not confirmed. Trying to sync saved data...');
      } else {
        await Future<void>.delayed(const Duration(milliseconds: 700));
      }

      _setPhase('Syncing session data...');
      final sync = await _syncPendingFromDevice(deleteAfterCommit: true);
      if (!sync.ok) {
        _setPhase(sync.message);
        return;
      }

      _setPhase('Processing analytics...');
      await _loadLastSession();
      if (!mounted) return;
      setState(() {
        _deviceSessionActive = false;
        _deviceSessionStartedAt = null;
        // Session is committed on the phone now: drop phone-side live
        // buffers so the cards show the synced session, not stale live data.
        _liveEvents.clear();
        _recordedEvents.clear();
        _confirmedEvents.clear();
        _confirmedHits = 0;
        _phase = sync.syncedSessions > 0
            ? 'Synced ${sync.syncedSessions} session(s). Ready.'
            : 'No saved session found on device. Ready.';
      });

      final sessions = await _sessionRepository.listSessions();
      if (sessions.isNotEmpty && sync.syncedSessions > 0) {
        final latest = sessions.last;
        if (!mounted) return;
        await Navigator.of(context).push(MaterialPageRoute<void>(
          builder: (_) => SessionReportScreen(
            sessionUuid: latest.sessionUuid,
            sessionRepository: _sessionRepository,
            syncArtifactRepository: widget.syncArtifactRepository,
            title: 'Session Report',
          ),
        ));
        await _loadLastSession();
      } else if (mounted && sync.syncedSessions == 0) {
        ScaffoldMessenger.of(context).showSnackBar(
          const SnackBar(content: Text('No saved session data found on the paddle. Record a session first.')),
        );
      }
    } catch (e) {
      _setPhase('Error: $e');
    } finally {
      if (mounted) setState(() => _busy = false);
    }
  }

  Future<void> _startScan() async {
    setState(() {
      _lastError = '';
      _status = 'Scanning for $targetName...';
    });
    try {
      if (Platform.isAndroid) {
        // ignore: deprecated_member_use
        await FlutterBluePlus.turnOn();
      }
    } catch (_) {}
    // Wait for adapter after BLE toggle.
    try {
      await FlutterBluePlus.adapterState
          .where((s) => s == BluetoothAdapterState.on)
          .first
          .timeout(const Duration(seconds: 8));
    } catch (_) {}
    await Future<void>.delayed(const Duration(milliseconds: 500));

    await _scanSub?.cancel();
    final completer = Completer<BluetoothDevice?>();
    _scanSub = FlutterBluePlus.scanResults.listen((results) async {
      for (final r in results) {
        final name = r.device.platformName.isNotEmpty
            ? r.device.platformName
            : r.advertisementData.advName;
        final advertisesService = r.advertisementData.serviceUuids.contains(serviceUuid);
        if (name == targetName || advertisesService) {
          if (!completer.isCompleted) completer.complete(r.device);
          try { await FlutterBluePlus.stopScan(); } catch (_) {}
          break;
        }
      }
    });

    try {
      await FlutterBluePlus.startScan(timeout: const Duration(seconds: 12));
    } catch (e) {
      await _scanSub?.cancel();
      if (mounted) setState(() { _lastError = '$e'; _status = 'Scan failed'; });
      rethrow;
    }

    BluetoothDevice? found;
    try {
      found = await completer.future.timeout(const Duration(seconds: 12), onTimeout: () => null);
    } catch (_) {
      found = null;
    }
    try { await FlutterBluePlus.stopScan(); } catch (_) {}
    await _scanSub?.cancel();

    if (found != null) {
      _setPhase('Found $targetName. Connecting...');
      await _connect(found);
    } else {
      if (mounted) {
        setState(() {
          _status = 'Scan finished. Device not found.';
        });
      }
    }
  }

  Future<void> _connect(BluetoothDevice device) async {
    if (_connecting) return;
    setState(() {
      _connecting = true;
      _status = 'Connecting to ${device.platformName.isNotEmpty ? device.platformName : targetName}...';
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
            } else if (!_busy) {
              _phase = 'Disconnected.';
            }
          }
        });
      });
      try {
        await device.connect(license: License.nonprofit, timeout: const Duration(seconds: 12), autoConnect: false);
      } catch (e) {
        // If already connected, continue.
        final s = e.toString().toLowerCase();
        if (!s.contains('already')) rethrow;
      }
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
        throw Exception('Live data characteristic not found ($dataCharUuid)');
      }
      _dataChar = dataChar;
      await dataChar.setNotifyValue(true);
      _notifySub?.cancel();
      _notifySub = dataChar.lastValueStream.listen(_onData);
      if (mounted) {
        setState(() {
          _status = 'Connected. Ready.';
          if (!_deviceSessionActive && !_busy) _phase = 'Connected. Ready.';
        });
      }
    } catch (e) {
      if (mounted) {
        setState(() {
          _lastError = '$e';
          _status = 'Connection failed';
          _dataChar = null;
        });
      }
      rethrow;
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
      // Device-confirmed event packet: window features computed on-device.
      // Live metrics use these SAME features/formulas as synced events so
      // live and synced numbers agree.
      final durMs = _u16le(value, 3);
      final accelPeakMag = _u16le(value, 5);
      final gyroPeakMag = _u16le(value, 7);
      final accelRmsMag = _u16le(value, 9);
      final nowMs = DateTime.now().millisecondsSinceEpoch;
      final evt = CandidateEvent(
        deviceId: _device?.remoteId.str ?? 'unknown-device',
        sessionUuid: 'live-device-session',
        eventSeq: _confirmedEvents.length,
        startMs: nowMs - durMs,
        durationMs: durMs,
        schemaVersion: 0,
        qualityFlags: value.length > 19 ? value[19] : 0,
        crcOk: true,
        rawBytes: Uint8List(0),
        decodedFeatures: {
          'peak_accel_x_mg': accelPeakMag,
          'peak_accel_y_mg': 0,
          'peak_accel_z_mg': 0,
          'peak_gyro_x_mdps': gyroPeakMag,
          'peak_gyro_y_mdps': 0,
          'peak_gyro_z_mdps': 0,
          'rms_accel_mg': accelRmsMag,
          'intensity_proxy': DeterministicMetrics.intensityProxyFor(
            peakAccelMg: accelPeakMag.toDouble(),
            peakGyroMdps: gyroPeakMag.toDouble(),
            durationMs: durMs.toDouble(),
          ),
          'mic_confirmed': true,
          'source': 'device_type2',
        },
      );
      setState(() {
        _confirmedHits++; // one per device-confirmed (IMU+sound) event packet
        _confirmedEvents.add(evt);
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
    if (_cooldown > 0) {
      _cooldown--;
      _aboveCount = 0;
    } else if (above) {
      _aboveCount++;
      if (_aboveCount >= _minSamplesAbove) {
        final micConfirmedNow = micRms >= 25; // DRAFT threshold
        if (_requireImuAndSound && !micConfirmedNow) {
          _aboveCount = 0;
          _cooldown = _cooldownSamples;
        } else {
          _cooldown = _cooldownSamples;
          _aboveCount = 0;
          _recentEventMs.add(ms);
          if (_recentEventMs.length > 200) _recentEventMs.removeAt(0);
          final event = CandidateEvent(
            deviceId: _device?.remoteId.str ?? 'unknown-device',
            sessionUuid: _deviceSessionActive ? 'live-device-session' : 'live-window',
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
          if (_deviceSessionActive) {
            _recordedEvents.add(event);
          }
        }
      }
    } else {
      _aboveCount = 0;
    }

    if (!mounted) return;
    setState(() {
      _lastPacketAt = DateTime.now();
      _rollingPeakAccel = math.max(_rollingPeakAccel, accelMag);
      _rollingPeakGyro = math.max(_rollingPeakGyro, gyroMag);
    });
  }

  Future<void> _sendDeviceCommand(int op) async {
    final device = _device;
    if (device == null) throw Exception('Not connected');
    BluetoothCharacteristic? ctrl;
    final services = await device.discoverServices();
    for (final s in services) {
      for (final c in s.characteristics) {
        if (c.uuid == Guid('00000004-5044-4c45-8000-000000000000')) {
          ctrl = c;
          break;
        }
      }
      if (ctrl != null) break;
    }
    if (ctrl == null) throw Exception('Control characteristic not found. Reconnect and try again.');
    final payload = Uint8List(32);
    payload[0] = op; // 0x10=start, 0x11=stop
    if (op == 0x10) {
      // Device has no wall clock: send phone unix time (LE u64 at bytes 4..11)
      // so the persisted session header carries a real start timestamp.
      final unixMs = DateTime.now().millisecondsSinceEpoch;
      for (var i = 0; i < 8; i++) {
        payload[4 + i] = (unixMs >> (8 * i)) & 0xFF;
      }
    }
    await ctrl.write(payload, withoutResponse: false);
  }

  Future<bool> _startDeviceSession() async {
    try {
      await _sendDeviceCommand(0x10);
      if (!mounted) return true;
      ScaffoldMessenger.of(context).showSnackBar(const SnackBar(content: Text('Session started on paddle.')));
      return true;
    } catch (e) {
      if (!mounted) return false;
      _lastError = 'Start session failed: $e';
      ScaffoldMessenger.of(context).showSnackBar(SnackBar(content: Text('Start session failed: ${_friendlyBleError(e)}')));
      return false;
    }
  }

  Future<bool> _stopDeviceSession() async {
    try {
      await _sendDeviceCommand(0x11);
      if (!mounted) return true;
      ScaffoldMessenger.of(context).showSnackBar(const SnackBar(content: Text('Session stopped. Syncing data...')));
      return true;
    } catch (e) {
      if (!mounted) return false;
      _lastError = 'Stop session failed: $e';
      ScaffoldMessenger.of(context).showSnackBar(SnackBar(content: Text('Stop session failed: ${_friendlyBleError(e)}')));
      return false;
    }
  }

  @override
  Widget build(BuildContext context) {
    final connected = _device != null && _dataChar != null;
    final liveWindowStartedAt = _deviceSessionStartedAt ?? _lastPacketAt;
    final elapsedSec = (!connected || liveWindowStartedAt == null)
        ? 0
        : DateTime.now().difference(liveWindowStartedAt).inSeconds;
    final liveHits = _confirmedHits;
    final liveEventsPerMin = elapsedSec > 0 ? (liveHits / (elapsedSec / 60.0)) : 0.0;
    final liveIntensity = DeterministicMetrics.intensityProxyFor(
      peakAccelMg: _rollingPeakAccel,
      peakGyroMdps: _rollingPeakGyro,
      durationMs: 100,
    );
    final hasLiveData = connected && _deviceSessionActive;
    final liveMetrics = _confirmedEvents.isNotEmpty
        ? DeterministicMetrics.fromEvents(_confirmedEvents)
        : DeterministicMetrics.fromEvents(_recordedEvents.isNotEmpty ? _recordedEvents : _liveEvents);
    final hasUnsyncedLive = !hasLiveData && (_recordedEvents.isNotEmpty || _liveEvents.isNotEmpty);
    final fallbackMetrics = hasUnsyncedLive ? liveMetrics : _lastMetrics;
    final displayIsLive = hasLiveData;
    final displayHits = hasLiveData ? liveHits : (hasUnsyncedLive ? _confirmedHits : _lastMetrics.candidateCount);
    final displayRate = hasLiveData
        ? (_confirmedEvents.length >= 2 ? liveMetrics.eventsPerMinute : liveEventsPerMin)
        : fallbackMetrics.eventsPerMinute;
    final displayIntensity = hasLiveData
        ? (liveMetrics.avgIntensityProxy > 0 ? liveMetrics.avgIntensityProxy : liveIntensity)
        : fallbackMetrics.avgIntensityProxy;
    final displayPerformance = hasLiveData ? liveMetrics.performanceScore : fallbackMetrics.performanceScore;

    final primaryAction = _primaryAction(connected);

    return Scaffold(
      appBar: AppBar(
        title: const Text('Session'),
        actions: [
          IconButton(
            tooltip: 'Refresh',
            onPressed: _busy ? null : _loadLastSession,
            icon: const Icon(Icons.refresh),
          ),
        ],
      ),
      body: ListView(
        padding: const EdgeInsets.all(16),
        children: [
          _deviceCard(connected),
          const SizedBox(height: 12),
          _captureControls(primaryAction),
          if (_deviceSessionActive) ...[
            const SizedBox(height: 12),
            _sessionBanner(elapsedSec),
          ],
          const SizedBox(height: 16),
          Wrap(crossAxisAlignment: WrapCrossAlignment.center, spacing: 6, runSpacing: 4, children: [
            const ApexSectionLabel('Performance'),
            Container(width: 8, height: 8, decoration: BoxDecoration(shape: BoxShape.circle, color: displayIsLive ? Colors.greenAccent : Colors.orangeAccent)),
            Text(displayIsLive ? 'live' : 'synced/offline', style: Theme.of(context).textTheme.bodySmall),
          ]),
          const SizedBox(height: 8),
          Text(
            displayIsLive
                ? 'Live from real sensor data. Hit count uses IMU + sound confirmation.'
                : (hasUnsyncedLive
                    ? 'Showing unsynced live data from this phone session. Connect & Sync to save device session.'
                    : 'Showing your last synced session. Connect and sync to update.'),
            style: Theme.of(context).textTheme.bodySmall,
          ),
          const SizedBox(height: 10),
          _metricGrid(
            isLive: displayIsLive,
            hits: displayHits,
            rate: displayRate,
            intensity: displayIntensity,
            performance: displayPerformance,
          ),
          const SizedBox(height: 16),
          const ApexSectionLabel('Last synced session'),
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
              body: 'Connect your paddle, start a session, play, then tap End Session & Sync.',
            )
          else
            _lastSessionCard(_lastSession!, _lastMetrics),
          if (_lastError.isNotEmpty) ...[
            const SizedBox(height: 12),
            Text(_lastError, style: const TextStyle(color: Colors.redAccent)),
          ],
        ],
      ),
    );
  }

  _PrimaryAction _primaryAction(bool connected) {
    if (_busy) {
      return _PrimaryAction(label: _phase, icon: Icons.hourglass_top, onPressed: null, color: ApexTheme.accentPrimary);
    }
    if (_deviceSessionActive) {
      return _PrimaryAction(
        label: connected ? 'End Session & Sync' : 'Connect & Sync',
        icon: connected ? Icons.stop_circle : Icons.sync,
        onPressed: _oneTapEndSyncView,
        color: connected ? const Color(0xFFFF7A45) : ApexTheme.accentPrimary,
      );
    }
    // Generic labels: the tap syncs any pending device session first,
    // then starts a new one. "Connect & Start" was misleading after
    // relaunch when the pending sync is the point of the tap.
    return _PrimaryAction(
      label: connected ? 'Start Session' : 'Connect & Sync',
      icon: connected ? Icons.play_circle_fill : Icons.sync,
      onPressed: _oneTapConnectSyncStart,
      color: connected ? ApexTheme.accentSecondary : ApexTheme.accentPrimary,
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
                ? 'Device: ${_device?.platformName.isNotEmpty == true ? _device!.platformName : targetName}'
                : 'Target: $targetName. Turn paddle on and keep phone nearby.',
            style: Theme.of(context).textTheme.bodySmall,
          ),
          if (_storageWarning.isNotEmpty) ...[
            const SizedBox(height: 6),
            Text(
              _storageWarning,
              style: Theme.of(context).textTheme.bodySmall?.copyWith(color: const Color(0xFFFFB020), fontWeight: FontWeight.w600),
            ),
          ],
        ],
      ),
    );
  }

  Widget _captureControls(_PrimaryAction action) {
    return Column(
      crossAxisAlignment: CrossAxisAlignment.start,
      children: [
        SizedBox(
          width: double.infinity,
          child: FilledButton.icon(
            key: const Key('dashboard-primary-action'),
            onPressed: action.onPressed,
            style: FilledButton.styleFrom(backgroundColor: action.color, foregroundColor: Colors.black),
            icon: _busy
                ? const SizedBox(width: 18, height: 18, child: CircularProgressIndicator(strokeWidth: 2, color: Colors.black))
                : Icon(action.icon),
            label: Text(action.label, maxLines: 2, overflow: TextOverflow.ellipsis),
          ),
        ),
        const SizedBox(height: 8),
        Text(_phase, style: Theme.of(context).textTheme.bodySmall),
        if (_busy) ...[
          const SizedBox(height: 8),
          const LinearProgressIndicator(minHeight: 3),
        ],
      ],
    );
  }

  Widget _sessionBanner(int elapsedSec) {
    final mins = elapsedSec ~/ 60;
    final secs = elapsedSec % 60;
    final time = '${mins.toString().padLeft(2, '0')}:${secs.toString().padLeft(2, '0')}';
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
              'Session active on paddle • $time • $_confirmedHits hits detected',
              style: const TextStyle(fontWeight: FontWeight.w600),
            ),
          ),
        ],
      ),
    );
  }

  Widget _metricGrid({required bool isLive, required int hits, required double rate, required double intensity, required double performance}) {
    return LayoutBuilder(builder: (context, c) {
      final w = c.maxWidth >= 340 ? (c.maxWidth - 12) / 2 : c.maxWidth;
      return Wrap(
        spacing: 12,
        runSpacing: 12,
        children: [
          _metricTile(width: w, label: 'HITS', value: '$hits', hint: 'IMU+sound confirmed hits', color: ApexTheme.accentSecondary, isLive: isLive),
          _metricTile(width: w, label: 'SWING RATE', value: rate.toStringAsFixed(1), hint: 'swings/min', color: ApexTheme.accentPrimary, isLive: isLive),
          _metricTile(width: w, label: 'INTENSITY', value: intensity.toStringAsFixed(1), hint: 'effort score', color: const Color(0xFFFF7A45), isLive: isLive),
          _metricTile(width: w, label: 'PERFORMANCE', value: performance.toStringAsFixed(0), hint: 'session score (0-100)', color: const Color(0xFF7DD3FC), isLive: isLive),
        ],
      );
    });
  }

  String _sessionWhenLine(Session session) {
    final startedMs = (session.qualitySummary['startedUnixMs'] as int?) ?? session.startMonoMs;
    final durMs = (session.qualitySummary['durationMs'] as int?) ??
        ((session.endMonoMs != null && startedMs > 0) ? session.endMonoMs! - startedMs : 0);
    final started = startedMs > 0 ? DateTime.fromMillisecondsSinceEpoch(startedMs) : null;
    final date = started == null ? 'unknown' : _fmtSessionDate(started);
    return 'Started: $date • Duration: ${_fmtDuration(durMs)}';
  }

  String _fmtSessionDate(DateTime dt) {
    const months = ['Jan', 'Feb', 'Mar', 'Apr', 'May', 'Jun', 'Jul', 'Aug', 'Sep', 'Oct', 'Nov', 'Dec'];
    var h = dt.hour % 12;
    if (h == 0) h = 12;
    final ampm = dt.hour < 12 ? 'AM' : 'PM';
    final mm = dt.minute.toString().padLeft(2, '0');
    return '${dt.day} ${months[dt.month - 1]} ${dt.year}, $h:$mm $ampm';
  }

  String _fmtDuration(int ms) {
    if (ms <= 0) return '0:00';
    final totalSec = ms ~/ 1000;
    final h = totalSec ~/ 3600;
    final m = (totalSec % 3600) ~/ 60;
    final sec = totalSec % 60;
    final ss = sec.toString().padLeft(2, '0');
    return h > 0 ? '$h:${m.toString().padLeft(2, '0')}:$ss' : '$m:$ss';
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
          const SizedBox(height: 2),
          Text(
            _sessionWhenLine(session),
            style: Theme.of(context).textTheme.bodySmall,
          ),
          const SizedBox(height: 12),
          if (!hasData)
            Text(
              'Session saved, but no hits were detected. Check sensor placement and IMU+sound settings.',
              style: Theme.of(context).textTheme.bodySmall,
            )
          else
            LayoutBuilder(builder: (context, c) {
              final w = c.maxWidth >= 320 ? (c.maxWidth - 12) / 2 : c.maxWidth;
              return Wrap(
                spacing: 12,
                runSpacing: 12,
                children: [
                  _metricTile(width: w, label: 'HITS', value: '${m.candidateCount}', hint: 'detected swings', color: ApexTheme.accentSecondary, isLive: false),
                  _metricTile(width: w, label: 'SWING RATE', value: m.eventsPerMinute.toStringAsFixed(1), hint: 'swings/min', color: ApexTheme.accentPrimary, isLive: false),
                  _metricTile(width: w, label: 'INTENSITY', value: m.avgIntensityProxy.toStringAsFixed(1), hint: 'avg effort', color: const Color(0xFFFF7A45), isLive: false),
                  _metricTile(width: w, label: 'PERFORMANCE', value: m.performanceScore.toStringAsFixed(0), hint: 'score (0-100, DRAFT)', color: const Color(0xFF7DD3FC), isLive: false),
                ],
              );
            }),
          const SizedBox(height: 10),
          Wrap(
            spacing: 8,
            runSpacing: 8,
            children: [
              _miniStat('Duration', m.elapsedMs > 0 ? _fmtDurationMs(m.elapsedMs) : 'n/a'),
              _miniStat('Avg interval', m.avgInterEventMs > 0 ? '${(m.avgInterEventMs / 1000).toStringAsFixed(2)} s' : 'n/a'),
              _miniStat('Consistency', m.candidateCount > 1 ? '${m.consistencyScore.toStringAsFixed(0)}/100' : 'n/a'),
            ],
          ),
        ],
      ),
    );
  }

  String _fmtDurationMs(int ms) {
    final s = (ms / 1000).round();
    final m = s ~/ 60;
    final sec = s % 60;
    if (m <= 0) return '${s}s';
    return '${m}m ${sec}s';
  }

  Widget _metricTile({required double width, required String label, required String value, required String hint, required Color color, bool? isLive}) {
    return SizedBox(
      width: width,
      child: Container(
        padding: const EdgeInsets.all(14),
        decoration: BoxDecoration(
          color: ApexTheme.surfaceElevated,
          borderRadius: BorderRadius.circular(14),
          border: Border.all(color: color.withValues(alpha: 0.25)),
        ),
        child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
          Row(children: [
            Expanded(child: Text(label, style: Theme.of(context).textTheme.labelMedium?.copyWith(color: ApexTheme.textBody, fontSize: 10, letterSpacing: 0.8), overflow: TextOverflow.ellipsis)),
            if (isLive != null) ...[
              Container(width: 6, height: 6, decoration: BoxDecoration(shape: BoxShape.circle, color: isLive ? Colors.greenAccent : Colors.orangeAccent)),
              const SizedBox(width: 4),
              Text(isLive ? 'live' : 'synced', style: const TextStyle(fontSize: 9, color: ApexTheme.textBody)),
            ],
          ]),
          const SizedBox(height: 6),
          Text(value, style: Theme.of(context).textTheme.headlineSmall?.copyWith(color: color, fontWeight: FontWeight.w800)),
          const SizedBox(height: 2),
          Text(hint, style: Theme.of(context).textTheme.bodySmall),
        ]),
      ),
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

class _PrimaryAction {
  const _PrimaryAction({required this.label, required this.icon, required this.onPressed, required this.color});
  final String label;
  final IconData icon;
  final VoidCallback? onPressed;
  final Color color;
}
