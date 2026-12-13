import 'dart:async';
import 'dart:io';
import 'dart:math' as math;
import 'dart:typed_data';

import 'package:flutter/material.dart';
import 'package:flutter_blue_plus/flutter_blue_plus.dart';

import '../../analysis/deterministic_metrics.dart';
import '../../analysis/session_report_builder.dart';
import '../../api/api_config.dart';
import '../../api/paddle_api_client.dart';
import '../../api/paddle_upload_service.dart';
import '../widgets/metrics_dashboard.dart';
import '../../data/repositories/local_session_repository.dart';
import '../../domain/entities/candidate_event.dart';
import '../../domain/entities/session.dart';
import '../../domain/repositories/session_repository.dart';
import 'session_report_screen.dart';

class LiveBleScreen extends StatefulWidget {
  const LiveBleScreen({super.key, this.sessionRepository});

  /// Real local persistence boundary. Defaults to a file-backed local repository
  /// (no seeded demo data).
  final SessionRepository? sessionRepository;

  @override
  State<LiveBleScreen> createState() => _LiveBleScreenState();
}

class _LiveBleScreenState extends State<LiveBleScreen> {
  static const String targetName = 'PaddleLive';
  static final Guid serviceUuid = Guid('00000001-5044-4c45-8000-000000000000');
  static final Guid dataCharUuid = Guid('00000007-5044-4c45-8000-000000000000'); // LIVE_STREAM (not session-file DATA_CHUNK)

  late final SessionRepository _sessionRepository;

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

  // Live sample (real)
  int? _ms;
  int? _axMg;
  int? _ayMg;
  int? _azMg;
  int? _gxMdps;
  int? _gyMdps;
  int? _gzMdps;
  int? _seq;

  // Firmware-reported event count (from type 2 packet)
  int _firmwareEventCount = 0;
  DateTime? _lastEventAt;
  int _micRms = 0;
  int _micPeak = 0;
  int _micConfirmedCount = 0;
  bool _lastMicConfirmed = false;

  // Phone-side deterministic detector (real-time, transparent)
  int _phoneHitCandidates = 0;
  int _aboveCount = 0;
  int _cooldown = 0;
  static const int _accelThresholdMg = 2500; // DRAFT/TBD
  static const int _gyroThresholdMdps = 250000; // DRAFT/TBD
  static const int _minSamplesAbove = 2;
  static const int _cooldownSamples = 25; // ~0.5s at 50Hz

  // Rolling metrics
  final List<double> _accelMagHistory = <double>[];
  final List<double> _gyroMagHistory = <double>[];
  final List<int> _recentEventMs = <int>[];
  double _rollingPeakAccel = 0;
  double _rollingPeakGyro = 0;
  double _rollingRmsAccel = 0;
  double _rollingRmsGyro = 0;
  double _rollingJerkProxy = 0;
  double? _lastAccelMag;

  // Session recording (real local session from live stream)
  bool _recording = false;
  DateTime? _recordingStartedAt;
  final List<CandidateEvent> _recordedEvents = <CandidateEvent>[];
  final List<CandidateEvent> _liveEvents = <CandidateEvent>[]; // rolling live window for metrics
  int _recordSeq = 0;

