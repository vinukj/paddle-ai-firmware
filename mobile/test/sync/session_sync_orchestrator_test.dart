import 'dart:typed_data';

import 'package:flutter_test/flutter_test.dart';
import 'package:paddle_mobile/data/repositories/in_memory_session_repository.dart';
import 'package:paddle_mobile/data/repositories/in_memory_sync_artifact_repository.dart';
import 'package:paddle_mobile/domain/entities/session.dart';
import 'package:paddle_mobile/protocol/candidate_event_record_v0.dart';
import 'package:paddle_mobile/sync/session_sync_orchestrator.dart';
import 'package:paddle_mobile/sync/sync_chunk.dart';
import 'package:paddle_mobile/sync/sync_state.dart';
import 'package:paddle_mobile/sync/sync_transport.dart';

import '../helpers/protocol_artifact_loader.dart';

Session _testSession({
  required String sessionId,
  required String deviceId,
  int expectedBytes = 6,
  String digest = 'abc123',
}) {
  return Session(
    sessionUuid: sessionId,
    deviceId: deviceId,
    playerId: 'p1',
    setupId: 's1',
    sport: 'tennis',
    startMonoMs: 1000,
    firmwareVersion: '0.0.1',
    protocolVersion: 'v0-draft',
    schemaVersion: 0,
    eventCount: 0,
    expectedBytes: expectedBytes,
    digest: digest,
    integrityStatus: 'ok',
    syncState: SessionSyncState.transferred,
  );
}

Uint8List _eventRecordWithSeq(Uint8List base, int seq) {
  final record = CandidateEventRecordV0Draft.decode(base);
  final updated = CandidateEventRecordV0Draft(
    schemaVersion: record.schemaVersion,
    eventFlags: record.eventFlags,
    eventSequence: seq,
    eventStartMs: record.eventStartMs + seq,
    totalDurationMs: record.totalDurationMs,
    preparationDurationMs: record.preparationDurationMs,
    forwardDurationMs: record.forwardDurationMs,
    followThroughDurationMs: record.followThroughDurationMs,
    peakGyroXyzRaw: record.peakGyroXyzRaw,
    peakAccelXyzRaw: record.peakAccelXyzRaw,
    gyroRmsXyzRaw: record.gyroRmsXyzRaw,
    accelRmsXyzRaw: record.accelRmsXyzRaw,
    peakJerkProxyRaw: record.peakJerkProxyRaw,
    attitudeDeltaXyzRaw: record.attitudeDeltaXyzRaw,
    audioEnvelopePeakRaw: record.audioEnvelopePeakRaw,
    audioTransientBandEnergyRaw: record.audioTransientBandEnergyRaw,
    audioImuTransientOffsetMs: record.audioImuTransientOffsetMs,
    postTransientRingdownRaw: record.postTransientRingdownRaw,
    preEventNoiseEnergyRaw: record.preEventNoiseEnergyRaw,
    qualityFlags: record.qualityFlags,
    crc16: 0,
    rawBytes: Uint8List(record.rawBytes.length),
  );
  return updated.encode();
}

class _FlakyChunkTransport extends MockSyncTransport {
  _FlakyChunkTransport({
    required super.deviceId,
    required this.failOnSessionId,
    required this.failOnChunkIndex,
  });

  final String failOnSessionId;
  final int failOnChunkIndex;
  bool failedOnce = false;

  @override
  Future<ChunkPayload> fetchChunk(ChunkRequest request) async {
    if (!failedOnce &&
        request.sessionId == failOnSessionId &&
        request.chunkIndex == failOnChunkIndex) {
      failedOnce = true;
      throw StateError('simulated disconnect');
    }
    return super.fetchChunk(request);
  }
}

