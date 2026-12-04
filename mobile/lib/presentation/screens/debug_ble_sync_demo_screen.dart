import 'dart:io';
import 'dart:typed_data';

import 'package:flutter/material.dart';

import '../../data/repositories/in_memory_session_repository.dart';
import '../../data/repositories/in_memory_sync_artifact_repository.dart';
import '../../data/repositories/local_session_repository.dart';
import '../../data/repositories/local_sync_artifact_repository.dart';
import '../../domain/entities/session.dart';
import '../../protocol/session_file_v0.dart';
import '../../sync/ble_gatt_client.dart';
import '../../sync/ble_gatt_transport_adapter.dart';
import '../../sync/fake_ble_gatt_client.dart';
import '../../sync/session_sync_orchestrator.dart';
import '../../sync/sync_state.dart';

/// Draft session-file golden artifact (protocol/golden/session-file-v0-example.bin).
/// DRAFT/TBD/NOT FINAL - debug/demo only.
const String kSessionFileV0ExampleHex =
    '010080000000000050445348000000006677302e302e302d6472616674'
    '000000010001001000d007c8000000100000001000000010000000100000'
    '001000000010000001000100010001010063616c2d64726166742d303031'
    '00000000000000007c291f940100000123456789abcdef0123456789abcdef'
    '01000000400000000100000014ae000044a0826302004000010000000000'
    '0100000039300000a40178008c00a000e80338ff2c01a00f6400e0fc2c01'
    '78005a008403c8002c01c2010a00fbff1400000000000080000000000000'
    '4b997a9897f5030012000100000000000100000002000000f60000000000'
    '000023267180040040000100000050445354000000010123456789abcdef'
    '0123456789abcdef01000000010000000100000042010000709d730a0000'
    '0000000000000000000000000000572e00009bf72cbb';

/// Session UUID embedded in the draft session-file golden artifact.
const String kSessionFileV0ExampleSessionUuid =
    '01234567-89ab-cdef-0123-456789abcdef';

Uint8List decodeHexBytes(String hex) {
  if (hex.length.isOdd) {
    throw ArgumentError.value(hex, 'hex', 'must have even length');
  }
  final bytes = Uint8List(hex.length ~/ 2);
  for (var i = 0; i < hex.length; i += 2) {
    bytes[i ~/ 2] = int.parse(hex.substring(i, i + 2), radix: 16);
  }
  return bytes;
}

Uint8List sessionFileV0ExampleBytes() => decodeHexBytes(kSessionFileV0ExampleHex);

String formatDraftSessionUuid(List<int> bytes) {
  final hex = bytes.map((b) => b.toRadixString(16).padLeft(2, '0')).join();
  return '${hex.substring(0, 8)}-${hex.substring(8, 12)}-'
      '${hex.substring(12, 16)}-${hex.substring(16, 20)}-'
      '${hex.substring(20, 32)}';
}

