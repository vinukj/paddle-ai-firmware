import 'dart:convert';
import 'dart:io';

import '../../domain/entities/candidate_event.dart';
import '../../domain/entities/session.dart';
import '../../domain/repositories/session_repository.dart';

/// DRAFT/TBD: Simple durable file-backed [SessionRepository] using JSON files.
///
/// This is a temporary local stub toward future Drift/SQLite durability.
/// It intentionally does NOT use Drift/SQLite and does NOT claim SQL parity.
/// Stores one `<sessionUuid>.json` per session and one
/// `<sessionUuid>.events.json` per session's candidate events in [baseDir].
///
/// Notes (DRAFT/TBD):
/// - JSON encoding is deterministic (sorted keys, sorted set values).
/// - File names are sanitized for filesystem safety.
/// - Candidate events are deduped by (deviceId, sessionUuid, eventSeq),
///   matching the domain repository contract.
/// - No cloud upload; local files only.
class LocalSessionRepository implements SessionRepository {
  LocalSessionRepository({required this._baseDir});

  final Directory _baseDir;

  static const String _sessionsDirName = 'sessions';
  static const String _eventsDirName = 'candidate_events';

  Directory get _sessionsDir => Directory('${_baseDir.path}/$_sessionsDirName');
  Directory get _eventsDir => Directory('${_baseDir.path}/$_eventsDirName');

  String _safeFileName(String id) {
    final sanitized = id.replaceAll(RegExp(r'[^A-Za-z0-9._-]'), '_');
    if (sanitized.isEmpty) return '_';
    return sanitized;
  }

  File _sessionFile(String sessionUuid) =>
      File('${_sessionsDir.path}/${_safeFileName(sessionUuid)}.json');

  File _eventsFile(String sessionUuid) =>
      File('${_eventsDir.path}/${_safeFileName(sessionUuid)}.events.json');

  void _ensureDirs() {
    if (!_sessionsDir.existsSync()) {
      _sessionsDir.createSync(recursive: true);
    }
    if (!_eventsDir.existsSync()) {
      _eventsDir.createSync(recursive: true);
    }
  }

  /// Deterministic JSON string with recursively sorted object keys and
  /// sorted string-set representations.
  static String _deterministicJson(Object? value) {
    return jsonEncode(_canonicalize(value));
  }

  static Object? _canonicalize(Object? value) {
    if (value is Map) {
      final keys = value.keys.map((k) => k.toString()).toList()..sort();
      final out = <String, Object?>{};
      for (final key in keys) {
        // Find original key matching this string key.
        final originalKey = value.keys.firstWhere(
          (k) => k.toString() == key,
          orElse: () => key,
        );
        out[key] = _canonicalize(value[originalKey]);
      }
      return out;
    }
    if (value is List) {
      return value.map(_canonicalize).toList();
    }
    return value;
  }

  static Map<String, Object?> _sessionToJson(Session session) {
    final overflow = session.overflowIncompleteFlags.toList()..sort();
    return <String, Object?>{
      'deviceId': session.deviceId,
      'digest': session.digest,
      'endMonoMs': session.endMonoMs,
      'eventCount': session.eventCount,
      'expectedBytes': session.expectedBytes,
      'firmwareVersion': session.firmwareVersion,
      'integrityStatus': session.integrityStatus,
      'overflowIncompleteFlags': overflow,
      'playerId': session.playerId,
      'protocolVersion': session.protocolVersion,
      'qualitySummary': _canonicalize(session.qualitySummary),
      'schemaVersion': session.schemaVersion,
      'sensorConfig': _canonicalize(session.sensorConfig),
      'sessionUuid': session.sessionUuid,
      'setupId': session.setupId,
      'sport': session.sport,
      'startMonoMs': session.startMonoMs,
      'syncState': session.syncState.name,
      'wallClockAnchorMs': session.wallClockAnchor?.millisecondsSinceEpoch,
    };
  }

  static Session _sessionFromJson(Map<String, dynamic> json) {
    final overflowRaw = json['overflowIncompleteFlags'];
    final overflow = <String>{};
    if (overflowRaw is List) {
      for (final item in overflowRaw) {
        overflow.add(item as String);
      }
    }
    final qualityRaw = json['qualitySummary'];
    final sensorRaw = json['sensorConfig'];
    final wallClockMs = json['wallClockAnchorMs'];
    return Session(
      sessionUuid: json['sessionUuid'] as String,
      deviceId: json['deviceId'] as String,
      playerId: json['playerId'] as String,
      setupId: json['setupId'] as String,
      sport: json['sport'] as String,
      startMonoMs: (json['startMonoMs'] as num).toInt(),
      endMonoMs: (json['endMonoMs'] as num?)?.toInt(),
      wallClockAnchor: wallClockMs is num
          ? DateTime.fromMillisecondsSinceEpoch(wallClockMs.toInt())
          : null,
      firmwareVersion: json['firmwareVersion'] as String,
      protocolVersion: json['protocolVersion'] as String,
      schemaVersion: (json['schemaVersion'] as num).toInt(),
      eventCount: (json['eventCount'] as num).toInt(),
      expectedBytes: (json['expectedBytes'] as num).toInt(),
      digest: json['digest'] as String,
      integrityStatus: json['integrityStatus'] as String,
      syncState: SessionSyncState.values.byName(json['syncState'] as String),
      overflowIncompleteFlags: overflow,
      sensorConfig: Map<String, Object?>.from(
        (sensorRaw as Map?)?.cast<String, Object?>() ??
            const <String, Object?>{},
      ),
      qualitySummary: Map<String, Object?>.from(
        (qualityRaw as Map?)?.cast<String, Object?>() ??
            const <String, Object?>{},
      ),
    );
  }

