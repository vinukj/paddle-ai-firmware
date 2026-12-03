/// Session sync orchestrator: wires transport + repository + state machine.
///
/// Concrete-but-stubbed: uses mock transport and in-memory/local repo interfaces.
/// Enforces key rules from docs: idempotent resume, no delete before verified+committed+ACK.
library;

import 'dart:typed_data';

import '../domain/entities/candidate_event.dart';
import '../domain/entities/raw_sync_artifact.dart';
import '../domain/entities/session.dart';
import '../domain/repositories/session_repository.dart';
import '../domain/repositories/sync_artifact_repository.dart';
import '../protocol/candidate_event_record_v0.dart';
import '../protocol/protocol_constants.dart';
import 'sync_chunk.dart';
import 'sync_resume.dart';
import 'sync_state.dart';
import 'sync_transport.dart';

/// Orchestrates a single-session sync flow (stubbed, testable).
class SessionSyncOrchestrator {
  SessionSyncOrchestrator({
    required this.deviceId,
    required this.transport,
    required this.repository,
    this.artifactRepository,
    SyncSessionStateMachine? stateMachine,
  }) : stateMachine = stateMachine ?? SyncSessionStateMachine();

  final String deviceId;
  final SyncTransport transport;
  final SessionRepository repository;
  final SyncArtifactRepository? artifactRepository;
  final SyncSessionStateMachine stateMachine;

  /// In-memory cursor store (per session) for stubbed orchestration.
  final Map<String, SyncResumeCursor> _cursors = <String, SyncResumeCursor>{};

  /// In-memory chunk store for verified chunks (per session) - stub.
  final Map<String, Map<int, ChunkPayload>> _verifiedChunks = <String, Map<int, ChunkPayload>>{};

  SyncResumeCursor _cursorFor(String sessionId) {
    return _cursors[sessionId] ?? SyncResumeCursor(deviceId: deviceId, sessionId: sessionId);
  }

  /// Starts or resumes transfer for [sessionId].
  /// This is a stubbed flow: fetches chunks in order from mock transport,
  /// marks verified (placeholder verification), then can be committed by caller.
  Future<void> startOrResumeTransfer({
    required String sessionId,
    required int totalChunks,
    required Session sessionMetadata,
    required String rawArtifactPathOrRef,
  }) async {
    // Move into transferring flow if possible
    if (stateMachine.state == SyncState.disconnected || stateMachine.state == SyncState.ready) {
      if (stateMachine.state == SyncState.disconnected) {
        stateMachine.transitionTo(SyncState.connecting, reason: 'start transfer');
        stateMachine.transitionTo(SyncState.discovering, reason: 'stub');
        stateMachine.transitionTo(SyncState.negotiating, reason: 'stub');
        stateMachine.transitionTo(SyncState.indexing, reason: 'stub');
        stateMachine.transitionTo(SyncState.ready, reason: 'stub');
      }
      stateMachine.transitionTo(SyncState.transferring, reason: 'start/resume');
    } else if (stateMachine.state == SyncState.pausedRecoverable) {
      stateMachine.transitionTo(SyncState.connecting, reason: 'resume');
      stateMachine.transitionTo(SyncState.discovering, reason: 'resume');
      stateMachine.transitionTo(SyncState.negotiating, reason: 'resume');
      stateMachine.transitionTo(SyncState.indexing, reason: 'resume');
      stateMachine.transitionTo(SyncState.ready, reason: 'resume ready');
      stateMachine.transitionTo(SyncState.transferring, reason: 'resume transfer');
    } else {
      // allow if already transferring/verify states? keep simple: require ready-ish
      if (stateMachine.state != SyncState.transferring) {
        stateMachine.transitionTo(SyncState.transferring, reason: 'force start');
      }
    }

    var cursor = _cursorFor(sessionId);
    final chunksMap = _verifiedChunks.putIfAbsent(sessionId, () => <int, ChunkPayload>{});

    // Fetch missing chunks from first missing onward
    for (var i = cursor.firstMissingChunkIndex(totalChunks: totalChunks); i < totalChunks; i++) {
      final req = ChunkRequest(
        deviceId: deviceId,
        sessionId: sessionId,
        chunkIndex: i,
        offsetBytes: i * 0, // stub; real offsets come from protocol
        lengthBytes: 0, // stub
      );
      final payload = await transport.fetchChunk(req);
      // Placeholder verification: accept if non-empty (real: CRC/length/offset)
      if (payload.data.isEmpty && !payload.isLast) {
        stateMachine.transitionTo(SyncState.failedTerminal, reason: 'empty chunk not last');
        return;
      }
      stateMachine.transitionTo(SyncState.verifyingChunk, reason: 'verify chunk $i');
      chunksMap[i] = payload;
      cursor = cursor.markVerified(i);
      _cursors[sessionId] = cursor;
      // move back to transferring if more chunks remain
      if (i < totalChunks - 1) {
        stateMachine.transitionTo(SyncState.transferring, reason: 'next chunk');
      }
    }

    // Verify session (stub): reassemble and decode draft candidate events.
    stateMachine.transitionTo(
      SyncState.verifyingSession,
      reason: 'verify session digest/count',
    );
    final artifactBytes = _reassembleVerifiedChunks(chunksMap, totalChunks);
    final decodedEvents = decodeCandidateEventsFromArtifact(
      artifactBytes,
      deviceId: deviceId,
      sessionId: sessionId,
    );

    // Commit local (stub): persist session + decoded events + raw artifact.
    stateMachine.transitionTo(SyncState.committingLocal, reason: 'commit local');
    await repository.saveCandidateEvents(decodedEvents);
    await repository.saveCommittedSession(sessionMetadata);
    final artifact = RawSyncArtifact(
      sessionUuid: sessionId,
      pathOrBlobRef: rawArtifactPathOrRef,
      byteLength: artifactBytes.length,
      contentDigest: sessionMetadata.digest,
      chunkBitmap: _bitmapFromVerified(cursor, totalChunks),
      verifiedAt: DateTime.now(),
      committedAt: DateTime.now(),
    );
    await artifactRepository?.saveArtifact(artifact);

    stateMachine.transitionTo(SyncState.awaitingDeviceAck, reason: 'await device ack');
  }

