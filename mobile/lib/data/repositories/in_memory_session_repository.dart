import '../../domain/entities/candidate_event.dart';
import '../../domain/entities/session.dart';
import '../../domain/repositories/session_repository.dart';

/// Simple in-memory [SessionRepository] for tests and local scaffolding.
///
/// Preserves immutable source observations by storing candidate events as-is
/// and deduplicating by (deviceId, sessionUuid, eventSeq).
/// TODO(M1): replace with transactional SQLite-backed implementation.
class InMemorySessionRepository implements SessionRepository {
  final Map<String, Session> _sessionsByUuid = <String, Session>{};
  final Map<String, CandidateEvent> _eventsByKey = <String, CandidateEvent>{};
  final Map<String, List<String>> _eventKeysBySession = <String, List<String>>{};

  @override
  Future<void> saveCommittedSession(Session session) async {
    _sessionsByUuid[session.sessionUuid] = session;
  }

  @override
  Future<Session?> getSession(String sessionUuid) async {
    return _sessionsByUuid[sessionUuid];
  }

  @override
  Future<List<Session>> listSessions() async {
    final sessions = _sessionsByUuid.values.toList()
      ..sort((a, b) {
        final byStart = a.startMonoMs.compareTo(b.startMonoMs);
        if (byStart != 0) return byStart;
        return a.sessionUuid.compareTo(b.sessionUuid);
      });
    return List<Session>.unmodifiable(sessions);
  }

  @override
  Future<void> saveCandidateEvents(List<CandidateEvent> events) async {
    for (final event in events) {
      final key = _eventDedupeKey(event);
      if (_eventsByKey.containsKey(key)) {
        continue;
      }
      _eventsByKey[key] = event;
      final keys = _eventKeysBySession.putIfAbsent(
        event.sessionUuid,
        () => <String>[],
      );
      keys.add(key);
    }
  }

  @override
  Future<List<CandidateEvent>> listCandidateEvents(String sessionUuid) async {
    final keys = _eventKeysBySession[sessionUuid] ?? const <String>[];
    final events = keys
        .map((key) => _eventsByKey[key])
        .whereType<CandidateEvent>()
        .toList()
      ..sort((a, b) => a.eventSeq.compareTo(b.eventSeq));
    return List<CandidateEvent>.unmodifiable(events);
  }

  static String _eventDedupeKey(CandidateEvent event) {
    return '${event.deviceId}:${event.sessionUuid}:${event.eventSeq}';
  }
}
