import 'package:flutter/material.dart';

import 'presentation/screens/live_ble_screen.dart';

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
      home: const LiveBleScreen(),
    );
  }
}
