import 'dart:typed_data';

import 'package:flutter_test/flutter_test.dart';
import 'package:paddle_mobile/data/repositories/in_memory_session_repository.dart';
import 'package:paddle_mobile/data/repositories/in_memory_sync_artifact_repository.dart';
import 'package:paddle_mobile/domain/entities/session.dart';
import 'package:paddle_mobile/sync/ble_gatt_client.dart';
import 'package:paddle_mobile/sync/ble_gatt_transport_adapter.dart';
import 'package:paddle_mobile/sync/session_sync_orchestrator.dart';
import 'package:paddle_mobile/sync/sync_chunk.dart';
import 'package:paddle_mobile/sync/sync_state.dart';

import '../helpers/fake_ble_gatt_client.dart';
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

class _AckObservingGattClient extends FakeBleGattClient {
  _AckObservingGattClient({
    required super.deviceId,
    required this.artifactRepo,
    required this.observedSessionId,
  });

  final InMemorySyncArtifactRepository artifactRepo;
  final String observedSessionId;
  bool ackSawCommittedArtifact = false;

  @override
  Future<BleGattStatus> writeTransferControl(BleGattTransferCommand command) async {
    if (command.op == BleGattTransferOp.commitAck &&
        command.sessionId == observedSessionId) {
      final artifact = await artifactRepo.getArtifact(observedSessionId);
      ackSawCommittedArtifact = artifact?.committedAt != null;
    }
    return super.writeTransferControl(command);
  }
}