DebugBleSyncParsedSessionSummary parseDebugBleSyncSessionSummary(
  Uint8List bytes,
) {
  try {
    final parsed = SessionFileV0Draft.parse(
      bytes,
      verifyCrc16Placeholder: false,
    );
    final header = parsed.header;
    final trailer = parsed.trailer;
    final sessionUuidBytes =
        header?.deviceSessionUuid ?? trailer?.deviceSessionUuid;

    final checkpointFrames = parsed.frames
        .where((f) => f.frameType == SessionFileV0DraftFrameType.checkpoint)
        .toList(growable: false);
    final checkpoints = <DebugBleSyncCheckpointSummary>[];
    for (var i = 0; i < parsed.checkpoints.length; i++) {
      final cp = parsed.checkpoints[i];
      final seqOrId =
          i < checkpointFrames.length ? checkpointFrames[i].seqOrId : -1;
      checkpoints.add(
        DebugBleSyncCheckpointSummary(
          seqOrId: seqOrId,
          checkpointVersion: cp.checkpointVersion,
          flags: cp.flags,
          committedEventCount: cp.committedEventCount,
          nextSequence: cp.nextSequence,
          committedWritePos: cp.committedWritePos,
          sessionDigestPartial: cp.sessionDigestPartial,
        ),
      );
    }

    return DebugBleSyncParsedSessionSummary(
      sessionUuid: sessionUuidBytes == null
          ? null
          : formatDraftSessionUuid(sessionUuidBytes),
      headerEventCount: header?.eventCount,
      trailerFinalEventCount: trailer?.finalEventCount,
      parsedEventCount: parsed.events.length,
      headerSessionStatus: header?.sessionStatus,
      trailerSessionStatus: trailer?.sessionStatus,
      headerCrcPlaceholderValid: header?.crc16PlaceholderValid,
      trailerCrcPlaceholderValid: trailer?.crc16PlaceholderValid,
      framePayloadCrcPlaceholderValidFlags: parsed.frames
          .map((f) => f.payloadCrc16PlaceholderValid)
          .toList(growable: false),
      checkpointCount: parsed.checkpoints.length,
      checkpoints:
          List<DebugBleSyncCheckpointSummary>.unmodifiable(checkpoints),
      parseError: null,
    );
  } catch (e) {
    return DebugBleSyncParsedSessionSummary(
      sessionUuid: null,
      headerEventCount: null,
      trailerFinalEventCount: null,
      parsedEventCount: 0,
      headerSessionStatus: null,
      trailerSessionStatus: null,
      headerCrcPlaceholderValid: null,
      trailerCrcPlaceholderValid: null,
      framePayloadCrcPlaceholderValidFlags: const <bool>[],
      checkpointCount: 0,
      checkpoints: const <DebugBleSyncCheckpointSummary>[],
      parseError: '$e',
    );
  }
}

class DebugBleSyncParsedSessionSummary {
  const DebugBleSyncParsedSessionSummary({
    required this.sessionUuid,
    required this.headerEventCount,
    required this.trailerFinalEventCount,
    required this.parsedEventCount,
    required this.headerSessionStatus,
    required this.trailerSessionStatus,
    required this.headerCrcPlaceholderValid,
    required this.trailerCrcPlaceholderValid,
    required this.framePayloadCrcPlaceholderValidFlags,
    required this.checkpointCount,
    required this.checkpoints,
    required this.parseError,
  });

  final String? sessionUuid;
  final int? headerEventCount;
  final int? trailerFinalEventCount;
  final int parsedEventCount;
  final int? headerSessionStatus;
  final int? trailerSessionStatus;
  final bool? headerCrcPlaceholderValid;
  final bool? trailerCrcPlaceholderValid;
  final List<bool> framePayloadCrcPlaceholderValidFlags;
  final int checkpointCount;
  final List<DebugBleSyncCheckpointSummary> checkpoints;
  final String? parseError;

  bool get allFramePayloadCrcPlaceholderValid =>
      framePayloadCrcPlaceholderValidFlags.every((v) => v);
}

class DebugBleSyncCheckpointSummary {
  const DebugBleSyncCheckpointSummary({
    required this.seqOrId,
    required this.checkpointVersion,
    required this.flags,
    required this.committedEventCount,
    required this.nextSequence,
    required this.committedWritePos,
    required this.sessionDigestPartial,
  });

  final int seqOrId;
  final int checkpointVersion;
  final int flags;
  final int committedEventCount;
  final int nextSequence;
  final int committedWritePos;
  final int sessionDigestPartial;
}

class DebugBleSyncDemoResult {
  const DebugBleSyncDemoResult({
    required this.finalState,
    required this.committedEventCount,
    required this.artifactByteLength,
    required this.artifactCommitted,
    required this.transferControlOps,
    required this.chunkCount,
    required this.parsedSessionSummary,
    this.fileBackedRepoUsed = false,
    this.fileBackedRepoDir,
    this.persistenceVerifiedAcrossInstances = false,
    this.reloadedArtifactByteLength,
    this.fileBackedSessionRepoUsed = false,
    this.fileBackedSessionRepoDir,
    this.sessionPersistenceVerifiedAcrossInstances = false,
    this.reloadedCommittedSessionUuid,
    this.reloadedCommittedEventCount,
  });