void main() {
  group('SessionSyncOrchestrator (mock transport + in-memory repo)', () {
    test('syncs a session: transfer -> verify -> commit -> ack -> can delete', () async {
      final repo = InMemorySessionRepository();
      final artifactRepo = InMemorySyncArtifactRepository();
      final transport = MockSyncTransport(deviceId: 'dev1');
      final sessionId = 'sess-1';

      // Prepare 2 chunks
      transport.setChunksForSession(sessionId, [
        ChunkPayload(
          id: const SyncChunkId(deviceId: 'dev1', sessionId: 'sess-1', chunkIndex: 0),
          offsetBytes: 0,
          lengthBytes: 4,
          data: Uint8List.fromList([1, 2, 3, 4]),
          isLast: false,
        ),
        ChunkPayload(
          id: const SyncChunkId(deviceId: 'dev1', sessionId: 'sess-1', chunkIndex: 1),
          offsetBytes: 4,
          lengthBytes: 2,
          data: Uint8List.fromList([5, 6]),
          isLast: true,
        ),
      ]);

      final orchestrator = SessionSyncOrchestrator(
        deviceId: 'dev1',
        transport: transport,
        repository: repo,
        artifactRepository: artifactRepo,
      );

      final session = _testSession(sessionId: sessionId, deviceId: 'dev1');

      await orchestrator.startOrResumeTransfer(
        sessionId: sessionId,
        totalChunks: 2,
        sessionMetadata: session,
        rawArtifactPathOrRef: 'tmp/$sessionId.bin',
      );

      expect(orchestrator.stateMachine.state, SyncState.awaitingDeviceAck);

      final stored = await repo.getSession(sessionId);
      expect(stored, isNotNull);
      expect(stored!.sessionUuid, sessionId);

      final artifact = await artifactRepo.getArtifact(sessionId);
      expect(artifact, isNotNull);
      expect(artifact!.sessionUuid, sessionId);
      expect(artifact.pathOrBlobRef, 'tmp/$sessionId.bin');
      expect(artifact.byteLength, 6);
      expect(artifact.chunkBitmap, '11');
      expect(artifact.verifiedAt, isNotNull);
      expect(artifact.committedAt, isNotNull);

      await orchestrator.acknowledgeCommitted(sessionId);
      expect(orchestrator.stateMachine.state, SyncState.synced);
      expect(transport.ackedSessions, contains(sessionId));

      await orchestrator.deleteDeviceCopyAfterSync(sessionId);
      expect(orchestrator.stateMachine.state, SyncState.deleted);
      expect(transport.deletedSessions, contains(sessionId));
    });

    test('cannot delete before synced', () async {
      final repo = InMemorySessionRepository();
      final transport = MockSyncTransport(deviceId: 'dev1');
      final orchestrator = SessionSyncOrchestrator(
        deviceId: 'dev1',
        transport: transport,
        repository: repo,
      );

      expect(
        () => orchestrator.deleteDeviceCopyAfterSync('sess-x'),
        throwsA(isA<StateError>()),
      );
    });

    test('resumes from first missing chunk after recoverable interruption', () async {
      const deviceId = 'dev1';
      const sessionId = 'sess-resume';
      final golden = ProtocolArtifactLoader.loadCandidateEventV0ExampleBin();
      final artifact = ProtocolArtifactLoader.buildDraftSessionArtifact(
        header: ProtocolArtifactLoader.loadSessionHeaderV0ExampleBin(),
        eventRecords: <Uint8List>[golden, _eventRecordWithSeq(golden, 2)],
        trailer: ProtocolArtifactLoader.loadSessionTrailerV0ExampleBin(),
      );

      final repo = InMemorySessionRepository();
      final transport = _FlakyChunkTransport(
        deviceId: deviceId,
        failOnSessionId: sessionId,
        failOnChunkIndex: 1,
      )..setSessionArtifactAsChunks(sessionId, artifactBytes: artifact, chunkSize: 64);
      final orchestrator = SessionSyncOrchestrator(
        deviceId: deviceId,
        transport: transport,
        repository: repo,
      );
      final session = _testSession(
        sessionId: sessionId,
        deviceId: deviceId,
        expectedBytes: artifact.length,
        digest: 'golden-digest',
      );

      await expectLater(
        orchestrator.startOrResumeTransfer(
          sessionId: sessionId,
          totalChunks: transport.chunksForSession(sessionId).length,
          sessionMetadata: session,
          rawArtifactPathOrRef: 'tmp/$sessionId.bin',
        ),
        throwsA(isA<StateError>()),
      );

      expect(orchestrator.stateMachine.state, SyncState.transferring);
      orchestrator.pauseForRecoverable('simulated disconnect');
      expect(orchestrator.stateMachine.state, SyncState.pausedRecoverable);
      expect(transport.fetchCountFor(sessionId, 0), 1);
      expect(transport.fetchCountFor(sessionId, 1), 0, reason: 'failed fetch should not count as delivered');

      await orchestrator.startOrResumeTransfer(
        sessionId: sessionId,
        totalChunks: transport.chunksForSession(sessionId).length,
        sessionMetadata: session,
        rawArtifactPathOrRef: 'tmp/$sessionId.bin',
      );

      expect(orchestrator.stateMachine.state, SyncState.awaitingDeviceAck);
      expect(transport.fetchCountFor(sessionId, 0), 1, reason: 'chunk 0 should not be refetched');
      expect(transport.fetchCountFor(sessionId, 1), 1, reason: 'missing chunk fetched on resume');
      for (var i = 2; i < transport.chunksForSession(sessionId).length; i++) {
        expect(transport.fetchCountFor(sessionId, i), 1);
      }
    });

    test('dedupes candidate events by (device_id, session_id, event_sequence)', () async {
      const deviceId = 'dev1';
      const sessionId = 'sess-dedupe';
      final golden = ProtocolArtifactLoader.loadCandidateEventV0ExampleBin();
      // Duplicate seq 1 record in same artifact; seq 2 appears once.
      final artifact = ProtocolArtifactLoader.buildDraftSessionArtifact(
        header: ProtocolArtifactLoader.loadSessionHeaderV0ExampleBin(),
        eventRecords: <Uint8List>[
          golden,
          golden,
          _eventRecordWithSeq(golden, 2),
        ],
        trailer: ProtocolArtifactLoader.loadSessionTrailerV0ExampleBin(),
      );

      final repo = InMemorySessionRepository();
      final transport = MockSyncTransport(deviceId: deviceId)
        ..setSessionArtifactAsChunks(sessionId, artifactBytes: artifact, chunkSize: 64);
      final orchestrator = SessionSyncOrchestrator(
        deviceId: deviceId,
        transport: transport,
        repository: repo,
      );
      final session = _testSession(
        sessionId: sessionId,
        deviceId: deviceId,
        expectedBytes: artifact.length,
      );

      await orchestrator.startOrResumeTransfer(
        sessionId: sessionId,
        totalChunks: transport.chunksForSession(sessionId).length,
        sessionMetadata: session,
        rawArtifactPathOrRef: 'tmp/$sessionId.bin',
      );

      final events = await repo.listCandidateEvents(sessionId);
      expect(events.map((e) => e.eventSeq), [1, 2]);
      expect(events.every((e) => e.deviceId == deviceId), isTrue);
      expect(events.every((e) => e.sessionUuid == sessionId), isTrue);
    });

    test('end-to-end mock sync from draft protocol golden artifacts', () async {
      const deviceId = 'dev-golden';
      const sessionId = 'sess-golden';
      final header = ProtocolArtifactLoader.loadSessionHeaderV0ExampleBin();
      final event = ProtocolArtifactLoader.loadCandidateEventV0ExampleBin();
      final trailer = ProtocolArtifactLoader.loadSessionTrailerV0ExampleBin();
      final artifact = ProtocolArtifactLoader.buildDraftSessionArtifact(
        header: header,
        eventRecords: <Uint8List>[event, _eventRecordWithSeq(event, 2)],
        trailer: trailer,
      );

      final repo = InMemorySessionRepository();
      final transport = MockSyncTransport(deviceId: deviceId)
        ..setSessionArtifactAsChunks(sessionId, artifactBytes: artifact, chunkSize: 80);
      final orchestrator = SessionSyncOrchestrator(
        deviceId: deviceId,
        transport: transport,
        repository: repo,
      );
      final session = _testSession(
        sessionId: sessionId,
        deviceId: deviceId,
        expectedBytes: artifact.length,
        digest: 'draft-golden-artifact',
      );

      await orchestrator.startOrResumeTransfer(
        sessionId: sessionId,
        totalChunks: transport.chunksForSession(sessionId).length,
        sessionMetadata: session,
        rawArtifactPathOrRef: 'tmp/$sessionId.bin',
      );
      expect(orchestrator.stateMachine.state, SyncState.awaitingDeviceAck);

      await orchestrator.acknowledgeCommitted(sessionId);
      expect(orchestrator.stateMachine.state, SyncState.synced);
      expect(transport.ackedSessions, [sessionId]);

      await orchestrator.deleteDeviceCopyAfterSync(sessionId);
      expect(orchestrator.stateMachine.state, SyncState.deleted);
      expect(transport.deletedSessions, [sessionId]);

      final stored = await repo.getSession(sessionId);
      expect(stored, isNotNull);
      final events = await repo.listCandidateEvents(sessionId);
      expect(events.length, 2);
      expect(events[0].eventSeq, 1);
      expect(events[1].eventSeq, 2);
      expect(events[0].crcOk, isTrue);
      expect(events[0].schemaVersion, 0);
    });
  });
}
