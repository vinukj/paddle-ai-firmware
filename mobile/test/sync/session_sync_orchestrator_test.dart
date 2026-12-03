import 'dart:typed_data';

import 'package:flutter_test/flutter_test.dart';
import 'package:paddle_mobile/data/repositories/in_memory_session_repository.dart';
import 'package:paddle_mobile/domain/entities/session.dart';
import 'package:paddle_mobile/sync/session_sync_orchestrator.dart';
import 'package:paddle_mobile/sync/sync_chunk.dart';
import 'package:paddle_mobile/sync/sync_state.dart';
import 'package:paddle_mobile/sync/sync_transport.dart';

void main() {
  group('SessionSyncOrchestrator (mock transport + in-memory repo)', () {
    test('syncs a session: transfer -> verify -> commit -> ack -> can delete', () async {
      final repo = InMemorySessionRepository();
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
      );

      final session = Session(
        sessionUuid: sessionId,
        deviceId: 'dev1',
        playerId: 'p1',
        setupId: 's1',
        sport: 'tennis',
        startMonoMs: 1000,
        firmwareVersion: '0.0.1',
        protocolVersion: 'v0-draft',
        schemaVersion: 0,
        eventCount: 0,
        expectedBytes: 6,
        digest: 'abc123',
        integrityStatus: 'ok',
        syncState: SessionSyncState.transferred,
      );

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
  });
}
