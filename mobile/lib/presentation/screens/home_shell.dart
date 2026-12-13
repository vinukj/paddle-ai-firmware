import 'dart:io';

import 'package:flutter/material.dart';

import '../../data/repositories/local_session_repository.dart';
import '../../data/repositories/local_sync_artifact_repository.dart';
import 'analytics_screen.dart';
import 'dashboard_screen.dart';
import 'history_screen.dart';
import 'profile_screen.dart';

class HomeShell extends StatefulWidget {
  const HomeShell({super.key});

  @override
  State<HomeShell> createState() => _HomeShellState();
}

class _HomeShellState extends State<HomeShell> {
  int _index = 0;
  late final LocalSessionRepository _sessionRepository;
  late final LocalSyncArtifactRepository _syncArtifactRepository;

  @override
  void initState() {
    super.initState();
    final base = Directory('${Directory.systemTemp.path}/paddle_mobile_local_store');
    _sessionRepository = LocalSessionRepository(
      baseDir: Directory('${base.path}/sessions'),
    );
    _syncArtifactRepository = LocalSyncArtifactRepository(
      baseDir: Directory('${base.path}/artifacts'),
    );
  }

  @override
  Widget build(BuildContext context) {
    final pages = <Widget>[
      DashboardScreen(
        sessionRepository: _sessionRepository,
        syncArtifactRepository: _syncArtifactRepository,
      ),
      AnalyticsScreen(sessionRepository: _sessionRepository),
      HistoryScreen(
        sessionRepository: _sessionRepository,
        syncArtifactRepository: _syncArtifactRepository,
      ),
      ProfileScreen(
        sessionRepository: _sessionRepository,
        syncArtifactRepository: _syncArtifactRepository,
      ),
    ];
    return Scaffold(
      body: IndexedStack(index: _index, children: pages),
      bottomNavigationBar: NavigationBar(
        selectedIndex: _index,
        onDestinationSelected: (i) => setState(() => _index = i),
        destinations: const [
          NavigationDestination(
            icon: Icon(Icons.sports_tennis_outlined),
            selectedIcon: Icon(Icons.sports_tennis),
            label: 'Session',
          ),
          NavigationDestination(
            icon: Icon(Icons.insights_outlined),
            selectedIcon: Icon(Icons.insights),
            label: 'Analytics',
          ),
          NavigationDestination(
            icon: Icon(Icons.history_outlined),
            selectedIcon: Icon(Icons.history),
            label: 'History',
          ),
          NavigationDestination(
            icon: Icon(Icons.person_outline),
            selectedIcon: Icon(Icons.person),
            label: 'Profile',
          ),
        ],
      ),
    );
  }
}
