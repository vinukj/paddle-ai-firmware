import 'package:flutter/material.dart';

import 'presentation/screens/scaffold_home_screen.dart';

/// Root app widget.
///
/// TODO(M1+): wire dependency injection, repositories, sync state machine,
/// and navigation once package selections are validated.
class PaddleApp extends StatelessWidget {
  const PaddleApp({super.key});

  @override
  Widget build(BuildContext context) {
    return MaterialApp(
      title: 'Paddle',
      theme: ThemeData(
        colorScheme: ColorScheme.fromSeed(seedColor: Colors.teal),
        useMaterial3: true,
      ),
      home: const ScaffoldHomeScreen(),
    );
  }
}