  static Map<String, Object?> _eventToJson(CandidateEvent event) {
    return <String, Object?>{
      'crcOk': event.crcOk,
      'decodedFeatures': _canonicalize(event.decodedFeatures),
      'deviceId': event.deviceId,
      'durationMs': event.durationMs,
      'eventSeq': event.eventSeq,
      'qualityFlags': event.qualityFlags,
      'rawBytesBase64': base64Encode(event.rawBytes),
      'schemaVersion': event.schemaVersion,
      'sessionUuid': event.sessionUuid,
      'startMs': event.startMs,
    };
  }

  static CandidateEvent _eventFromJson(Map<String, dynamic> json) {
    final decodedFeaturesRaw = json['decodedFeatures'];
    return CandidateEvent(
      deviceId: json['deviceId'] as String,
      sessionUuid: json['sessionUuid'] as String,
      eventSeq: (json['eventSeq'] as num).toInt(),
      startMs: (json['startMs'] as num).toInt(),
      durationMs: (json['durationMs'] as num).toInt(),
      schemaVersion: (json['schemaVersion'] as num).toInt(),
      qualityFlags: (json['qualityFlags'] as num).toInt(),
      crcOk: json['crcOk'] as bool,
      rawBytes: base64Decode(json['rawBytesBase64'] as String),
      decodedFeatures: Map<String, Object?>.from(
        (decodedFeaturesRaw as Map?)?.cast<String, Object?>() ??
            const <String, Object?>{},
      ),
    );
  }

  static String _eventDedupeKey(CandidateEvent event) {
    return '${event.deviceId}:${event.sessionUuid}:${event.eventSeq}';
  }

  @override
  Future<void> saveCommittedSession(Session session) async {
    _ensureDirs();
    final file = _sessionFile(session.sessionUuid);
    file.writeAsStringSync(_deterministicJson(_sessionToJson(session)), flush: true);
  }

  @override
  Future<Session?> getSession(String sessionUuid) async {
    final file = _sessionFile(sessionUuid);
    if (!file.existsSync()) return null;
    final decoded = jsonDecode(file.readAsStringSync());
    if (decoded is! Map<String, dynamic>) {
      throw StateError('Invalid session JSON for $sessionUuid');
    }
    return _sessionFromJson(decoded);
  }

  @override
  Future<List<Session>> listSessions() async {
    if (!_sessionsDir.existsSync()) return const <Session>[];
    final sessions = <Session>[];
    for (final entity in _sessionsDir.listSync().whereType<File>()) {
      if (!entity.path.endsWith('.json')) continue;
      final decoded = jsonDecode(entity.readAsStringSync());
      if (decoded is! Map<String, dynamic>) continue;
      sessions.add(_sessionFromJson(decoded));
    }
    sessions.sort((a, b) {
      final byStart = a.startMonoMs.compareTo(b.startMonoMs);
      if (byStart != 0) return byStart;
      return a.sessionUuid.compareTo(b.sessionUuid);
    });
    return List<Session>.unmodifiable(sessions);
  }

  @override
  Future<void> saveCandidateEvents(List<CandidateEvent> events) async {
    if (events.isEmpty) return;
    _ensureDirs();
    // Group by sessionUuid; preserve dedupe contract across saves.
    final bySession = <String, List<CandidateEvent>>{};
    for (final event in events) {
      bySession.putIfAbsent(event.sessionUuid, () => <CandidateEvent>[]).add(event);
    }
    for (final entry in bySession.entries) {
      final sessionUuid = entry.key;
      final existing = await _readEventsFile(sessionUuid);
      final seen = <String>{for (final e in existing) _eventDedupeKey(e)};
      var changed = false;
      for (final event in entry.value) {
        final key = _eventDedupeKey(event);
        if (seen.contains(key)) continue;
        seen.add(key);
        existing.add(event);
        changed = true;
      }
      if (changed || !_eventsFile(sessionUuid).existsSync()) {
        _writeEventsFile(sessionUuid, existing);
      }
    }
  }

  Future<List<CandidateEvent>> _readEventsFile(String sessionUuid) async {
    final file = _eventsFile(sessionUuid);
    if (!file.existsSync()) return <CandidateEvent>[];
    final decoded = jsonDecode(file.readAsStringSync());
    if (decoded is! List) {
      throw StateError('Invalid candidate events JSON for $sessionUuid');
    }
    final events = <CandidateEvent>[];
    for (final item in decoded) {
      if (item is Map<String, dynamic>) {
        events.add(_eventFromJson(item));
      } else if (item is Map) {
        events.add(_eventFromJson(item.cast<String, dynamic>()));
      }
    }
    return events;
  }

  void _writeEventsFile(String sessionUuid, List<CandidateEvent> events) {
    final sorted = List<CandidateEvent>.from(events)
      ..sort((a, b) {
        final bySeq = a.eventSeq.compareTo(b.eventSeq);
        if (bySeq != 0) return bySeq;
        final byDevice = a.deviceId.compareTo(b.deviceId);
        if (byDevice != 0) return byDevice;
        return a.sessionUuid.compareTo(b.sessionUuid);
      });
    final jsonList = sorted.map(_eventToJson).toList();
    _eventsFile(sessionUuid)
        .writeAsStringSync(_deterministicJson(jsonList), flush: true);
  }

  @override
  Future<List<CandidateEvent>> listCandidateEvents(String sessionUuid) async {
    final events = await _readEventsFile(sessionUuid);
    events.sort((a, b) => a.eventSeq.compareTo(b.eventSeq));
    return List<CandidateEvent>.unmodifiable(events);
  }
}
