import 'dart:io';

import 'package:flutter/material.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:paddle_mobile/presentation/screens/debug_ble_sync_demo_screen.dart';
import 'package:paddle_mobile/sync/ble_gatt_client.dart';

void main() {
  group('DebugBleSyncDemoScreen (DEBUG/DEMO)', () {
    testWidgets('shows debug/demo banner and runs BLE sync against golden artifact',
        (tester) async {
      await tester.pumpWidget(
        const MaterialApp(home: DebugBleSyncDemoScreen()),
      );

      expect(find.text('DEBUG BLE Sync Demo'), findsOneWidget);
      expect(find.byKey(const Key('debug-demo-banner')), findsOneWidget);
      expect(
        find.textContaining('DEBUG / DEMO ONLY — NOT FOR PRODUCTION'),
        findsOneWidget,
      );
      expect(
        find.textContaining(
          'FakeBleGattClient + BleGattTransportAdapter + SessionSyncOrchestrator',
        ),
        findsOneWidget,
      );

      await tester.scrollUntilVisible(
        find.byKey(const Key('run-debug-ble-sync-demo')),
        200,
        scrollable: find.byType(Scrollable).first,
      );
      await tester.pumpAndSettle();
      await tester.tap(find.byKey(const Key('run-debug-ble-sync-demo')));
      await tester.pump();
      await tester.pumpAndSettle();

      expect(find.byKey(const Key('debug-demo-error')), findsNothing);
      expect(
        find.byKey(const Key('debug-demo-final-state')),
        findsOneWidget,
      );
      expect(find.text('Final state: synced'), findsOneWidget);
      expect(find.text('Committed events: 1'), findsOneWidget);
      expect(find.text('Artifact committed: yes'), findsOneWidget);
      expect(
        tester.widget<Text>(find.byKey(const Key('debug-demo-artifact-bytes'))).data,
        'Artifact bytes: 322',
      );

      final opsWidget = tester.widget<Text>(
        find.byKey(const Key('debug-demo-gatt-ops')),
      );
      final ops = opsWidget.data!;
      expect(ops, contains(BleGattTransferOp.requestRange.name));
      expect(ops, contains(BleGattTransferOp.commitAck.name));

      // Parsed draft session-file summary (SessionFileV0Draft).
      await tester.scrollUntilVisible(
        find.text('Draft session-file summary (parsed after sync)'),
        200,
        scrollable: find.byType(Scrollable).first,
      );
      await tester.pumpAndSettle();
      expect(
        find.text('Draft session-file summary (parsed after sync)'),
        findsOneWidget,
      );
      expect(find.byKey(const Key('debug-demo-parsed-parse-error')), findsNothing);
      expect(
        tester
            .widget<Text>(find.byKey(const Key('debug-demo-parsed-session-uuid')))
            .data,
        'Session UUID: 01234567-89ab-cdef-0123-456789abcdef',
      );
      expect(
        tester
            .widget<Text>(find.byKey(const Key('debug-demo-parsed-event-count')))
            .data,
        'Parsed event count: 1',
      );
      expect(
        tester
            .widget<Text>(
              find.byKey(const Key('debug-demo-parsed-header-event-count')),
            )
            .data,
        'Header event count: 1',
      );
      expect(
        tester
            .widget<Text>(
              find.byKey(const Key('debug-demo-parsed-trailer-event-count')),
            )
            .data,
        'Trailer final event count: 1',
      );
      expect(
        tester
            .widget<Text>(find.byKey(const Key('debug-demo-parsed-header-status')))
            .data,
        'Header session status: 1',
      );
      expect(
        tester
            .widget<Text>(find.byKey(const Key('debug-demo-parsed-trailer-status')))
            .data,
        'Trailer session status: 1',
      );
      expect(
        tester
            .widget<Text>(
              find.byKey(const Key('debug-demo-parsed-header-crc-valid')),
            )
            .data,
        'Header CRC placeholder valid: yes',
      );
      expect(
        tester
            .widget<Text>(
              find.byKey(const Key('debug-demo-parsed-trailer-crc-valid')),
            )
            .data,
        'Trailer CRC placeholder valid: yes',
      );
      expect(
        tester
            .widget<Text>(
              find.byKey(const Key('debug-demo-parsed-frame-payload-crc-flags')),
            )
            .data,
        'Frame payload CRC placeholder flags: valid, valid, valid, valid',
      );
      expect(
        tester
            .widget<Text>(
              find.byKey(
                const Key('debug-demo-parsed-all-frame-payload-crc-valid'),
              ),
            )
            .data,
        'All frame payload CRCs valid: yes',
      );
      await tester.scrollUntilVisible(
        find.byKey(const Key('debug-demo-parsed-checkpoint-count')),
        200,
        scrollable: find.byType(Scrollable).first,
      );
      await tester.pumpAndSettle();
      expect(
        tester
            .widget<Text>(
              find.byKey(const Key('debug-demo-parsed-checkpoint-count')),
            )
            .data,
        'Checkpoint count: 1',
      );
      await tester.scrollUntilVisible(
        find.byKey(
          const Key('debug-demo-parsed-checkpoint-0-committed-event-count'),
        ),
        200,
        scrollable: find.byType(Scrollable).first,
      );
      await tester.pumpAndSettle();
      expect(
        tester
            .widget<Text>(
              find.byKey(
                const Key(
                  'debug-demo-parsed-checkpoint-0-committed-event-count',
                ),
              ),
            )
            .data,
        '  committed event count: 1',
      );
      await tester.scrollUntilVisible(
        find.byKey(const Key('debug-demo-parsed-checkpoint-0-next-sequence')),
        200,
        scrollable: find.byType(Scrollable).first,
      );
      await tester.pumpAndSettle();
      expect(
        tester
            .widget<Text>(
              find.byKey(
                const Key('debug-demo-parsed-checkpoint-0-next-sequence'),
              ),
            )
            .data,
        '  next sequence: 2',
      );
    });

    testWidgets(
        'runs demo with file-backed SyncArtifactRepository and proves persistence across repo instances',
        (tester) async {
      final tempDir =
          Directory.systemTemp.createTempSync('debug_ble_sync_demo_test_');
      addTearDown(() {
        if (tempDir.existsSync()) {
          tempDir.deleteSync(recursive: true);
        }
      });

      await tester.pumpWidget(
        MaterialApp(
          home: DebugBleSyncDemoScreen(
            useFileBackedArtifactRepo: true,
            fileBackedArtifactRepoDir: tempDir,
          ),
        ),
      );

      // Toggle should reflect constructor param.
      final switchFinder =
          find.byKey(const Key('debug-demo-use-file-backed-repo'));
      expect(switchFinder, findsOneWidget);
      expect(tester.widget<SwitchListTile>(switchFinder).value, isTrue);

      await tester.scrollUntilVisible(
        find.byKey(const Key('run-debug-ble-sync-demo')),
        200,
        scrollable: find.byType(Scrollable).first,
      );
      await tester.pumpAndSettle();
      await tester.tap(find.byKey(const Key('run-debug-ble-sync-demo')));
      await tester.pump();
      await tester.pumpAndSettle();

      expect(find.byKey(const Key('debug-demo-error')), findsNothing);
      expect(find.text('Final state: synced'), findsOneWidget);
      expect(
        tester
            .widget<Text>(find.byKey(const Key('debug-demo-file-backed-repo-used')))
            .data,
        'File-backed repo used: yes',
      );
      await tester.scrollUntilVisible(
        find.byKey(const Key('debug-demo-persistence-verified')),
        200,
        scrollable: find.byType(Scrollable).first,
      );
      await tester.pumpAndSettle();
      expect(
        tester
            .widget<Text>(find.byKey(const Key('debug-demo-persistence-verified')))
            .data,
        'Persistence verified (2nd repo instance): yes',
      );
      expect(
        tester
            .widget<Text>(
              find.byKey(const Key('debug-demo-reloaded-artifact-bytes')),
            )
            .data,
        'Reloaded artifact bytes (2nd instance): 322',
      );
      expect(
        tester
            .widget<Text>(
              find.byKey(const Key('debug-demo-file-backed-repo-dir')),
            )
            .data,
        'File-backed repo dir: ${tempDir.path}',
      );

      // Sanity: the file-backed repo actually wrote files in temp dir.
      final files = tempDir.listSync().whereType<File>().toList();
      expect(
        files.any((f) => f.path.endsWith('.json')),
        isTrue,
        reason: 'Expected artifact metadata json in temp dir',
      );
      expect(
        files.any((f) => f.path.endsWith('.bin')),
        isTrue,
        reason: 'Expected artifact bytes bin in temp dir',
      );
    });

    testWidgets(
        'runs demo with file-backed SessionRepository (DRAFT/TBD, temp dir) and proves persistence across repo instances and runs',
        (tester) async {
      final tempDir =
          Directory.systemTemp.createTempSync('debug_ble_sync_demo_sessions_test_');
      addTearDown(() {
        if (tempDir.existsSync()) {
          tempDir.deleteSync(recursive: true);
        }
      });

      await tester.pumpWidget(
        MaterialApp(
          home: DebugBleSyncDemoScreen(
            useFileBackedSessionRepo: true,
            fileBackedSessionRepoDir: tempDir,
          ),
        ),
      );

      // Toggle should reflect constructor param.
      final switchFinder =
          find.byKey(const Key('debug-demo-use-file-backed-session-repo'));
      expect(switchFinder, findsOneWidget);
      expect(tester.widget<SwitchListTile>(switchFinder).value, isTrue);
      expect(
        find.text('Use file-backed SessionRepository (temp dir, DRAFT/TBD)'),
        findsOneWidget,
      );
      expect(
        find.textContaining('DRAFT/TBD: LocalSessionRepository JSON stub (no Drift/SQLite)'),
        findsOneWidget,
      );

      await tester.scrollUntilVisible(
        find.byKey(const Key('run-debug-ble-sync-demo')),
        200,
        scrollable: find.byType(Scrollable).first,
      );
      await tester.pumpAndSettle();
      await tester.tap(find.byKey(const Key('run-debug-ble-sync-demo')));
      await tester.pump();
      await tester.pumpAndSettle();

      expect(find.byKey(const Key('debug-demo-error')), findsNothing);
      expect(find.text('Final state: synced'), findsOneWidget);
      expect(
        tester
            .widget<Text>(
              find.byKey(const Key('debug-demo-file-backed-session-repo-used')),
            )
            .data,
        'File-backed session repo used (DRAFT/TBD): yes',
      );
      await tester.scrollUntilVisible(
        find.byKey(const Key('debug-demo-session-persistence-verified')),
        200,
        scrollable: find.byType(Scrollable).first,
      );
      await tester.pumpAndSettle();
      expect(
        tester
            .widget<Text>(
              find.byKey(const Key('debug-demo-session-persistence-verified')),
            )
            .data,
        'Session persistence verified (2nd repo instance): yes',
      );
      expect(
        tester
            .widget<Text>(
              find.byKey(const Key('debug-demo-reloaded-session-uuid')),
            )
            .data,
        'Reloaded session UUID (2nd instance): $kSessionFileV0ExampleSessionUuid',
      );
      expect(
        tester
            .widget<Text>(
              find.byKey(const Key('debug-demo-reloaded-session-event-count')),
            )
            .data,
        'Reloaded committed events (2nd instance): 1',
      );
      expect(
        tester
            .widget<Text>(
              find.byKey(const Key('debug-demo-file-backed-session-repo-dir')),
            )
            .data,
        'File-backed session repo dir (DRAFT/TBD): ${tempDir.path}',
      );

      // Sanity: the file-backed session repo actually wrote JSON files in temp dir.
      final files = tempDir.listSync(recursive: true).whereType<File>().toList();
      expect(
        files.any((f) => f.path.endsWith('.json') && f.path.contains('sessions')),
        isTrue,
        reason: 'Expected session JSON in temp dir',
      );
      expect(
        files.any((f) =>
            f.path.endsWith('.events.json') && f.path.contains('candidate_events')),
        isTrue,
        reason: 'Expected candidate events JSON in temp dir',
      );

      // Pump a NEW screen instance with the SAME temp dir (simulates rebuild/new
      // route instance) to prove persistence across widget rebuilds / new repo
      // instances in the same temp dir.
      await tester.pumpWidget(
        MaterialApp(
          home: DebugBleSyncDemoScreen(
            useFileBackedSessionRepo: true,
            fileBackedSessionRepoDir: tempDir,
          ),
        ),
      );
      await tester.pumpAndSettle();

      // Scroll back toward top, then down to the run button (list is lazy).
      await tester.drag(find.byType(Scrollable).first, const Offset(0, 1000));
      await tester.pumpAndSettle();
      await tester.scrollUntilVisible(
        find.byKey(const Key('run-debug-ble-sync-demo')),
        200,
        scrollable: find.byType(Scrollable).first,
      );
      await tester.pumpAndSettle();
      await tester.tap(find.byKey(const Key('run-debug-ble-sync-demo')));
      await tester.pump();
      await tester.pumpAndSettle();

      expect(find.byKey(const Key('debug-demo-error')), findsNothing);
      await tester.scrollUntilVisible(
        find.byKey(const Key('debug-demo-session-persistence-verified')),
        200,
        scrollable: find.byType(Scrollable).first,
      );
      await tester.pumpAndSettle();
      expect(
        tester
            .widget<Text>(
              find.byKey(const Key('debug-demo-session-persistence-verified')),
            )
            .data,
        'Session persistence verified (2nd repo instance): yes',
      );
      expect(
        tester
            .widget<Text>(
              find.byKey(const Key('debug-demo-reloaded-session-uuid')),
            )
            .data,
        'Reloaded session UUID (2nd instance): $kSessionFileV0ExampleSessionUuid',
      );
      expect(
        tester
            .widget<Text>(
              find.byKey(const Key('debug-demo-file-backed-session-repo-dir')),
            )
            .data,
        'File-backed session repo dir (DRAFT/TBD): ${tempDir.path}',
      );
    });

    test('sessionFileV0ExampleBytes decodes draft golden artifact', () {
      final bytes = sessionFileV0ExampleBytes();
      expect(bytes.length, 322);
      // Session file magic "PDSH" at payload start inside first frame.
      expect(bytes[8], 0x50); // 'P'
      expect(bytes[9], 0x44); // 'D'
      expect(bytes[10], 0x53); // 'S'
      expect(bytes[11], 0x48); // 'H'
    });

    test(
        'parseDebugBleSyncSessionSummary extracts draft header/trailer/checkpoint summary',
        () {
      final summary = parseDebugBleSyncSessionSummary(sessionFileV0ExampleBytes());

      expect(summary.parseError, isNull);
      expect(summary.sessionUuid, kSessionFileV0ExampleSessionUuid);
      expect(summary.parsedEventCount, 1);
      expect(summary.headerEventCount, 1);
      expect(summary.trailerFinalEventCount, 1);
      expect(summary.headerSessionStatus, 1);
      expect(summary.trailerSessionStatus, 1);
      expect(summary.headerCrcPlaceholderValid, isTrue);
      expect(summary.trailerCrcPlaceholderValid, isTrue);
      expect(summary.framePayloadCrcPlaceholderValidFlags, [true, true, true, true]);
      expect(summary.allFramePayloadCrcPlaceholderValid, isTrue);
      expect(summary.checkpointCount, 1);
      expect(summary.checkpoints, hasLength(1));

      final cp = summary.checkpoints.single;
      expect(cp.seqOrId, 1);
      expect(cp.checkpointVersion, 0);
      expect(cp.flags, 0);
      expect(cp.committedEventCount, 1);
      expect(cp.nextSequence, 2);
      expect(cp.committedWritePos, 246);
      expect(cp.sessionDigestPartial, 0);
    });
  });
}
