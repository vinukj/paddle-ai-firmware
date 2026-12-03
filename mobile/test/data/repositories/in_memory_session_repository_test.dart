import 'dart:typed_data';

import 'package:flutter_test/flutter_test.dart';
import 'package:paddle_mobile/data/repositories/in_memory_session_repository.dart';
import 'package:paddle_mobile/domain/entities/candidate_event.dart';
import 'package:paddle_mobile/domain/entities/session.dart';

Session _session(String uuid, {int startMonoMs = 1000}) {
  return Session(
    sessionUuid: uuid,
    deviceId: 'dev-1',
    playerId: 'player-1',
    setupId: 'setup-1',
    sport: 'padel',
    startMonoMs: startMonoMs,
    firmwareVersion: 'fw0',
    protocolVersion: 'p0',
    schemaVersion: 0,
    eventCount: 0,
    expectedBytes: 0,
    digest: 'digest-$uuid',
    integrityStatus: 'verified',
    syncState: SessionSyncState.committed,
  );
}

CandidateEvent _event({
  required String sessionUuid,
  required int seq,
  String deviceId = 'dev-1',
}) {
  return CandidateEvent(
    deviceId: deviceId,
    sessionUuid: sessionUuid,
    eventSeq: seq,
    startMs: seq * 100,
    durationMs: 50,
    schemaVersion: 0,
    qualityFlags: 0,
    crcOk: true,
    rawBytes: Uint8List.fromList(<int>[seq & 0xFF]),
  );
}

void main() {
  group('InMemorySessionRepository', () {
    test('saves and retrieves sessions by uuid', () async {
      final repo = InMemorySessionRepository();
      final session = _session('s1');

      await repo.saveCommittedSession(session);

      expect(await repo.getSession('s1'), same(session));
      expect(await repo.getSession('missing'), isNull);
    });

    test('lists sessions sorted by start then uuid', () async {
      final repo = InMemorySessionRepository();
      await repo.saveCommittedSession(_session('s2', startMonoMs: 200));
      await repo.saveCommittedSession(_session('s1', startMonoMs: 100));
      await repo.saveCommittedSession(_session('s0', startMonoMs: 100));

      final sessions = await repo.listSessions();

      expect(sessions.map((s) => s.sessionUuid), ['s0', 's1', 's2']);
    });

    test('saves and lists candidate events by session in sequence order', () async {
      final repo = InMemorySessionRepository();
      await repo.saveCandidateEvents(<CandidateEvent>[
        _event(sessionUuid: 's1', seq: 2),
        _event(sessionUuid: 's1', seq: 1),
        _event(sessionUuid: 's2', seq: 1),
      ]);

      final s1 = await repo.listCandidateEvents('s1');
      final s2 = await repo.listCandidateEvents('s2');

      expect(s1.map((e) => e.eventSeq), [1, 2]);
      expect(s2.map((e) => e.eventSeq), [1]);
    });

    test('dedupes candidate events by device/session/sequence', () async {
      final repo = InMemorySessionRepository();
      final first = _event(sessionUuid: 's1', seq: 7);
      final duplicate = _event(sessionUuid: 's1', seq: 7);

      await repo.saveCandidateEvents(<CandidateEvent>[first]);
      await repo.saveCandidateEvents(<CandidateEvent>[duplicate]);

      final events = await repo.listCandidateEvents('s1');
      expect(events, hasLength(1));
      expect(events.single, same(first));
    });
  });
}
