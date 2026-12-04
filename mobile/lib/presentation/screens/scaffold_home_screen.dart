import 'package:flutter/material.dart';

import 'debug_ble_sync_demo_screen.dart';
import 'sync_center_screen.dart';

/// Temporary scaffold home. Replace with onboarding/sync/report navigation.
///
/// Planned MVP screens (§7): Onboarding/Device Setup, Session Status,
/// Sync Center, Session Report, History/Trends, Correction Flow, Privacy/Data Controls.
class ScaffoldHomeScreen extends StatelessWidget {
  const ScaffoldHomeScreen({super.key});

  @override
  Widget build(BuildContext context) {
    return Scaffold(
      appBar: AppBar(title: const Text('Paddle MVP Scaffold')),
      body: ListView(
        padding: const EdgeInsets.all(16),
        children: [
          const _StatusCard(
            title: 'Scaffold status',
            body:
                'Initial Flutter architecture stubs are in place. BLE, DB, ML, '
                'charts, and state-management packages are intentionally not '
                'locked until physical-device spikes validate them.',
          ),
          const SizedBox(height: 12),
          Card(
            child: ListTile(
              leading: const Icon(Icons.sync),
              title: const Text('Sync Center'),
              subtitle: const Text(
                'View session sync states backed by local persistence boundary.',
              ),
              trailing: const Icon(Icons.chevron_right),
              onTap: () {
                Navigator.of(context).push(
                  MaterialPageRoute<void>(
                    builder: (_) => const SyncCenterScreen(),
                  ),
                );
              },
            ),
          ),
          const SizedBox(height: 12),
          Card(
            child: ListTile(
              leading: const Icon(Icons.bug_report),
              title: const Text('DEBUG / DEMO: BLE Sync'),
              subtitle: const Text(
                'Exercises FakeBleGattClient + BleGattTransportAdapter + '
                'SessionSyncOrchestrator against a draft golden artifact. '
                'Not for production.',
              ),
              trailing: const Icon(Icons.chevron_right),
              onTap: () {
                Navigator.of(context).push(
                  MaterialPageRoute<void>(
                    builder: (_) => const DebugBleSyncDemoScreen(),
                  ),
                );
              },
            ),
          ),
          const SizedBox(height: 12),
          const _StatusCard(
            title: 'Next milestones',
            body:
                'M0: mobile/BLE spike on physical Android+iOS. M1: protocol '
                'golden vectors + decoder + local DB. M2: resumable BLE sync. '
                'M3: deterministic session report. M4: classification pilot hook.',
          ),
          const SizedBox(height: 12),
          const _StatusCard(
            title: 'Guardrails',
            body:
                'No device delete before verified durable commit + ACK. No raw '
                'audio in normal mode. Metrics must show units, denominators, '
                'evidence class, and confidence/coverage. Unknown/low-confidence '
                'must remain visible.',
          ),
        ],
      ),
    );
  }
}

class _StatusCard extends StatelessWidget {
  const _StatusCard({required this.title, required this.body});

  final String title;
  final String body;

  @override
  Widget build(BuildContext context) {
    return Card(
      child: Padding(
        padding: const EdgeInsets.all(16),
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            Text(title, style: Theme.of(context).textTheme.titleMedium),
            const SizedBox(height: 8),
            Text(body),
          ],
        ),
      ),
    );
  }
}