  final SyncState finalState;
  final int committedEventCount;
  final int artifactByteLength;
  final bool artifactCommitted;
  final List<BleGattTransferOp> transferControlOps;
  final int chunkCount;
  final DebugBleSyncParsedSessionSummary parsedSessionSummary;

  /// DEBUG/DEMO: true when LocalSyncArtifactRepository (file-backed, temp dir)
  /// was used instead of in-memory repo.
  final bool fileBackedRepoUsed;

  /// DEBUG/DEMO: temp dir used for file-backed repo, if any.
  final String? fileBackedRepoDir;

  /// DEBUG/DEMO: true when a fresh repo instance read back the committed
  /// artifact from the same temp dir (persistence proof).
  final bool persistenceVerifiedAcrossInstances;

  /// DEBUG/DEMO: byte length read by the second repo instance, if checked.
  final int? reloadedArtifactByteLength;

  /// DEBUG/DEMO: true when LocalSessionRepository (file-backed, temp dir,
  /// DRAFT/TBD stub - no Drift/SQLite) was used instead of in-memory repo.
  final bool fileBackedSessionRepoUsed;

  /// DEBUG/DEMO: temp dir used for file-backed session repo, if any.
  final String? fileBackedSessionRepoDir;

  /// DEBUG/DEMO: true when a fresh LocalSessionRepository instance read back
  /// the committed session from the same temp dir (persistence proof).
  final bool sessionPersistenceVerifiedAcrossInstances;

  /// DEBUG/DEMO: session UUID read back by the second session repo instance.
  final String? reloadedCommittedSessionUuid;

  /// DEBUG/DEMO: candidate event count read back by the second session repo
  /// instance.
  final int? reloadedCommittedEventCount;
}

/// DEBUG/DEMO screen: exercises FakeBleGattClient + BleGattTransportAdapter +
/// SessionSyncOrchestrator against a draft session-file golden artifact.
///
/// Not for production use. No real BLE, no production claims.
class DebugBleSyncDemoScreen extends StatefulWidget {
  const DebugBleSyncDemoScreen({
    super.key,
    this.artifactBytes,
    this.sessionUuid = kSessionFileV0ExampleSessionUuid,
    this.deviceId = 'debug-device-001',
    this.chunkSize = 64,
    this.useFileBackedArtifactRepo = false,
    this.fileBackedArtifactRepoDir,
    this.useFileBackedSessionRepo = false,
    this.fileBackedSessionRepoDir,
  });

  final Uint8List? artifactBytes;
  final String sessionUuid;
  final String deviceId;
  final int chunkSize;

  /// DEBUG/DEMO: when true, uses LocalSyncArtifactRepository in a temp dir and
  /// proves persistence by reading back with a fresh repo instance.
  final bool useFileBackedArtifactRepo;

  /// DEBUG/DEMO: optional temp/base dir for file-backed repo. When omitted and
  /// [useFileBackedArtifactRepo] is true, a system temp dir is created.
  final Directory? fileBackedArtifactRepoDir;

  /// DEBUG/DEMO: when true, uses LocalSessionRepository (file-backed JSON,
  /// DRAFT/TBD stub - no Drift/SQLite) in a temp dir and proves persistence by
  /// reading back with a fresh repo instance.
  final bool useFileBackedSessionRepo;

  /// DEBUG/DEMO: optional temp/base dir for file-backed session repo. When
  /// omitted and [useFileBackedSessionRepo] is true, a temp dir is created and
  /// reused across runs in this screen state.
  final Directory? fileBackedSessionRepoDir;

  @override
  State<DebugBleSyncDemoScreen> createState() =>
      _DebugBleSyncDemoScreenState();
}

