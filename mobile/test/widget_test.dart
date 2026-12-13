import 'dart:io';

import 'package:flutter_test/flutter_test.dart';

import 'package:paddle_mobile/app.dart';

void main() {
  testWidgets('App renders live BLE home', (WidgetTester tester) async {
    // Keep default local store clean for deterministic test runs.
    final base = Directory('${Directory.systemTemp.path}/paddle_mobile_local_store');
    if (base.existsSync()) {
      base.deleteSync(recursive: true);
    }
    addTearDown(() {
      if (base.existsSync()) {
        base.deleteSync(recursive: true);
      }
    });

    await tester.pumpWidget(const PaddleApp());
    await tester.pump();
    await tester.pump(const Duration(milliseconds: 100));

    expect(find.text('Session'), findsWidgets);
    expect(find.text('Analytics'), findsWidgets);
    expect(find.text('History'), findsWidgets);
    expect(find.text('Profile'), findsWidgets);
  });
}
