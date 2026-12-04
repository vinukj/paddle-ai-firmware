import 'dart:io';
import 'dart:typed_data';

import 'package:flutter_test/flutter_test.dart';
import 'package:paddle_mobile/data/repositories/local_session_repository.dart';
import 'package:paddle_mobile/domain/entities/candidate_event.dart';
import 'package:paddle_mobile/domain/entities/session.dart';

Session _session(
  String uuid, {
  int startMonoMs = 1000,
  SessionSyncState syncState = SessionSyncState.committed,
  Set<String> overflowIncompleteFlags = const <String>{},
  Map<String, Object?> sensorConfig = const <String, Object?>{},
  Map<String, Object?> qualitySummary = const <String, Object?>{},
}) {
  return Session(
    sessionUuid: uuid,
    deviceId: 'dev-1',
    playerId: 'player-1',
    setupId: 'setup-1',
    sport: 'padel',
    startMonoMs: startMonoMs,
    endMonoMs: startMonoMs + 5000,
    wallClockAnchor: DateTime.fromMillisecondsSinceEpoch(1700000000000),
    firmwareVersion: 'fw0',
    protocolVersion: 'p0',
    schemaVersion: 0,
    eventCount: 2,
    expectedBytes: 128,
    digest: 'digest-$uuid',
    integrityStatus: 'verified',
    syncState: syncState,
    overflowIncompleteFlags: overflowIncompleteFlags,
    sensorConfig: sensorConfig,
    qualitySummary: qualitySummary,
  );
}

CandidateEvent _event({
  required String sessionUuid,
  required int seq,
  String deviceId = 'dev-1',
  List<int> rawBytes = const <int>[1, 2, 3],
  Map<String, Object?> decodedFeatures = const <String, Object?>{},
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
    rawBytes: Uint8List.fromList(rawBytes),
    decodedFeatures: decodedFeatures,
  );
}