class _DebugBleSyncDemoScreenState extends State<DebugBleSyncDemoScreen> {
  bool _running = false;
  String? _error;
  DebugBleSyncDemoResult? _result;
  late bool _useFileBackedRepo;
  late bool _useFileBackedSessionRepo;
  Directory? _sessionRepoDir;

  @override
  void initState() {
    super.initState();
    _useFileBackedRepo = widget.useFileBackedArtifactRepo;
    _useFileBackedSessionRepo = widget.useFileBackedSessionRepo;
    _sessionRepoDir = widget.fileBackedSessionRepoDir;
  }

  Future<void> _runDemo() async {
    setState(() {
      _running = true;
      _error = null;
      _result = null;
    });

    Directory? fileBackedRepoDir;
    try {
      final artifact = widget.artifactBytes ?? sessionFileV0ExampleBytes();
      final gatt = FakeBleGattClient(deviceId: widget.deviceId);
      gatt.setSessionArtifactAsChunks(
        widget.sessionUuid,
        artifactBytes: artifact,
        chunkSize: widget.chunkSize,
      );

      final transport = BleGattTransportAdapter(gattClient: gatt);
      final useFileBackedSessionRepo = _useFileBackedSessionRepo;
      if (useFileBackedSessionRepo && _sessionRepoDir == null) {
        _sessionRepoDir = widget.fileBackedSessionRepoDir ??
            Directory.systemTemp.createTempSync('debug_ble_sync_demo_sessions_');
      }
      final sessionRepoDir = useFileBackedSessionRepo ? _sessionRepoDir : null;
      final sessionRepo = useFileBackedSessionRepo
          ? LocalSessionRepository(baseDir: sessionRepoDir!)
          : InMemorySessionRepository();
      final useFileBackedRepo = _useFileBackedRepo;
      if (useFileBackedRepo) {
        fileBackedRepoDir = widget.fileBackedArtifactRepoDir ??
            Directory.systemTemp.createTempSync('debug_ble_sync_demo_artifacts_');
      }
      final artifactRepo = useFileBackedRepo
          ? LocalSyncArtifactRepository(baseDir: fileBackedRepoDir!)
          : InMemorySyncArtifactRepository();
      final orchestrator = SessionSyncOrchestrator(
        deviceId: widget.deviceId,
        transport: transport,
        repository: sessionRepo,
        artifactRepository: artifactRepo,
      );

      final session = Session(
        sessionUuid: widget.sessionUuid,
        deviceId: widget.deviceId,
        playerId: 'debug-player',
        setupId: 'debug-setup',
        sport: 'padel',
        startMonoMs: 0,
        firmwareVersion: 'debug-fw',
        protocolVersion: 'v0-draft',
        schemaVersion: 0,
        eventCount: 1,
        expectedBytes: artifact.length,
        digest: 'draft-golden-session-file-v0',
        integrityStatus: 'pending',
        syncState: SessionSyncState.discovered,
      );

      final totalChunks = gatt.chunksForSession(widget.sessionUuid).length;
      await orchestrator.startOrResumeTransfer(
        sessionId: widget.sessionUuid,
        totalChunks: totalChunks,
        sessionMetadata: session,
        rawArtifactPathOrRef: 'debug/${widget.sessionUuid}.bin',
      );

      if (orchestrator.stateMachine.state == SyncState.awaitingDeviceAck) {
        await orchestrator.acknowledgeCommitted(widget.sessionUuid);
      }

      final committed = await sessionRepo.getSession(widget.sessionUuid);
      final storedArtifact =
          await artifactRepo.getArtifact(widget.sessionUuid);
      final events =
          await sessionRepo.listCandidateEvents(widget.sessionUuid);

      // DEBUG/DEMO persistence proof: read back with a fresh repo instance.
      var persistenceVerifiedAcrossInstances = false;
      int? reloadedArtifactByteLength;
      if (useFileBackedRepo && fileBackedRepoDir != null) {
        final repo2 = LocalSyncArtifactRepository(baseDir: fileBackedRepoDir);
        final reloaded = await repo2.getArtifact(widget.sessionUuid);
        reloadedArtifactByteLength = reloaded?.byteLength;
        persistenceVerifiedAcrossInstances = reloaded != null &&
            reloaded.byteLength == storedArtifact?.byteLength &&
            reloaded.committedAt != null &&
            reloaded.rawBytes != null &&
            reloaded.rawBytes!.length == storedArtifact?.rawBytes?.length;
      }

      // DEBUG/DEMO persistence proof (session repo): read back with a fresh
      // LocalSessionRepository instance from the same temp dir.
      var sessionPersistenceVerifiedAcrossInstances = false;
      String? reloadedCommittedSessionUuid;
      int? reloadedCommittedEventCount;
      if (useFileBackedSessionRepo && sessionRepoDir != null) {
        final sessionRepo2 = LocalSessionRepository(baseDir: sessionRepoDir);
        final reloadedSession =
            await sessionRepo2.getSession(widget.sessionUuid);
        final reloadedEvents =
            await sessionRepo2.listCandidateEvents(widget.sessionUuid);
        reloadedCommittedSessionUuid = reloadedSession?.sessionUuid;
        reloadedCommittedEventCount = reloadedEvents.length;
        sessionPersistenceVerifiedAcrossInstances = reloadedSession != null &&
            reloadedSession.sessionUuid == committed?.sessionUuid &&
            reloadedEvents.length == events.length &&
            reloadedEvents.isNotEmpty &&
            reloadedEvents.first.eventSeq == events.first.eventSeq;
      }

      final artifactForParse = storedArtifact?.rawBytes ?? artifact;
      final parsedSummary = parseDebugBleSyncSessionSummary(artifactForParse);

      if (!mounted) return;
      setState(() {
        _result = DebugBleSyncDemoResult(
          finalState: orchestrator.stateMachine.state,
          committedEventCount: events.length,
          artifactByteLength: storedArtifact?.byteLength ?? 0,
          artifactCommitted: storedArtifact?.committedAt != null,
          transferControlOps: gatt.transferCommands
              .map((c) => c.op)
              .toList(growable: false),
          chunkCount: totalChunks,
          parsedSessionSummary: parsedSummary,
          fileBackedRepoUsed: useFileBackedRepo,
          fileBackedRepoDir: fileBackedRepoDir?.path,
          persistenceVerifiedAcrossInstances:
              persistenceVerifiedAcrossInstances,
          reloadedArtifactByteLength: reloadedArtifactByteLength,
          fileBackedSessionRepoUsed: useFileBackedSessionRepo,
          fileBackedSessionRepoDir: sessionRepoDir?.path,
          sessionPersistenceVerifiedAcrossInstances:
              sessionPersistenceVerifiedAcrossInstances,
          reloadedCommittedSessionUuid: reloadedCommittedSessionUuid,
          reloadedCommittedEventCount: reloadedCommittedEventCount,
        );
        _running = false;
        if (committed == null) {
          _error = 'Session was not committed';
        }
      });
    } catch (e) {
      if (!mounted) return;
      setState(() {
        _error = '$e';
        _running = false;
      });
    }
  }

