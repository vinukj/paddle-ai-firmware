import '../../domain/entities/candidate_event.dart';
import '../../domain/entities/session.dart';
import '../../domain/repositories/session_repository.dart';

/// Local persistence implementation placeholder.
///
/// TODO(M1): implement with selected SQLite stack (Drift/SQLite) after spike.
/// Requirements: transactions, migrations, immutable source event storage,
/// recomputable analysis rows, file refs for optional debug windows.
class LocalSessionRepository implements SessionRepository {
  @override
  Future<Session?> getSession(String sessionUuid) async {
    // TODO(M1): query by session UUID.
    throw UnimplementedError('Local DB not implemented; select DB after spike.');
  }

  @override
  Future<List<CandidateEvent>> listCandidateEvents(String sessionUuid) async {
    throw UnimplementedError('Local DB not implemented; select DB after spike.');
  }

  @override
  Future<List<Session>> listSessions() async {
    throw UnimplementedError('Local DB not implemented; select DB after spike.');
  }

  @override
  Future<void> saveCandidateEvents(List<CandidateEvent> events) async {
    throw UnimplementedError('Local DB not implemented; select DB after spike.');
  }

  @override
  Future<void> saveCommittedSession(Session session) async {
    throw UnimplementedError('Local DB not implemented; select DB after spike.');
  }
}