  @override
  void initState() {
    super.initState();
    _sessionRepository = widget.sessionRepository ??
        LocalSessionRepository(
          baseDir: Directory(
            '${Directory.systemTemp.path}/paddle_mobile_local_store/sessions',
          ),
        );
  }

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
          }
        });
      });
      await device.connect(license: License.free, timeout: const Duration(seconds: 12), autoConnect: false);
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
      // Backward compat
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

    // Phone-side candidate detector (deterministic, same idea as firmware)
    final above = ax.abs() >= _accelThresholdMg || ay.abs() >= _accelThresholdMg || az.abs() >= _accelThresholdMg ||
        gx.abs() >= _gyroThresholdMdps || gy.abs() >= _gyroThresholdMdps || gz.abs() >= _gyroThresholdMdps;
    var detected = false;
    if (_cooldown > 0) {
      _cooldown--;
      _aboveCount = 0;
    } else if (above) {
      _aboveCount++;
      if (_aboveCount >= _minSamplesAbove) {
        detected = true;
        _phoneHitCandidates++;
        _cooldown = _cooldownSamples;
        _aboveCount = 0;
        _recentEventMs.add(ms);
        if (_recentEventMs.length > 200) _recentEventMs.removeAt(0);
        _lastEventAt = DateTime.now();
        _lastMicConfirmed = micRms >= 25; // DRAFT threshold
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

    if (detected && !_recording) {
      // no-op: just count live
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

  String _recordingSessionId = 'live-session';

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
      sensorConfig: const {
        'source': 'live_ble',
        'capture': 'phone_live_stream',
      },
      qualitySummary: {
        'note':
            'Recorded from real live BLE stream on phone; metrics are deterministic/proxy and DRAFT (not validated).',
        'eventCount': recordedEvents.length,
      },
    );

    // Persist captured session/events locally through the real repository path.
    await _sessionRepository.saveCommittedSession(session);
    await _sessionRepository.saveCandidateEvents(recordedEvents);

    setState(() {
      _recording = false;
    });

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

    return Scaffold(
      appBar: AppBar(title: const Text('KINETIX // LIVE')),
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
          Wrap(spacing: 8, runSpacing: 8, children: [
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
            FilledButton.tonalIcon(
              onPressed: (_dataChar != null && !_recording) ? _startRecording : null,
              icon: const Icon(Icons.fiber_manual_record),
              label: const Text('Start session'),
            ),
            OutlinedButton.icon(
              onPressed: _recording ? _stopAndOpenReport : null,
              icon: const Icon(Icons.stop_circle),
              label: const Text('Stop & report'),
            ),
          ]),
          const SizedBox(height: 8),
          if (_recording)
            Card(
              color: Colors.red.withValues(alpha: 0.08),
              child: Padding(
                padding: const EdgeInsets.all(12),
                child: Text('Recording live session… ${elapsed}s • events captured: ${_recordedEvents.length}',
                    style: const TextStyle(fontWeight: FontWeight.w600)),
              ),
            ),
          const SizedBox(height: 12),
          Text('PADDLE METRICS // REAL-TIME', style: Theme.of(context).textTheme.titleMedium),
          const SizedBox(height: 4),
          Text('Ball-hit candidates = IMU impact/motion threshold crossings (DRAFT). Not validated ball-contact truth.',
              style: Theme.of(context).textTheme.bodySmall),
          const SizedBox(height: 8),
          Wrap(spacing: 12, runSpacing: 12, children: [
            _counter(context, 'Ball-hit candidates', '$hits', Icons.sports_tennis, Colors.teal,
                subtitle: 'fw $_firmwareEventCount / phone $_phoneHitCandidates'),
            _counter(context, 'Contact confirmed', '$_micConfirmedCount', Icons.graphic_eq, const Color(0xFF00F5D4),
                subtitle: _lastMicConfirmed ? 'IMU + MIC confirmed' : 'waiting for mic hit'),
            _counter(context, 'Events / min', eventsPerMin.toStringAsFixed(1), Icons.speed, Colors.orange),
            _counter(context, 'Intensity proxy', intensity.toStringAsFixed(2), Icons.local_fire_department, Colors.redAccent),
          ]),
          const SizedBox(height: 16),
          _liveBars(context),
          const SizedBox(height: 16),
          MetricsDashboard(
            metrics: DeterministicMetrics.fromEvents(_recording ? _recordedEvents : _liveEvents),
            title: _recording ? 'Live session metrics (recording)' : 'Live computed metrics (rolling)',
          ),
          const SizedBox(height: 16),
          Text('Live IMU (real stream)', style: Theme.of(context).textTheme.titleMedium),
          const SizedBox(height: 8),
          GridView.count(
            crossAxisCount: 2,
            shrinkWrap: true,
            physics: const NeverScrollableScrollPhysics(),
            childAspectRatio: 1.9,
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
              child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
                Text('Packets: $_packets  •  Seq: ${_seq ?? '-'}  •  Device ms: ${_ms ?? '-'}'),
                Text('Last packet: ${_lastPacketAt?.toIso8601String() ?? '-'}'),
                Text('Last event: ${_lastEventAt?.toIso8601String() ?? '-'}'),
                Text('Char: ${_dataChar?.uuid.str ?? '-'}'),
              ]),
            ),
          ),
        ],
      ),
    );
  }

  Widget _counter(BuildContext context, String label, String value, IconData icon, Color color, {String? subtitle}) {
    return SizedBox(
      width: 160,
      child: AnimatedContainer(
        duration: const Duration(milliseconds: 250),
        padding: const EdgeInsets.all(12),
        decoration: BoxDecoration(
          color: color.withValues(alpha: 0.08),
          borderRadius: BorderRadius.circular(12),
          border: Border.all(color: color.withValues(alpha: 0.25)),
        ),
        child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
          Icon(icon, color: color),
          const SizedBox(height: 6),
          TweenAnimationBuilder<double>(
            tween: Tween(begin: 0.96, end: 1),
            duration: const Duration(milliseconds: 200),
            builder: (context, s, child) => Transform.scale(scale: s, child: child),
            child: Text(value, style: Theme.of(context).textTheme.headlineSmall?.copyWith(fontWeight: FontWeight.bold)),
          ),
          Text(label, style: Theme.of(context).textTheme.bodySmall),
          if (subtitle != null) Text(subtitle, style: Theme.of(context).textTheme.labelSmall),
        ]),
      ),
    );
  }

  Widget _liveBars(BuildContext context) {
    Widget bar(String label, double value, double max, Color color, String unit) {
      final frac = max <= 0 ? 0.0 : (value / max).clamp(0.0, 1.0);
      return Padding(
        padding: const EdgeInsets.symmetric(vertical: 4),
        child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
          Row(children: [
            Expanded(child: Text(label, style: Theme.of(context).textTheme.bodySmall)),
            Text('${value.toStringAsFixed(0)} $unit', style: Theme.of(context).textTheme.bodySmall),
          ]),
          const SizedBox(height: 4),
          TweenAnimationBuilder<double>(
            tween: Tween(begin: 0, end: frac),
            duration: const Duration(milliseconds: 300),
            builder: (context, v, _) => ClipRRect(
              borderRadius: BorderRadius.circular(6),
              child: LinearProgressIndicator(value: v, minHeight: 10, color: color, backgroundColor: color.withValues(alpha: 0.12)),
            ),
          ),
        ]),
      );
    }

    final accelMag = math.sqrt((_axMg ?? 0) * (_axMg ?? 0) + (_ayMg ?? 0) * (_ayMg ?? 0) + (_azMg ?? 0) * (_azMg ?? 0)).toDouble();
    final gyroMag = math.sqrt((_gxMdps ?? 0) * (_gxMdps ?? 0) + (_gyMdps ?? 0) * (_gyMdps ?? 0) + (_gzMdps ?? 0) * (_gzMdps ?? 0)).toDouble();
    return Card(
      child: Padding(
        padding: const EdgeInsets.all(12),
        child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
          Text('Live signal (real)', style: Theme.of(context).textTheme.titleSmall),
          const SizedBox(height: 8),
          bar('Accel magnitude', accelMag, 4000, Colors.teal, 'mg'),
          bar('Gyro magnitude', gyroMag, 500000, Colors.indigo, 'mdps'),
          bar('RMS accel (rolling)', _rollingRmsAccel, 4000, Colors.blue, 'mg'),
          bar('RMS gyro (rolling)', _rollingRmsGyro, 500000, Colors.deepPurple, 'mdps'),
          bar('Jerk proxy', _rollingJerkProxy, 2000, Colors.orange, 'mg'),
          bar('Mic level (RMS)', _micRms.toDouble(), 255, const Color(0xFF00F5D4), 'u8'),
          bar('Mic peak', _micPeak.toDouble(), 8000, const Color(0xFF7C5CFF), 'raw'),
        ]),
      ),
    );
  }

  Widget _metric(String label, String value) {
    return Card(
      child: Padding(
        padding: const EdgeInsets.all(12),
        child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
          Text(label, style: Theme.of(context).textTheme.labelMedium),
          const SizedBox(height: 4),
          Text(value, style: Theme.of(context).textTheme.headlineSmall),
        ]),
      ),
    );
  }
}