void main() {
  group('BleGattTransportAdapter (GATT command mapping)', () {
    test('listRemoteSessionIds reads session index characteristic', () async {
      final gatt = FakeBleGattClient(deviceId: 'dev1')
        ..addSessionIndexEntry(
          'dev1',
          const BleGattSessionIndexEntry(sessionId: 'sess-b'),
        )
        ..addSessionIndexEntry(
          'dev1',
          const BleGattSessionIndexEntry(sessionId: 'sess-a'),
        );
      final adapter = BleGattTransportAdapter(gattClient: gatt);

      final ids = await adapter.listRemoteSessionIds(deviceId: 'dev1');

      expect(ids, ['sess-a', 'sess-b']); // sorted
    });

    test('fetchChunk writes requestRange control and reads data chunk', () async {
      final gatt = FakeBleGattClient(deviceId: 'dev1');
      gatt.setChunksForSession('sess-1', [
        ChunkPayload(
          id: const SyncChunkId(deviceId: 'dev1', sessionId: 'sess-1', chunkIndex: 0),
          offsetBytes: 0,
          lengthBytes: 4,
          data: Uint8List.fromList([1, 2, 3, 4]),
          chunkCrc: 0x1234,
          isLast: true,
        ),
      ]);
      final adapter = BleGattTransportAdapter(
        gattClient: gatt,
        defaultChunkSizeHint: 244,
      );

      final payload = await adapter.fetchChunk(
        const ChunkRequest(
          deviceId: 'dev1',
          sessionId: 'sess-1',
          chunkIndex: 0,
          offsetBytes: 0,
          lengthBytes: 4,
        ),
      );

      expect(payload.id.sessionId, 'sess-1');
      expect(payload.id.chunkIndex, 0);
      expect(payload.data, [1, 2, 3, 4]);
      expect(payload.chunkCrc, 0x1234);
      expect(payload.isLast, isTrue);

      expect(gatt.transferCommands, hasLength(1));
      final cmd = gatt.transferCommands.single;
      expect(cmd.op, BleGattTransferOp.requestRange);
      expect(cmd.deviceId, 'dev1');
      expect(cmd.sessionId, 'sess-1');
      expect(cmd.chunkIndex, 0);
      expect(cmd.offsetBytes, 0);
      expect(cmd.lengthBytes, 4);
      expect(cmd.chunkSizeHint, 244);
      expect(cmd.resumeCursor, 0); // draft idempotent resume cursor
    });

    test('sendCommitAck writes commitAck transfer control command', () async {
      final gatt = FakeBleGattClient(deviceId: 'dev1');
      final adapter = BleGattTransportAdapter(gattClient: gatt);

      await adapter.sendCommitAck(deviceId: 'dev1', sessionId: 'sess-1');

      expect(gatt.transferCommands, hasLength(1));
      expect(gatt.transferCommands.single.op, BleGattTransferOp.commitAck);
      expect(gatt.transferCommands.single.sessionId, 'sess-1');
    });

    test('requestDeleteRemoteSession writes deleteSession transfer control command', () async {
      final gatt = FakeBleGattClient(deviceId: 'dev1');
      final adapter = BleGattTransportAdapter(gattClient: gatt);

      await adapter.requestDeleteRemoteSession(deviceId: 'dev1', sessionId: 'sess-1');

      expect(gatt.transferCommands, hasLength(1));
      expect(gatt.transferCommands.single.op, BleGattTransferOp.deleteSession);
      expect(gatt.transferCommands.single.sessionId, 'sess-1');
    });

    test('throws on GATT status error', () async {
      final gatt = FakeBleGattClient(deviceId: 'dev1');
      gatt.statusOverrides['commitAck:sess-1'] = const BleGattStatus(
        code: BleGattStatusCode.busy,
        message: 'device busy',
      );
      final adapter = BleGattTransportAdapter(gattClient: gatt);

      expect(
        () => adapter.sendCommitAck(deviceId: 'dev1', sessionId: 'sess-1'),
        throwsA(
          isA<StateError>().having(
            (e) => e.message,
            'message',
            contains('busy'),
          ),
        ),
      );
    });

    test('throws on chunk identity mismatch', () async {
      final gatt = FakeBleGattClient(deviceId: 'dev1');
      gatt.onReadDataChunk = ({
        required String deviceId,
        required String sessionId,
        required int chunkIndex,
      }) async {
        return BleGattDataChunk(
          deviceId: deviceId,
          sessionId: 'wrong-session',
          chunkIndex: chunkIndex,
          offsetBytes: 0,
          lengthBytes: 1,
          payload: Uint8List.fromList([1]),
        );
      };
      final adapter = BleGattTransportAdapter(gattClient: gatt);

      expect(
        () => adapter.fetchChunk(
          const ChunkRequest(
            deviceId: 'dev1',
            sessionId: 'sess-1',
            chunkIndex: 0,
            offsetBytes: 0,
            lengthBytes: 1,
          ),
        ),
        throwsA(isA<StateError>().having(
          (e) => e.message,
          'message',
          contains('identity mismatch'),
        )),
      );
    });
  });

  group('BleGattTransportAdapter integration with SessionSyncOrchestrator', () {
    test('syncs session through GATT adapter: transfer -> commit -> ack -> delete', () async {
      const deviceId = 'dev1';
      const sessionId = 'sess-gatt-1';
      final repo = InMemorySessionRepository();
      final artifactRepo = InMemorySyncArtifactRepository();
      final gatt = FakeBleGattClient(deviceId: deviceId);
      gatt.setChunksForSession(sessionId, [
        ChunkPayload(
          id: const SyncChunkId(deviceId: deviceId, sessionId: sessionId, chunkIndex: 0),
          offsetBytes: 0,
          lengthBytes: 4,
          data: Uint8List.fromList([1, 2, 3, 4]),
          isLast: false,
        ),
        ChunkPayload(
          id: const SyncChunkId(deviceId: deviceId, sessionId: sessionId, chunkIndex: 1),
          offsetBytes: 4,
          lengthBytes: 2,
          data: Uint8List.fromList([5, 6]),
          isLast: true,
        ),
      ]);

      final adapter = BleGattTransportAdapter(gattClient: gatt);
      final orchestrator = SessionSyncOrchestrator(
        deviceId: deviceId,
        transport: adapter,
        repository: repo,
        artifactRepository: artifactRepo,
      );
      final session = _testSession(sessionId: sessionId, deviceId: deviceId);

      await orchestrator.startOrResumeTransfer(
        sessionId: sessionId,
        totalChunks: 2,
        sessionMetadata: session,
        rawArtifactPathOrRef: 'tmp/$sessionId.bin',
      );

      expect(orchestrator.stateMachine.state, SyncState.awaitingDeviceAck);
      expect(await repo.getSession(sessionId), isNotNull);
      final artifact = await artifactRepo.getArtifact(sessionId);
      expect(artifact, isNotNull);
      expect(artifact!.committedAt, isNotNull);
      expect(artifact.chunkBitmap, '11');

      await orchestrator.acknowledgeCommitted(sessionId);
      expect(orchestrator.stateMachine.state, SyncState.synced);

      await orchestrator.deleteDeviceCopyAfterSync(sessionId);
      expect(orchestrator.stateMachine.state, SyncState.deleted);

      // Verify GATT command mapping: requestRange per chunk + commitAck + deleteSession.
      final ops = gatt.transferCommands.map((c) => c.op).toList();
      expect(
        ops,
        [
          BleGattTransferOp.requestRange,
          BleGattTransferOp.requestRange,
          BleGattTransferOp.commitAck,
          BleGattTransferOp.deleteSession,
        ],
      );
    });

    test('resume after interruption uses GATT adapter without refetching verified chunks',
        () async {
      const deviceId = 'dev1';
      const sessionId = 'sess-gatt-resume';
      final golden = ProtocolArtifactLoader.loadCandidateEventV0ExampleBin();
      final artifact = ProtocolArtifactLoader.buildDraftSessionArtifact(
        header: ProtocolArtifactLoader.loadSessionHeaderV0ExampleBin(),
        eventRecords: <Uint8List>[golden],
        trailer: ProtocolArtifactLoader.loadSessionTrailerV0ExampleBin(),
      );

      var failOnce = true;
      final gatt = FakeBleGattClient(deviceId: deviceId);
      gatt.setSessionArtifactAsChunks(sessionId, artifactBytes: artifact, chunkSize: 64);
      gatt.onReadDataChunk = ({
        required String deviceId,
        required String sessionId,
        required int chunkIndex,
      }) async {
        if (failOnce && chunkIndex == 1) {
          failOnce = false;
          throw StateError('simulated disconnect');
        }
        // Delegate to default behavior by clearing hook and calling; easier to duplicate logic.
        final chunks = gatt.chunksForSession(sessionId);
        if (chunkIndex < 0 || chunkIndex >= chunks.length) {
          throw StateError('no chunk');
        }
        final key = '$sessionId:$chunkIndex';
        gatt.fetchCountsByChunkKey[key] = (gatt.fetchCountsByChunkKey[key] ?? 0) + 1;
        final p = chunks[chunkIndex];
        return BleGattDataChunk(
          deviceId: deviceId,
          sessionId: sessionId,
          chunkIndex: chunkIndex,
          offsetBytes: p.offsetBytes,
          lengthBytes: p.lengthBytes,
          payload: Uint8List.fromList(p.data),
          chunkCrc: p.chunkCrc,
          isLast: p.isLast,
        );
      };

      final repo = InMemorySessionRepository();
      final artifactRepo = InMemorySyncArtifactRepository();
      final adapter = BleGattTransportAdapter(gattClient: gatt);
      final orchestrator = SessionSyncOrchestrator(
        deviceId: deviceId,
        transport: adapter,
        repository: repo,
        artifactRepository: artifactRepo,
      );
      final session = _testSession(
        sessionId: sessionId,
        deviceId: deviceId,
        expectedBytes: artifact.length,
        digest: 'golden',
      );
      final totalChunks = gatt.chunksForSession(sessionId).length;

      await expectLater(
        orchestrator.startOrResumeTransfer(
          sessionId: sessionId,
          totalChunks: totalChunks,
          sessionMetadata: session,
          rawArtifactPathOrRef: 'tmp/$sessionId.bin',
        ),
        throwsA(isA<StateError>()),
      );
      orchestrator.pauseForRecoverable('simulated disconnect');
      expect(orchestrator.stateMachine.state, SyncState.pausedRecoverable);

      await orchestrator.startOrResumeTransfer(
        sessionId: sessionId,
        totalChunks: totalChunks,
        sessionMetadata: session,
        rawArtifactPathOrRef: 'tmp/$sessionId.bin',
      );

      expect(orchestrator.stateMachine.state, SyncState.awaitingDeviceAck);
      expect(gatt.fetchCountFor(sessionId, 0), 1);
      expect(gatt.fetchCountFor(sessionId, 1), 1);
    });

    test('commit ACK is sent only after artifact committed through GATT adapter', () async {
      const deviceId = 'dev1';
      const sessionId = 'sess-gatt-ack-order';
      final repo = InMemorySessionRepository();
      final artifactRepo = InMemorySyncArtifactRepository();
      final gatt = _AckObservingGattClient(
        deviceId: deviceId,
        artifactRepo: artifactRepo,
        observedSessionId: sessionId,
      );
      gatt.setChunksForSession(sessionId, [
        ChunkPayload(
          id: const SyncChunkId(deviceId: deviceId, sessionId: sessionId, chunkIndex: 0),
          offsetBytes: 0,
          lengthBytes: 3,
          data: Uint8List.fromList([9, 8, 7]),
          isLast: true,
        ),
      ]);

      final adapter = BleGattTransportAdapter(gattClient: gatt);
      final orchestrator = SessionSyncOrchestrator(
        deviceId: deviceId,
        transport: adapter,
        repository: repo,
        artifactRepository: artifactRepo,
      );
      final session = _testSession(
        sessionId: sessionId,
        deviceId: deviceId,
        expectedBytes: 3,
      );

      await orchestrator.startOrResumeTransfer(
        sessionId: sessionId,
        totalChunks: 1,
        sessionMetadata: session,
        rawArtifactPathOrRef: 'tmp/$sessionId.bin',
      );
      await orchestrator.acknowledgeCommitted(sessionId);

      expect(gatt.ackSawCommittedArtifact, isTrue);
      expect(
        gatt.transferCommands.where((c) => c.op == BleGattTransferOp.commitAck),
        hasLength(1),
      );
    });
  });
}
