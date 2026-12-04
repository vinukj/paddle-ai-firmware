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
  });
}
