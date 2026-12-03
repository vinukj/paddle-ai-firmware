import 'package:flutter_test/flutter_test.dart';

import 'package:paddle_mobile/app.dart';

void main() {
  testWidgets('Scaffold home renders', (WidgetTester tester) async {
    await tester.pumpWidget(const PaddleApp());

    expect(find.text('Paddle MVP Scaffold'), findsOneWidget);
    expect(find.text('Scaffold status'), findsOneWidget);
    expect(find.text('Next milestones'), findsOneWidget);
  });
}
