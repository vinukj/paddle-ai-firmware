import 'package:flutter/material.dart';

import 'presentation/screens/home_shell.dart';
import 'presentation/theme/apex_theme.dart';

class PaddleApp extends StatelessWidget {
  const PaddleApp({super.key});

  @override
  Widget build(BuildContext context) {
    return MaterialApp(
      title: 'Paddle',
      debugShowCheckedModeBanner: false,
      theme: ApexTheme.dark(),
      home: const HomeShell(),
    );
  }
}
