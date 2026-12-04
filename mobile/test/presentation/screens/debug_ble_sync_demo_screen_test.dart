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