  String _bitmapFromVerified(SyncResumeCursor cursor, int totalChunks) {
    final bits = List<String>.filled(totalChunks, '0');
    for (final i in cursor.verifiedChunkIndices) {
      if (i >= 0 && i < totalChunks) bits[i] = '1';
    }
    return bits.join();
  }

  /// Phone acknowledges commit to device (after durable local commit).
  Future<void> acknowledgeCommitted(String sessionId) async {
    if (stateMachine.state != SyncState.awaitingDeviceAck) {
      throw StateError('Cannot ack in state ${stateMachine.state}');
    }
    await transport.sendCommitAck(deviceId: deviceId, sessionId: sessionId);
    stateMachine.transitionTo(SyncState.synced, reason: 'device acked');
  }

  /// Deletes device copy ONLY after synced (enforced by state machine).
  Future<void> deleteDeviceCopyAfterSync(String sessionId) async {
    if (stateMachine.state != SyncState.synced) {
      throw StateError('Cannot delete device copy unless synced (state=${stateMachine.state})');
    }
    stateMachine.transitionTo(SyncState.deletingDeviceCopy, reason: 'user requested delete');
    await transport.requestDeleteRemoteSession(deviceId: deviceId, sessionId: sessionId);
    stateMachine.transitionTo(SyncState.deleted, reason: 'device copy deleted');
  }

  /// Pause on transient interruption.
  void pauseForRecoverable(String reason) {
    if (stateMachine.isActive) {
      stateMachine.transitionTo(SyncState.pausedRecoverable, reason: reason);
    }
  }

  static Uint8List _reassembleVerifiedChunks(
    Map<int, ChunkPayload> chunksByIndex,
    int totalChunks,
  ) {
    final builder = BytesBuilder(copy: false);
    for (var i = 0; i < totalChunks; i++) {
      final chunk = chunksByIndex[i];
      if (chunk == null) {
        throw StateError('Missing verified chunk $i during reassembly');
      }
      builder.add(chunk.data);
    }
    return builder.takeBytes();
  }

  /// Decodes draft candidate event records from a reassembled session artifact.
  ///
  /// Scans 64-byte aligned windows for records that decode with a valid
  /// placeholder CRC and schema version 0. This is a draft heuristic suitable
  /// for golden-artifact end-to-end tests; final session parsing should use the
  /// frozen header/trailer layout.
  static List<CandidateEvent> decodeCandidateEventsFromArtifact(
    Uint8List artifactBytes, {
    required String deviceId,
    required String sessionId,
  }) {
    final recordSize = ProtocolV0Draft.candidateEventRecordBytes;
    final decoded = <CandidateEvent>[];
    final seenSeqs = <int>{};
    for (var offset = 0; offset + recordSize <= artifactBytes.length; offset += recordSize) {
      final window = Uint8List.sublistView(artifactBytes, offset, offset + recordSize);
      if (window[ProtocolV0Draft.schemaVersionOffset] != ProtocolV0Draft.schemaVersion) {
        continue;
      }
      try {
        final record = CandidateEventRecordV0Draft.decode(
          window,
          verifyCrc16Placeholder: true,
        );
        if (seenSeqs.contains(record.eventSequence)) {
          continue;
        }
        seenSeqs.add(record.eventSequence);
        decoded.add(
          CandidateEvent(
            deviceId: deviceId,
            sessionUuid: sessionId,
            eventSeq: record.eventSequence,
            startMs: record.eventStartMs,
            durationMs: record.totalDurationMs,
            schemaVersion: record.schemaVersion,
            qualityFlags: record.qualityFlags,
            crcOk: record.crc16PlaceholderValid,
            rawBytes: Uint8List.fromList(window),
            decodedFeatures: <String, Object?>{
              'eventFlags': record.eventFlags,
              'preparationDurationMs': record.preparationDurationMs,
              'forwardDurationMs': record.forwardDurationMs,
              'followThroughDurationMs': record.followThroughDurationMs,
              'peakGyroXyzRaw': record.peakGyroXyzRaw,
              'peakAccelXyzRaw': record.peakAccelXyzRaw,
              'gyroRmsXyzRaw': record.gyroRmsXyzRaw,
              'accelRmsXyzRaw': record.accelRmsXyzRaw,
              'peakJerkProxyRaw': record.peakJerkProxyRaw,
              'attitudeDeltaXyzRaw': record.attitudeDeltaXyzRaw,
              'audioEnvelopePeakRaw': record.audioEnvelopePeakRaw,
              'audioTransientBandEnergyRaw': record.audioTransientBandEnergyRaw,
              'audioImuTransientOffsetMs': record.audioImuTransientOffsetMs,
              'postTransientRingdownRaw': record.postTransientRingdownRaw,
              'preEventNoiseEnergyRaw': record.preEventNoiseEnergyRaw,
              'crc16': record.crc16,
            },
          ),
        );
      } catch (_) {
        // Not a candidate event record window; ignore.
      }
    }
    return decoded;
  }
}