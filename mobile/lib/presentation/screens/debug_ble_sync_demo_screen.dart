import 'dart:typed_data';

import 'package:flutter/material.dart';

import '../../data/repositories/in_memory_session_repository.dart';
import '../../data/repositories/in_memory_sync_artifact_repository.dart';
import '../../domain/entities/session.dart';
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

class DebugBleSyncDemoResult {
  const DebugBleSyncDemoResult({
    required this.finalState,
    required this.committedEventCount,
    required this.artifactByteLength,
    required this.artifactCommitted,
    required this.transferControlOps,
    required this.chunkCount,
  });

  final SyncState finalState;
  final int committedEventCount;
  final int artifactByteLength;
  final bool artifactCommitted;
  final List<BleGattTransferOp> transferControlOps;
  final int chunkCount;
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
  });

  final Uint8List? artifactBytes;
  final String sessionUuid;
  final String deviceId;
  final int chunkSize;

  @override
  State<DebugBleSyncDemoScreen> createState() =>
      _DebugBleSyncDemoScreenState();
}

class _DebugBleSyncDemoScreenState extends State<DebugBleSyncDemoScreen> {
  bool _running = false;
  String? _error;
  DebugBleSyncDemoResult? _result;

  Future<void> _runDemo() async {
    setState(() {
      _running = true;
      _error = null;
      _result = null;
    });

    try {
      final artifact = widget.artifactBytes ?? sessionFileV0ExampleBytes();
      final gatt = FakeBleGattClient(deviceId: widget.deviceId);
      gatt.setSessionArtifactAsChunks(
        widget.sessionUuid,
        artifactBytes: artifact,
        chunkSize: widget.chunkSize,
      );

      final transport = BleGattTransportAdapter(gattClient: gatt);
      final sessionRepo = InMemorySessionRepository();
      final artifactRepo = InMemorySyncArtifactRepository();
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
          ],
        ],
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
