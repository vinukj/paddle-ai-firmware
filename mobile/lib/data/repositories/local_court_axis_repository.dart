import 'dart:convert';
import 'dart:io';

import '../../domain/entities/device_hardware_state.dart';
import '../../domain/entities/pending_device_session.dart';
import '../../domain/entities/player_profile.dart';
import '../../domain/entities/racket_calibration.dart';
import '../../domain/entities/session_summary.dart';
import '../../domain/entities/user_feedback_correction.dart';
import '../../domain/repositories/court_axis_repository.dart';

/// File-backed local repository for CourtAxis-style records (DRAFT/TBD local stub).
/// Stores deterministic JSON files; no cloud, no synthetic data.
class LocalCourtAxisRepository implements CourtAxisRepository {
  // ignore: prefer_initializing_formals
  LocalCourtAxisRepository({required Directory baseDir}) : _baseDir = baseDir;

  final Directory _baseDir;

  Directory _dir(String name) => Directory('${_baseDir.path}/$name');

  String _safe(String id) {
    final s = id.replaceAll(RegExp(r'[^A-Za-z0-9._-]'), '_');
    return s.isEmpty ? '_' : s;
  }

  void _ensure(Directory dir) {
    if (!dir.existsSync()) dir.createSync(recursive: true);
  }

  static String _json(Object? value) => jsonEncode(_canon(value));

  static Object? _canon(Object? value) {
    if (value is Map) {
      final keys = value.keys.map((k) => k.toString()).toList()..sort();
      final out = <String, Object?>{};
      for (final k in keys) {
        final orig = value.keys.firstWhere((e) => e.toString() == k, orElse: () => k);
        out[k] = _canon(value[orig]);
      }
      return out;
    }
    if (value is List) return value.map(_canon).toList();
    return value;
  }

  Future<void> _write(Directory dir, String name, Map<String, Object?> map) async {
    _ensure(dir);
    File('${dir.path}/$name.json').writeAsStringSync(_json(map), flush: true);
  }

  Future<Map<String, dynamic>?> _read(Directory dir, String name) async {
    final file = File('${dir.path}/$name.json');
    if (!file.existsSync()) return null;
    final decoded = jsonDecode(file.readAsStringSync());
    if (decoded is Map<String, dynamic>) return decoded;
    if (decoded is Map) return decoded.cast<String, dynamic>();
    return null;
  }

  Future<List<Map<String, dynamic>>> _readAll(Directory dir) async {
    if (!dir.existsSync()) return const [];
    final out = <Map<String, dynamic>>[];
    for (final entity in dir.listSync().whereType<File>()) {
      if (!entity.path.endsWith('.json')) continue;
      final decoded = jsonDecode(entity.readAsStringSync());
      if (decoded is Map<String, dynamic>) {
        out.add(decoded);
      } else if (decoded is Map) {
        out.add(decoded.cast<String, dynamic>());
      }
    }
    return out;
  }

  @override
  Future<void> savePlayerProfile(PlayerProfile profile) async {
    await _write(_dir('player_profiles'), _safe(profile.id), profile.toJson());
  }

  @override
  Future<PlayerProfile?> getPlayerProfile(String id) async {
    final json = await _read(_dir('player_profiles'), _safe(id));
    return json == null ? null : PlayerProfile.fromJson(json);
  }

  @override
  Future<List<PlayerProfile>> listPlayerProfiles() async {
    final items = (await _readAll(_dir('player_profiles')))
        .map(PlayerProfile.fromJson)
        .toList()
      ..sort((a, b) => a.id.compareTo(b.id));
    return List<PlayerProfile>.unmodifiable(items);
  }

  @override
  Future<void> saveDeviceHardwareState(DeviceHardwareState state) async {
    await _write(_dir('device_hardware_states'), _safe(state.deviceId), state.toJson());
  }

  @override
  Future<DeviceHardwareState?> getDeviceHardwareState(String deviceId) async {
    final json = await _read(_dir('device_hardware_states'), _safe(deviceId));
    return json == null ? null : DeviceHardwareState.fromJson(json);
  }

  @override
  Future<void> saveRacketCalibration(RacketCalibration calibration) async {
    await _write(_dir('racket_calibrations'), _safe(calibration.calibrationId), calibration.toJson());
  }

  @override
  Future<RacketCalibration?> getRacketCalibration(String calibrationId) async {
    final json = await _read(_dir('racket_calibrations'), _safe(calibrationId));
    return json == null ? null : RacketCalibration.fromJson(json);
  }

  @override
  Future<List<RacketCalibration>> listRacketCalibrations({String? deviceId}) async {
    var items = (await _readAll(_dir('racket_calibrations')))
        .map(RacketCalibration.fromJson)
        .toList();
    if (deviceId != null) {
      items = items.where((e) => e.deviceId == deviceId).toList();
    }
    items.sort((a, b) => a.calibrationId.compareTo(b.calibrationId));
    return List<RacketCalibration>.unmodifiable(items);
  }

  @override
  Future<void> saveUserFeedbackCorrection(UserFeedbackCorrection correction) async {
    final dir = _dir('feedback_corrections/${_safe(correction.candidateEventKey)}');
    _ensure(dir);
    // Append-like by timestamp+label to avoid overwriting multiple corrections.
    final name = '${correction.createdAt.millisecondsSinceEpoch}_${_safe(correction.correctedLabel)}';
    File('${dir.path}/$name.json').writeAsStringSync(_json(correction.toJson()), flush: true);
  }

  @override
  Future<List<UserFeedbackCorrection>> listUserFeedbackCorrections(
    String candidateEventKey,
  ) async {
    final dir = _dir('feedback_corrections/${_safe(candidateEventKey)}');
    final items = (await _readAll(dir))
        .map(UserFeedbackCorrection.fromJson)
        .toList()
      ..sort((a, b) => a.createdAt.compareTo(b.createdAt));
    return List<UserFeedbackCorrection>.unmodifiable(items);
  }

  @override
  Future<void> savePendingDeviceSession(PendingDeviceSession pending) async {
    final name = '${_safe(pending.deviceId)}__${_safe(pending.sessionUuid)}';
    await _write(_dir('pending_device_sessions'), name, pending.toJson());
  }

  @override
  Future<PendingDeviceSession?> getPendingDeviceSession(
    String deviceId,
    String sessionUuid,
  ) async {
    final name = '${_safe(deviceId)}__${_safe(sessionUuid)}';
    final json = await _read(_dir('pending_device_sessions'), name);
    return json == null ? null : PendingDeviceSession.fromJson(json);
  }

  @override
  Future<List<PendingDeviceSession>> listPendingDeviceSessions({String? deviceId}) async {
    var items = (await _readAll(_dir('pending_device_sessions')))
        .map(PendingDeviceSession.fromJson)
        .toList();
    if (deviceId != null) {
      items = items.where((e) => e.deviceId == deviceId).toList();
    }
    items.sort((a, b) {
      final c = a.deviceId.compareTo(b.deviceId);
      if (c != 0) return c;
      return a.sessionUuid.compareTo(b.sessionUuid);
    });
    return List<PendingDeviceSession>.unmodifiable(items);
  }

  @override
  Future<void> saveSessionSummary(SessionSummary summary) async {
    await _write(_dir('session_summaries'), _safe(summary.sessionUuid), summary.toJson());
  }

  @override
  Future<SessionSummary?> getSessionSummary(String sessionUuid) async {
    final json = await _read(_dir('session_summaries'), _safe(sessionUuid));
    return json == null ? null : SessionSummary.fromJson(json);
  }
}