void main() {
  group('LocalSessionRepository (DRAFT/TBD JSON file-backed stub)', () {
    late Directory tempDir;
    late LocalSessionRepository repo;

    setUp(() {
      tempDir = Directory.systemTemp.createTempSync('paddle_local_session_');
      repo = LocalSessionRepository(baseDir: tempDir);
    });

    tearDown(() {
      if (tempDir.existsSync()) {
        tempDir.deleteSync(recursive: true);
      }
    });

    test('saves and retrieves sessions by uuid', () async {
      final session = _session(
        's1',
        overflowIncompleteFlags: const <String>{'overflow', 'incomplete'},
        sensorConfig: const <String, Object?>{'rateHz': 100},
        qualitySummary: const <String, Object?>{'snr': 12.5},
      );

      await repo.saveCommittedSession(session);
      final loaded = await repo.getSession('s1');

      expect(loaded, isNotNull);
      expect(loaded!.sessionUuid, 's1');
      expect(loaded.deviceId, 'dev-1');
      expect(loaded.playerId, 'player-1');
      expect(loaded.setupId, 'setup-1');
      expect(loaded.sport, 'padel');
      expect(loaded.startMonoMs, 1000);
      expect(loaded.endMonoMs, 6000);
      expect(loaded.wallClockAnchor, DateTime.fromMillisecondsSinceEpoch(1700000000000));
      expect(loaded.firmwareVersion, 'fw0');
      expect(loaded.protocolVersion, 'p0');
      expect(loaded.schemaVersion, 0);
      expect(loaded.eventCount, 2);
      expect(loaded.expectedBytes, 128);
      expect(loaded.digest, 'digest-s1');
      expect(loaded.integrityStatus, 'verified');
      expect(loaded.syncState, SessionSyncState.committed);
      expect(loaded.overflowIncompleteFlags, containsAll(<String>{'overflow', 'incomplete'}));
      expect(loaded.sensorConfig['rateHz'], 100);
      expect(loaded.qualitySummary['snr'], 12.5);
      expect(await repo.getSession('missing'), isNull);
    });

    test('lists sessions sorted by start then uuid', () async {
      await repo.saveCommittedSession(_session('s2', startMonoMs: 200));
      await repo.saveCommittedSession(_session('s1', startMonoMs: 100));
      await repo.saveCommittedSession(_session('s0', startMonoMs: 100));

      final sessions = await repo.listSessions();

      expect(sessions.map((s) => s.sessionUuid), ['s0', 's1', 's2']);
    });

    test('persists sessions across repository instances on same dir', () async {
      await repo.saveCommittedSession(_session('s1'));

      final repo2 = LocalSessionRepository(baseDir: tempDir);
      final loaded = await repo2.getSession('s1');
      final listed = await repo2.listSessions();

      expect(loaded, isNotNull);
      expect(loaded!.sessionUuid, 's1');
      expect(loaded.digest, 'digest-s1');
      expect(listed.map((s) => s.sessionUuid), ['s1']);
    });

    test('saves and lists candidate events by session in sequence order', () async {
      await repo.saveCandidateEvents(<CandidateEvent>[
        _event(sessionUuid: 's1', seq: 2, rawBytes: <int>[2]),
        _event(sessionUuid: 's1', seq: 1, rawBytes: <int>[1]),
        _event(sessionUuid: 's2', seq: 1, rawBytes: <int>[9]),
      ]);

      final s1 = await repo.listCandidateEvents('s1');
      final s2 = await repo.listCandidateEvents('s2');

      expect(s1.map((e) => e.eventSeq), [1, 2]);
      expect(s1.first.rawBytes, Uint8List.fromList(<int>[1]));
      expect(s1.last.rawBytes, Uint8List.fromList(<int>[2]));
      expect(s2.map((e) => e.eventSeq), [1]);
    });

    test('persists candidate events across repository instances on same dir', () async {
      await repo.saveCandidateEvents(<CandidateEvent>[
        _event(
          sessionUuid: 's1',
          seq: 1,
          rawBytes: <int>[7, 8],
          decodedFeatures: const <String, Object?>{'peak': 3},
        ),
      ]);

      final repo2 = LocalSessionRepository(baseDir: tempDir);
      final events = await repo2.listCandidateEvents('s1');

      expect(events, hasLength(1));
      expect(events.single.sessionUuid, 's1');
      expect(events.single.eventSeq, 1);
      expect(events.single.rawBytes, Uint8List.fromList(<int>[7, 8]));
      expect(events.single.decodedFeatures['peak'], 3);
    });

    test('dedupes candidate events by device/session/sequence across saves', () async {
      final first = _event(sessionUuid: 's1', seq: 7, rawBytes: <int>[1]);
      final duplicate = _event(sessionUuid: 's1', seq: 7, rawBytes: <int>[99]);

      await repo.saveCandidateEvents(<CandidateEvent>[first]);
      await repo.saveCandidateEvents(<CandidateEvent>[duplicate]);

      final repo2 = LocalSessionRepository(baseDir: tempDir);
      final events = await repo2.listCandidateEvents('s1');
      expect(events, hasLength(1));
      expect(events.single.rawBytes, Uint8List.fromList(<int>[1]));
    });

    test('uses deterministic JSON and safe file names (DRAFT/TBD)', () async {
      await repo.saveCommittedSession(_session('session:1/unsafe'));

      final sessionFiles = Directory('${tempDir.path}/sessions')
          .listSync()
          .whereType<File>()
          .toList();
      expect(sessionFiles, hasLength(1));
      expect(sessionFiles.single.path.contains('session_1_unsafe.json'), isTrue);

      final content1 = sessionFiles.single.readAsStringSync();
      await repo.saveCommittedSession(_session('session:1/unsafe'));
      final content2 = sessionFiles.single.readAsStringSync();
      expect(content2, content1);
    });
  });
}