  @override
  Widget build(BuildContext context) {
    final theme = Theme.of(context);
    final result = _result;
    return Scaffold(
      appBar: AppBar(
        title: const Text('DEBUG BLE Sync Demo'),
      ),
      body: ListView(
        padding: const EdgeInsets.all(16),
        children: [
          Card(
            color: theme.colorScheme.errorContainer,
            child: Padding(
              padding: const EdgeInsets.all(16),
              child: Text(
                'DEBUG / DEMO ONLY — NOT FOR PRODUCTION.\n'
                'Exercises FakeBleGattClient + BleGattTransportAdapter + '
                'SessionSyncOrchestrator against a draft session-file golden artifact. '
                'No real BLE. No production claims.',
                key: const Key('debug-demo-banner'),
                style: TextStyle(color: theme.colorScheme.onErrorContainer),
              ),
            ),
          ),
          const SizedBox(height: 12),
          Card(
            child: Padding(
              padding: const EdgeInsets.all(16),
              child: Column(
                crossAxisAlignment: CrossAxisAlignment.start,
                children: [
                  Text('Draft golden artifact',
                      style: theme.textTheme.titleMedium),
                  const SizedBox(height: 8),
                  _kv('Source', 'protocol/golden/session-file-v0-example.bin (DRAFT)'),
                  _kv('Session UUID', widget.sessionUuid),
                  _kv('Device ID', widget.deviceId),
                  _kv('Chunk size', '${widget.chunkSize} bytes'),
                  _kv(
                    'Artifact bytes',
                    '${(widget.artifactBytes ?? sessionFileV0ExampleBytes()).length}',
                  ),
                ],
              ),
            ),
          ),
          const SizedBox(height: 12),
          Card(
            child: SwitchListTile(
              key: const Key('debug-demo-use-file-backed-repo'),
              title: const Text('Use file-backed SyncArtifactRepository (temp dir)'),
              subtitle: const Text(
                'DEBUG/DEMO: persists artifact to temp dir and reads it back with '
                'a fresh repo instance to prove persistence.',
              ),
              value: _useFileBackedRepo,
              onChanged: _running
                  ? null
                  : (value) {
                      setState(() {
                        _useFileBackedRepo = value;
                      });
                    },
            ),
          ),
          const SizedBox(height: 12),
          Card(
            child: SwitchListTile(
              key: const Key('debug-demo-use-file-backed-session-repo'),
              title: const Text(
                'Use file-backed SessionRepository (temp dir, DRAFT/TBD)',
              ),
              subtitle: const Text(
                'DEBUG/DEMO DRAFT/TBD: LocalSessionRepository JSON stub (no Drift/SQLite). '
                'Persists committed session to temp dir and reads it back with a fresh '
                'repo instance; same temp dir is reused across runs in this screen.',
              ),
              value: _useFileBackedSessionRepo,
              onChanged: _running
                  ? null
                  : (value) {
                      setState(() {
                        _useFileBackedSessionRepo = value;
                      });
                    },
            ),
          ),
          const SizedBox(height: 12),
          FilledButton.icon(
            key: const Key('run-debug-ble-sync-demo'),
            onPressed: _running ? null : _runDemo,
            icon: _running
                ? const SizedBox(
                    width: 16,
                    height: 16,
                    child: CircularProgressIndicator(strokeWidth: 2),
                  )
                : const Icon(Icons.play_arrow),
            label: Text(_running ? 'Running demo...' : 'Run debug BLE sync demo'),
          ),
          if (_error != null) ...[
            const SizedBox(height: 12),
            Card(
              color: theme.colorScheme.errorContainer,
              child: Padding(
                padding: const EdgeInsets.all(16),
                child: Text(
                  'Error: $_error',
                  key: const Key('debug-demo-error'),
                  style: TextStyle(color: theme.colorScheme.onErrorContainer),
                ),
              ),
            ),
          ],
          if (result != null) ...[
            const SizedBox(height: 12),
            Card(
              child: Padding(
                padding: const EdgeInsets.all(16),
                child: Column(
                  crossAxisAlignment: CrossAxisAlignment.start,
                  children: [
                    Text('Demo result', style: theme.textTheme.titleMedium),
                    const SizedBox(height: 8),
                    _kv('Final state', result.finalState.name,
                        key: const Key('debug-demo-final-state')),
                    _kv('Chunks transferred', '${result.chunkCount}',
                        key: const Key('debug-demo-chunk-count')),
                    _kv('Committed events', '${result.committedEventCount}',
                        key: const Key('debug-demo-event-count')),
                    _kv('Artifact bytes', '${result.artifactByteLength}',
                        key: const Key('debug-demo-artifact-bytes')),
                    _kv(
                      'Artifact committed',
                      result.artifactCommitted ? 'yes' : 'no',
                      key: const Key('debug-demo-artifact-committed'),
                    ),
                    _kv(
                      'File-backed repo used',
                      result.fileBackedRepoUsed ? 'yes' : 'no',
                      key: const Key('debug-demo-file-backed-repo-used'),
                    ),
                    if (result.fileBackedRepoUsed) ...[
                      _kv(
                        'Persistence verified (2nd repo instance)',
                        result.persistenceVerifiedAcrossInstances ? 'yes' : 'no',
                        key: const Key('debug-demo-persistence-verified'),
                      ),
                      _kv(
                        'Reloaded artifact bytes (2nd instance)',
                        result.reloadedArtifactByteLength?.toString() ?? 'n/a',
                        key: const Key('debug-demo-reloaded-artifact-bytes'),
                      ),
                      _kv(
                        'File-backed repo dir',
                        result.fileBackedRepoDir ?? 'n/a',
                        key: const Key('debug-demo-file-backed-repo-dir'),
                      ),
                    ],
                    _kv(
                      'File-backed session repo used (DRAFT/TBD)',
                      result.fileBackedSessionRepoUsed ? 'yes' : 'no',
                      key: const Key('debug-demo-file-backed-session-repo-used'),
                    ),
                    if (result.fileBackedSessionRepoUsed) ...[
                      _kv(
                        'Session persistence verified (2nd repo instance)',
                        result.sessionPersistenceVerifiedAcrossInstances
                            ? 'yes'
                            : 'no',
                        key: const Key(
                          'debug-demo-session-persistence-verified',
                        ),
                      ),
                      _kv(
                        'Reloaded session UUID (2nd instance)',
                        result.reloadedCommittedSessionUuid ?? 'n/a',
                        key: const Key('debug-demo-reloaded-session-uuid'),
                      ),
                      _kv(
                        'Reloaded committed events (2nd instance)',
                        result.reloadedCommittedEventCount?.toString() ?? 'n/a',
                        key: const Key('debug-demo-reloaded-session-event-count'),
                      ),
                      _kv(
                        'File-backed session repo dir (DRAFT/TBD)',
                        result.fileBackedSessionRepoDir ?? 'n/a',
                        key: const Key('debug-demo-file-backed-session-repo-dir'),
                      ),
                    ],
                    const SizedBox(height: 8),
                    Text('GATT transfer ops',
                        style: theme.textTheme.titleSmall),
                    const SizedBox(height: 4),
                    Text(
                      result.transferControlOps.map((op) => op.name).join(', '),
                      key: const Key('debug-demo-gatt-ops'),
                    ),
                  ],
                ),
              ),
            ),
            const SizedBox(height: 12),
            _buildParsedSessionSummaryCard(theme, result.parsedSessionSummary),
          ],
        ],
      ),
    );
  }

