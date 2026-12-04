import 'package:flutter_test/flutter_test.dart';

import 'package:paddle_mobile/app.dart';

void main() {
  testWidgets('App renders live BLE screen', (WidgetTester tester) async {
    await tester.pumpWidget(const PaddleApp());

    expect(find.text('Paddle Live (BLE)'), findsOneWidget);
    expect(find.text('Scan & Connect'), findsOneWidget);
  });
}
