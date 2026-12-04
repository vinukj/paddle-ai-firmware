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
import '../protocol/session_file_v0.dart';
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
  final Map<String, Map<int, ChunkPayload>> _verifiedChunks =
      <String, Map<int, ChunkPayload>>{};

  SyncResumeCursor _cursorFor(String sessionId) {
    return _cursors[sessionId] ??
        SyncResumeCursor(deviceId: deviceId, sessionId: sessionId);
  }

  Future<SyncResumeCursor> _loadPersistedCursor({
    required String sessionId,
    required int totalChunks,
  }) async {
    final persisted = await artifactRepository?.getArtifact(sessionId);
    final bitmap = persisted?.chunkBitmap;
    if (bitmap == null || bitmap.isEmpty) return _cursorFor(sessionId);

    var cursor = SyncResumeCursor(deviceId: deviceId, sessionId: sessionId);
    final limit = bitmap.length < totalChunks ? bitmap.length : totalChunks;
    for (var i = 0; i < limit; i++) {
      if (bitmap[i] == '1') {
        cursor = cursor.markVerified(i);
      }
    }
    return cursor;
  }

  Future<void> _persistPartialArtifact({
    required String sessionId,
    required String rawArtifactPathOrRef,
    required int expectedBytes,
    required String contentDigest,
    required SyncResumeCursor cursor,
    required int totalChunks,
    required Map<int, ChunkPayload> chunksMap,
  }) async {
    final repo = artifactRepository;
    if (repo == null) return;
    final existing = await repo.getArtifact(sessionId);
    // Do not overwrite a committed artifact; resume should be idempotent.
    if (existing?.committedAt != null) return;

    Uint8List? rawBytes = existing?.rawBytes;
    final allPresent = cursor.isComplete(totalChunks) &&
        List<int>.generate(totalChunks, (i) => i).every(chunksMap.containsKey);
    if (allPresent) {
      rawBytes = _reassembleVerifiedChunks(chunksMap, totalChunks);
    } else if (chunksMap.isNotEmpty) {
      rawBytes = _buildPartialRawBytes(
        existingRawBytes: existing?.rawBytes,
        expectedBytes: expectedBytes,
        chunksMap: chunksMap,
      );
    }

    final verifiedChunkData = <int, Uint8List>{
      for (final entry in chunksMap.entries)
        entry.key: Uint8List.fromList(entry.value.data),
    };

    await repo.saveArtifact(
      RawSyncArtifact(
        sessionUuid: sessionId,
        pathOrBlobRef: rawArtifactPathOrRef,
        byteLength: rawBytes?.length ?? expectedBytes,
        contentDigest: contentDigest,
        chunkBitmap: _bitmapFromVerified(cursor, totalChunks),
        verifiedAt: existing?.verifiedAt,
        committedAt: null,
        rawBytes: rawBytes,
        verifiedChunkData: verifiedChunkData,
      ),
    );
  }

  static Uint8List _buildPartialRawBytes({
    required Uint8List? existingRawBytes,
    required int expectedBytes,
    required Map<int, ChunkPayload> chunksMap,
  }) {
    final size = expectedBytes > 0 ? expectedBytes : 0;
    final buffer = Uint8List(size);
    if (existingRawBytes != null) {
      final copyLen =
          existingRawBytes.length < buffer.length ? existingRawBytes.length : buffer.length;
      buffer.setRange(0, copyLen, existingRawBytes);
    }
    for (final entry in chunksMap.entries) {
      final payload = entry.value;
      final offset = payload.offsetBytes;
      final end = offset + payload.data.length;
      if (offset < 0 || end > buffer.length) continue;
      buffer.setRange(offset, end, payload.data);
    }
    return buffer;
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
    final existingArtifact = await artifactRepository?.getArtifact(sessionId);
    if (existingArtifact?.committedAt != null) {
      // Idempotent: artifact already committed. Do not duplicate raw artifacts.
      _cursors[sessionId] = await _loadPersistedCursor(
        sessionId: sessionId,
        totalChunks: totalChunks,
      );
      if (stateMachine.state != SyncState.awaitingDeviceAck &&
          stateMachine.state != SyncState.synced &&
          stateMachine.state != SyncState.deleted) {
        _transitionToAwaitingDeviceAck('already committed');
      }
      return;
    }

    // Move into transferring flow if possible
    if (stateMachine.state == SyncState.disconnected ||
        stateMachine.state == SyncState.ready) {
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

    var cursor = await _loadPersistedCursor(
      sessionId: sessionId,
      totalChunks: totalChunks,
    );
    _cursors[sessionId] = cursor;
    final chunksMap = _verifiedChunks.putIfAbsent(
      sessionId,
      () => <int, ChunkPayload>{},
    );
    await _restoreVerifiedChunksFromPersistedArtifact(
      sessionId: sessionId,
      totalChunks: totalChunks,
      cursor: cursor,
      chunksMap: chunksMap,
    );

    // Rebuild cursor from chunks actually available to avoid corrupt reassembly.
    var rebuilt = SyncResumeCursor(deviceId: deviceId, sessionId: sessionId);
    for (var i = 0; i < totalChunks; i++) {
      if (chunksMap.containsKey(i)) rebuilt = rebuilt.markVerified(i);
    }
    cursor = rebuilt;
    _cursors[sessionId] = cursor;

    // Fetch missing chunks from first missing onward
    for (var i = cursor.firstMissingChunkIndex(totalChunks: totalChunks);
        i < totalChunks;
        i++) {
      if (cursor.verifiedChunkIndices.contains(i)) continue;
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
        stateMachine.transitionTo(
          SyncState.failedTerminal,
          reason: 'empty chunk not last',
        );
        return;
      }
      stateMachine.transitionTo(SyncState.verifyingChunk, reason: 'verify chunk $i');
      chunksMap[i] = payload;
      cursor = cursor.markVerified(i);
      _cursors[sessionId] = cursor;
      await _persistPartialArtifact(
        sessionId: sessionId,
        rawArtifactPathOrRef: rawArtifactPathOrRef,
        expectedBytes: sessionMetadata.expectedBytes,
        contentDigest: sessionMetadata.digest,
        cursor: cursor,
        totalChunks: totalChunks,
        chunksMap: chunksMap,
      );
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
    // Artifact must be committed before device ACK.
    stateMachine.transitionTo(SyncState.committingLocal, reason: 'commit local');
    await repository.saveCandidateEvents(decodedEvents);
    await repository.saveCommittedSession(sessionMetadata);
    final now = DateTime.now();
    final artifact = RawSyncArtifact(
      sessionUuid: sessionId,
      pathOrBlobRef: rawArtifactPathOrRef,
      byteLength: artifactBytes.length,
      contentDigest: sessionMetadata.digest,
      chunkBitmap: _bitmapFromVerified(cursor, totalChunks),
      verifiedAt: now,
      committedAt: now,
      rawBytes: Uint8List.fromList(artifactBytes),
    );
    await artifactRepository?.saveArtifact(artifact);

    stateMachine.transitionTo(SyncState.awaitingDeviceAck, reason: 'await device ack');
  }

  void _transitionToAwaitingDeviceAck(String reason) {
    // Best-effort transition to awaitingDeviceAck for idempotent resume cases.
    final sm = stateMachine;
    if (sm.state == SyncState.awaitingDeviceAck) return;
    if (sm.state == SyncState.disconnected) {
      sm.transitionTo(SyncState.connecting, reason: reason);
      sm.transitionTo(SyncState.discovering, reason: reason);
      sm.transitionTo(SyncState.negotiating, reason: reason);
      sm.transitionTo(SyncState.indexing, reason: reason);
      sm.transitionTo(SyncState.ready, reason: reason);
      sm.transitionTo(SyncState.transferring, reason: reason);
      sm.transitionTo(SyncState.verifyingChunk, reason: reason);
      sm.transitionTo(SyncState.verifyingSession, reason: reason);
      sm.transitionTo(SyncState.committingLocal, reason: reason);
      sm.transitionTo(SyncState.awaitingDeviceAck, reason: reason);
      return;
    }
    if (sm.state == SyncState.ready) {
      sm.transitionTo(SyncState.transferring, reason: reason);
      sm.transitionTo(SyncState.verifyingChunk, reason: reason);
      sm.transitionTo(SyncState.verifyingSession, reason: reason);
      sm.transitionTo(SyncState.committingLocal, reason: reason);
      sm.transitionTo(SyncState.awaitingDeviceAck, reason: reason);
      return;
    }
    if (sm.state == SyncState.transferring) {
      sm.transitionTo(SyncState.verifyingChunk, reason: reason);
      sm.transitionTo(SyncState.verifyingSession, reason: reason);
      sm.transitionTo(SyncState.committingLocal, reason: reason);
      sm.transitionTo(SyncState.awaitingDeviceAck, reason: reason);
      return;
    }
  }

  Future<void> _restoreVerifiedChunksFromPersistedArtifact({
    required String sessionId,
    required int totalChunks,
    required SyncResumeCursor cursor,
    required Map<int, ChunkPayload> chunksMap,
  }) async {
    if (chunksMap.length == cursor.verifiedChunkIndices.length &&
        cursor.verifiedChunkIndices.every(chunksMap.containsKey)) {
      return;
    }
    final persisted = await artifactRepository?.getArtifact(sessionId);
    final data = persisted?.verifiedChunkData;
    if (data == null || data.isEmpty) return;

    for (final entry in data.entries) {
      final index = entry.key;
      if (index < 0 || index >= totalChunks) continue;
      if (!cursor.verifiedChunkIndices.contains(index)) continue;
      chunksMap.putIfAbsent(
        index,
        () => ChunkPayload(
          id: SyncChunkId(
            deviceId: deviceId,
            sessionId: sessionId,
            chunkIndex: index,
          ),
          offsetBytes: 0,
          lengthBytes: entry.value.length,
          data: Uint8List.fromList(entry.value),
          isLast: index == totalChunks - 1,
        ),
      );
    }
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
  /// DRAFT/TBD: prefers the framed session-file v0 parser when the artifact
  /// looks like a draft framed session file, then falls back to the legacy
  /// 64-byte aligned scan heuristic for compatibility with older/mock artifacts.
  /// Final session parsing should follow the frozen protocol layout.
  static List<CandidateEvent> decodeCandidateEventsFromArtifact(
    Uint8List artifactBytes, {
    required String deviceId,
    required String sessionId,
  }) {
    // DRAFT/TBD: try framed session-file parsing first (promoted from test helper).
    try {
      final parsed = SessionFileV0Draft.parse(
        artifactBytes,
        verifyCrc16Placeholder: true,
      );
      if (parsed.events.isNotEmpty) {
        final decoded = <CandidateEvent>[];
        final seenSeqs = <int>{};
        for (final record in parsed.events) {
          if (seenSeqs.contains(record.eventSequence)) continue;
          seenSeqs.add(record.eventSequence);
          decoded.add(
            _candidateEventFromRecord(
              record,
              deviceId: deviceId,
              sessionId: sessionId,
            ),
          );
        }
        if (decoded.isNotEmpty) return decoded;
      }
    } catch (_) {
      // Fall back to legacy heuristic scan below.
    }

    final recordSize = ProtocolV0Draft.candidateEventRecordBytes;
    final decoded = <CandidateEvent>[];
    final seenSeqs = <int>{};
    for (var offset = 0;
        offset + recordSize <= artifactBytes.length;
        offset += recordSize) {
      final window =
          Uint8List.sublistView(artifactBytes, offset, offset + recordSize);
      if (window[ProtocolV0Draft.schemaVersionOffset] !=
          ProtocolV0Draft.schemaVersion) {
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
          _candidateEventFromRecord(
            record,
            deviceId: deviceId,
            sessionId: sessionId,
          ),
        );
      } catch (_) {
        // Not a candidate event record window; ignore.
      }
    }
    return decoded;
  }

  static CandidateEvent _candidateEventFromRecord(
    CandidateEventRecordV0Draft record, {
    required String deviceId,
    required String sessionId,
  }) {
    return CandidateEvent(
      deviceId: deviceId,
      sessionUuid: sessionId,
      eventSeq: record.eventSequence,
      startMs: record.eventStartMs,
      durationMs: record.totalDurationMs,
      schemaVersion: record.schemaVersion,
      qualityFlags: record.qualityFlags,
      crcOk: record.crc16PlaceholderValid,
      rawBytes: Uint8List.fromList(record.rawBytes),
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
    );
  }
}