  Widget _buildParsedSessionSummaryCard(
    ThemeData theme,
    DebugBleSyncParsedSessionSummary summary,
  ) {
    String yn(bool? value) {
      if (value == null) return 'n/a';
      return value ? 'yes' : 'no';
    }

    String statusText(int? value) {
      if (value == null) return 'n/a';
      return '$value';
    }

    final frameFlagsText = summary.framePayloadCrcPlaceholderValidFlags.isEmpty
        ? 'n/a'
        : summary.framePayloadCrcPlaceholderValidFlags
            .map((v) => v ? 'valid' : 'invalid')
            .join(', ');

    return Card(
      child: Padding(
        padding: const EdgeInsets.all(16),
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            Text(
              'Draft session-file summary (parsed after sync)',
              style: theme.textTheme.titleMedium,
            ),
            const SizedBox(height: 4),
            Text(
              'DRAFT/TBD/NOT FINAL — parsed via SessionFileV0Draft.',
              style: theme.textTheme.bodySmall,
            ),
            const SizedBox(height: 8),
            if (summary.parseError != null)
              _kv(
                'Parse error',
                summary.parseError!,
                key: const Key('debug-demo-parsed-parse-error'),
              )
            else ...[
              _kv(
                'Session UUID',
                summary.sessionUuid ?? 'n/a',
                key: const Key('debug-demo-parsed-session-uuid'),
              ),
              _kv(
                'Parsed event count',
                '${summary.parsedEventCount}',
                key: const Key('debug-demo-parsed-event-count'),
              ),
              _kv(
                'Header event count',
                summary.headerEventCount?.toString() ?? 'n/a',
                key: const Key('debug-demo-parsed-header-event-count'),
              ),
              _kv(
                'Trailer final event count',
                summary.trailerFinalEventCount?.toString() ?? 'n/a',
                key: const Key('debug-demo-parsed-trailer-event-count'),
              ),
              _kv(
                'Header session status',
                statusText(summary.headerSessionStatus),
                key: const Key('debug-demo-parsed-header-status'),
              ),
              _kv(
                'Trailer session status',
                statusText(summary.trailerSessionStatus),
                key: const Key('debug-demo-parsed-trailer-status'),
              ),
              _kv(
                'Header CRC placeholder valid',
                yn(summary.headerCrcPlaceholderValid),
                key: const Key('debug-demo-parsed-header-crc-valid'),
              ),
              _kv(
                'Trailer CRC placeholder valid',
                yn(summary.trailerCrcPlaceholderValid),
                key: const Key('debug-demo-parsed-trailer-crc-valid'),
              ),
              _kv(
                'Frame payload CRC placeholder flags',
                frameFlagsText,
                key: const Key('debug-demo-parsed-frame-payload-crc-flags'),
              ),
              _kv(
                'All frame payload CRCs valid',
                yn(summary.framePayloadCrcPlaceholderValidFlags.isEmpty
                    ? null
                    : summary.allFramePayloadCrcPlaceholderValid),
                key: const Key('debug-demo-parsed-all-frame-payload-crc-valid'),
              ),
              const SizedBox(height: 8),
              Text('Checkpoint summary', style: theme.textTheme.titleSmall),
              const SizedBox(height: 4),
              _kv(
                'Checkpoint count',
                '${summary.checkpointCount}',
                key: const Key('debug-demo-parsed-checkpoint-count'),
              ),
              for (var i = 0; i < summary.checkpoints.length; i++) ...[
                Padding(
                  padding: const EdgeInsets.only(top: 4, bottom: 2),
                  child: Text(
                    'Checkpoint ${i + 1} (seq ${summary.checkpoints[i].seqOrId})',
                    key: Key('debug-demo-parsed-checkpoint-$i-title'),
                    style: theme.textTheme.bodyMedium,
                  ),
                ),
                _kv(
                  '  version',
                  '${summary.checkpoints[i].checkpointVersion}',
                  key: Key('debug-demo-parsed-checkpoint-$i-version'),
                ),
                _kv(
                  '  flags',
                  '${summary.checkpoints[i].flags}',
                  key: Key('debug-demo-parsed-checkpoint-$i-flags'),
                ),
                _kv(
                  '  committed event count',
                  '${summary.checkpoints[i].committedEventCount}',
                  key: Key('debug-demo-parsed-checkpoint-$i-committed-event-count'),
                ),
                _kv(
                  '  next sequence',
                  '${summary.checkpoints[i].nextSequence}',
                  key: Key('debug-demo-parsed-checkpoint-$i-next-sequence'),
                ),
                _kv(
                  '  committed write pos',
                  '${summary.checkpoints[i].committedWritePos}',
                  key: Key('debug-demo-parsed-checkpoint-$i-committed-write-pos'),
                ),
                _kv(
                  '  session digest partial',
                  '${summary.checkpoints[i].sessionDigestPartial}',
                  key: Key('debug-demo-parsed-checkpoint-$i-digest-partial'),
                ),
              ],
            ],
          ],
        ),
      ),
    );
  }

  Widget _kv(String label, String value, {Key? key}) {
    return Padding(
      padding: const EdgeInsets.only(bottom: 4),
      child: Text('$label: $value', key: key),
    );
  }
}
