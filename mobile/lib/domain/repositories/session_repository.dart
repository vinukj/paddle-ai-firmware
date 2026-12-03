import '../entities/candidate_event.dart';
import '../entities/session.dart';

/// Domain repository boundary. Implementations live in data/ and must preserve
/// immutable source observations; analysis is stored separately.
abstract interface class SessionRepository {
  Future<void> saveCommittedSession(Session session);
  Future<Session?> getSession(String sessionUuid);
  Future<List<Session>> listSessions();
  Future<void> saveCandidateEvents(List<CandidateEvent> events);
  Future<List<CandidateEvent>> listCandidateEvents(String sessionUuid);
  // TODO(M1): add transaction boundaries, dedupe by (device_id, session_id, event_sequence).
}
