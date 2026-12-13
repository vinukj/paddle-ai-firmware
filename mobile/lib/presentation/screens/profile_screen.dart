import 'dart:convert';
import 'dart:io';

import 'package:flutter/material.dart';

import '../../domain/entities/session.dart';
import '../../domain/repositories/session_repository.dart';
import '../../domain/repositories/sync_artifact_repository.dart';
import '../theme/apex_theme.dart';
import 'debug_ble_sync_demo_screen.dart';
import 'dashboard_screen.dart';
import 'sync_center_screen.dart';

class ProfileScreen extends StatefulWidget {
  const ProfileScreen({
    super.key,
    required this.sessionRepository,
    required this.syncArtifactRepository,
  });

  final SessionRepository sessionRepository;
  final SyncArtifactRepository syncArtifactRepository;

  @override
  State<ProfileScreen> createState() => _ProfileScreenState();
}

class _ProfileData {
  _ProfileData({
    required this.playerName,
    required this.sport,
    required this.handedness,
    required this.level,
    required this.deviceLabel,
    required this.notes,
    required this.requireImuAndSound,
    required this.sessionDurationMinutes,
  });

  String playerName;
  String sport;
  String handedness;
  String level;
  String deviceLabel;
  String notes;
  bool requireImuAndSound;
  int sessionDurationMinutes;

  Map<String, Object?> toJson() => {
        'playerName': playerName,
        'sport': sport,
        'handedness': handedness,
        'level': level,
        'deviceLabel': deviceLabel,
        'notes': notes,
        'requireImuAndSound': requireImuAndSound,
        'sessionDurationMinutes': sessionDurationMinutes,
      };

  static _ProfileData fromJson(Map<String, Object?> json) {
    String s(String key, String fallback) {
      final v = json[key];
      return v is String && v.trim().isNotEmpty ? v : fallback;
    }
    bool b(String key, bool fallback) {
      final v = json[key];
      return v is bool ? v : fallback;
    }
    int i(String key, int fallback) {
      final v = json[key];
      return v is int ? v : (v is num ? v.toInt() : fallback);
    }
    return _ProfileData(
      playerName: s('playerName', 'Local Player'),
      sport: s('sport', 'Paddle'),
      handedness: s('handedness', 'Right'),
      level: s('level', 'Not set'),
      deviceLabel: s('deviceLabel', 'PaddleLive'),
      notes: s('notes', ''),
      requireImuAndSound: b('requireImuAndSound', PaddleSessionSettings.requireImuAndSound),
      sessionDurationMinutes: i('sessionDurationMinutes', PaddleSessionSettings.sessionDurationMinutes),
    );
  }

  static _ProfileData defaults() => _ProfileData(
        playerName: 'Local Player',
        sport: 'Paddle',
        handedness: 'Right',
        level: 'Not set',
        deviceLabel: 'PaddleLive',
        notes: '',
        requireImuAndSound: PaddleSessionSettings.requireImuAndSound,
        sessionDurationMinutes: PaddleSessionSettings.sessionDurationMinutes,
      );
}

class _ProfileScreenState extends State<ProfileScreen> {
  late Future<_ProfileData> _profileFuture;
  late Future<List<Session>> _sessionsFuture;
  bool _saving = false;

  File get _file => File('${Directory.systemTemp.path}/paddle_mobile_local_store/profile.json');

  @override
  void initState() {
    super.initState();
    _profileFuture = _loadProfile();
    _sessionsFuture = widget.sessionRepository.listSessions();
  }

  Future<_ProfileData> _loadProfile() async {
    try {
      if (await _file.exists()) {
        final raw = await _file.readAsString();
        final decoded = jsonDecode(raw);
        if (decoded is Map<String, dynamic>) {
          final p = _ProfileData.fromJson(decoded.cast<String, Object?>());
          PaddleSessionSettings.requireImuAndSound = p.requireImuAndSound;
          PaddleSessionSettings.sessionDurationMinutes = p.sessionDurationMinutes;
          return p;
        }
      }
    } catch (_) {}
    final d = _ProfileData.defaults();
    PaddleSessionSettings.requireImuAndSound = d.requireImuAndSound;
    PaddleSessionSettings.sessionDurationMinutes = d.sessionDurationMinutes;
    return d;
  }

  Future<void> _saveProfile(_ProfileData data) async {
    setState(() => _saving = true);
    try {
      await _file.parent.create(recursive: true);
      await _file.writeAsString(const JsonEncoder.withIndent('  ').convert(data.toJson()));
      if (!mounted) return;
      setState(() {
        _profileFuture = Future.value(data);
      });
      ScaffoldMessenger.of(context).showSnackBar(const SnackBar(content: Text('Profile saved locally.')));
    } finally {
      if (mounted) setState(() => _saving = false);
    }
  }

  Future<void> _refresh() async {
    setState(() {
      _profileFuture = _loadProfile();
      _sessionsFuture = widget.sessionRepository.listSessions();
    });
    await Future.wait([_profileFuture, _sessionsFuture]);
  }

  @override
  Widget build(BuildContext context) {
    return Scaffold(
      appBar: AppBar(
        title: const Text('Profile'),
        actions: [
          IconButton(onPressed: _refresh, icon: const Icon(Icons.refresh), tooltip: 'Refresh'),
        ],
      ),
      body: FutureBuilder<_ProfileData>(
        future: _profileFuture,
        builder: (context, snapshot) {
          if (snapshot.connectionState != ConnectionState.done) {
            return const Center(child: CircularProgressIndicator());
          }
          final profile = snapshot.data ?? _ProfileData.defaults();
          return _body(context, profile);
        },
      ),
    );
  }

  final _nameCtrl = TextEditingController();
  final _sportCtrl = TextEditingController();
  final _handedCtrl = TextEditingController();
  final _levelCtrl = TextEditingController();
  final _notesCtrl = TextEditingController();
  bool _loadedProfile = false;
  String _deviceLabel = 'PaddleLive';

  @override
  void dispose() {
    _nameCtrl.dispose();
    _sportCtrl.dispose();
    _handedCtrl.dispose();
    _levelCtrl.dispose();
    _notesCtrl.dispose();
    super.dispose();
  }

  void _applyProfile(_ProfileData profile) {
    if (_loadedProfile) return;
    _nameCtrl.text = profile.playerName;
    _sportCtrl.text = profile.sport;
    _handedCtrl.text = profile.handedness;
    _levelCtrl.text = profile.level;
    _notesCtrl.text = profile.notes;
    _deviceLabel = profile.deviceLabel;
    PaddleSessionSettings.requireImuAndSound = profile.requireImuAndSound;
    PaddleSessionSettings.sessionDurationMinutes = profile.sessionDurationMinutes;
    _loadedProfile = true;
  }

  Widget _body(BuildContext context, _ProfileData profile) {
    _applyProfile(profile);
    return ListView(
      padding: const EdgeInsets.all(16),
      children: [
        const ApexSectionLabel('Player profile'),
        const SizedBox(height: 8),
        _profileCard(context),
        const SizedBox(height: 16),
        const ApexSectionLabel('Session settings'),
        const SizedBox(height: 8),
        _sessionSettingsCard(context),
        const SizedBox(height: 16),
        const ApexSectionLabel('Device & calibration (current capture settings)'),
        const SizedBox(height: 8),
        _deviceCard(context),
        const SizedBox(height: 16),
        const ApexSectionLabel('Sync status'),
        const SizedBox(height: 8),
        _syncStatusCard(context),
        const SizedBox(height: 16),
        const ApexSectionLabel('Developer tools'),
        const SizedBox(height: 8),
        _devToolsCard(context),
      ],
    );
  }

  Widget _profileCard(BuildContext context) {
    return ApexCard(
      child: Column(
        crossAxisAlignment: CrossAxisAlignment.start,
        children: [
          _field('Player name', _nameCtrl),
          const SizedBox(height: 10),
          _field('Sport', _sportCtrl),
          const SizedBox(height: 10),
          _field('Handedness', _handedCtrl),
          const SizedBox(height: 10),
          _field('Level', _levelCtrl),
          const SizedBox(height: 10),
          _field('Notes', _notesCtrl, maxLines: 2),
          const SizedBox(height: 12),
          Align(
            alignment: Alignment.centerLeft,
            child: FilledButton.icon(
              onPressed: _saving
                  ? null
                  : () {
                      _saveProfile(_ProfileData(
                        playerName: _nameCtrl.text.trim().isEmpty ? 'Local Player' : _nameCtrl.text.trim(),
                        sport: _sportCtrl.text.trim().isEmpty ? 'Paddle' : _sportCtrl.text.trim(),
                        handedness: _handedCtrl.text.trim().isEmpty ? 'Right' : _handedCtrl.text.trim(),
                        level: _levelCtrl.text.trim().isEmpty ? 'Not set' : _levelCtrl.text.trim(),
                        deviceLabel: _deviceLabel,
                        notes: _notesCtrl.text.trim(),
                        requireImuAndSound: PaddleSessionSettings.requireImuAndSound,
                        sessionDurationMinutes: PaddleSessionSettings.sessionDurationMinutes,
                      ));
                    },
              icon: _saving ? const SizedBox(width: 16, height: 16, child: CircularProgressIndicator(strokeWidth: 2)) : const Icon(Icons.save),
              label: const Text('Save profile'),
            ),
          ),
          const SizedBox(height: 6),
          Text('Stored locally on this device (no cloud sync).', style: Theme.of(context).textTheme.bodySmall),
        ],
      ),
    );
  }

  Widget _sessionSettingsCard(BuildContext context) {
    return ApexCard(
      child: Column(
        crossAxisAlignment: CrossAxisAlignment.start,
        children: [
          SwitchListTile.adaptive(
            contentPadding: EdgeInsets.zero,
            tileColor: Colors.transparent,
            activeColor: ApexTheme.accentSecondary,
            title: const Text('IMU + Sound required'),
            subtitle: const Text('Count a hit only when IMU impact and mic sound both trigger (recommended).'),
            value: PaddleSessionSettings.requireImuAndSound,
            onChanged: (v) {
              setState(() => PaddleSessionSettings.requireImuAndSound = v);
              _saveProfile(_ProfileData(
                playerName: _nameCtrl.text.trim().isEmpty ? 'Local Player' : _nameCtrl.text.trim(),
                sport: _sportCtrl.text.trim().isEmpty ? 'Paddle' : _sportCtrl.text.trim(),
                handedness: _handedCtrl.text.trim().isEmpty ? 'Right' : _handedCtrl.text.trim(),
                level: _levelCtrl.text.trim().isEmpty ? 'Not set' : _levelCtrl.text.trim(),
                deviceLabel: _deviceLabel,
                notes: _notesCtrl.text.trim(),
                requireImuAndSound: v,
                sessionDurationMinutes: PaddleSessionSettings.sessionDurationMinutes,
              ));
            },
          ),
          const SizedBox(height: 8),
          Row(
            children: [
              const Expanded(child: Text('Session duration (auto-stop)')),
              DropdownButton<int>(
                value: PaddleSessionSettings.sessionDurationMinutes,
                items: const [30, 60, 90, 120, 150, 180]
                    .map((m) => DropdownMenuItem<int>(value: m, child: Text('$m min')))
                    .toList(),
                onChanged: (v) {
                  if (v == null) return;
                  setState(() => PaddleSessionSettings.sessionDurationMinutes = v);
                  _saveProfile(_ProfileData(
                    playerName: _nameCtrl.text.trim().isEmpty ? 'Local Player' : _nameCtrl.text.trim(),
                    sport: _sportCtrl.text.trim().isEmpty ? 'Paddle' : _sportCtrl.text.trim(),
                    handedness: _handedCtrl.text.trim().isEmpty ? 'Right' : _handedCtrl.text.trim(),
                    level: _levelCtrl.text.trim().isEmpty ? 'Not set' : _levelCtrl.text.trim(),
                    deviceLabel: _deviceLabel,
                    notes: _notesCtrl.text.trim(),
                    requireImuAndSound: PaddleSessionSettings.requireImuAndSound,
                    sessionDurationMinutes: v,
                  ));
                },
              ),
            ],
          ),
          Text(
            'Default is 120 min. Session records offline on device; connect & sync when back.',
            style: Theme.of(context).textTheme.bodySmall,
          ),
        ],
      ),
    );
  }

  Widget _deviceCard(BuildContext context) {
    return ApexCard(
      child: Column(
        crossAxisAlignment: CrossAxisAlignment.start,
        children: [
          _kv('Target device name', _deviceLabel),
          _kv('BLE service', '00000001-5044-4c45-8000-000000000000'),
          _kv('Data characteristic', '00000005-5044-4c45-8000-000000000000'),
          const Divider(height: 20),
          Text('Live detector calibration (DRAFT)', style: Theme.of(context).textTheme.titleSmall),
          const SizedBox(height: 6),
          _kv('Accel threshold', '2500 mg'),
          _kv('Gyro threshold', '250000 mdps'),
          _kv('Min samples above threshold', '2'),
          _kv('Cooldown', '25 samples (~0.5s @ 50Hz)'),
          _kv('Mic confirm threshold', 'RMS >= 25 (u8, DRAFT)'),
          const SizedBox(height: 8),
          Text(
            'These values reflect the current real detector logic used in live capture. They are DRAFT and not validated for production accuracy.',
            style: Theme.of(context).textTheme.bodySmall,
          ),
        ],
      ),
    );
  }

  Widget _syncStatusCard(BuildContext context) {
    return FutureBuilder<List<Session>>(
      future: _sessionsFuture,
      builder: (context, snapshot) {
        final sessions = snapshot.data ?? const <Session>[];
        final byState = <String, int>{};
        for (final s in sessions) {
          byState[s.syncState.name] = (byState[s.syncState.name] ?? 0) + 1;
        }
        return ApexCard(
          child: Column(
            crossAxisAlignment: CrossAxisAlignment.start,
            children: [
              if (snapshot.connectionState != ConnectionState.done)
                const Padding(
                  padding: EdgeInsets.all(8),
                  child: LinearProgressIndicator(),
                )
              else if (sessions.isEmpty)
                Text('No local sessions yet. Sync status will appear after captures.', style: Theme.of(context).textTheme.bodySmall)
              else ...[
                Text('Local sessions: ${sessions.length}', style: Theme.of(context).textTheme.titleSmall),
                const SizedBox(height: 8),
                Wrap(
                  spacing: 8,
                  runSpacing: 8,
                  children: byState.entries.map((e) => _pill('${e.key}: ${e.value}')).toList(),
                ),
              ],
              const SizedBox(height: 12),
              OutlinedButton.icon(
                onPressed: () {
                  Navigator.of(context).push(MaterialPageRoute<void>(
                    builder: (_) => SyncCenterScreen(
                      sessionRepository: widget.sessionRepository,
                      syncArtifactRepository: widget.syncArtifactRepository,
                    ),
                  ));
                },
                icon: const Icon(Icons.sync),
                label: const Text('Open Sync Center'),
              ),
            ],
          ),
        );
      },
    );
  }

  Widget _devToolsCard(BuildContext context) {
    return ApexCard(
      child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
        Text('Debug tools are for development and may use test flows.', style: Theme.of(context).textTheme.bodySmall),
        const SizedBox(height: 10),
        OutlinedButton.icon(
          onPressed: () {
            Navigator.of(context).push(MaterialPageRoute<void>(
              builder: (_) => const DebugBleSyncDemoScreen(),
            ));
          },
          icon: const Icon(Icons.bug_report_outlined),
          label: const Text('Open debug sync screen'),
        ),
      ]),
    );
  }

  Widget _field(String label, TextEditingController controller, {int maxLines = 1}) {
    return TextField(
      controller: controller,
      maxLines: maxLines,
      decoration: InputDecoration(
        labelText: label,
        border: const OutlineInputBorder(),
        isDense: true,
      ),
    );
  }

  Widget _kv(String k, String v) {
    return Padding(
      padding: const EdgeInsets.symmetric(vertical: 3),
      child: Row(
        crossAxisAlignment: CrossAxisAlignment.start,
        children: [
          SizedBox(width: 160, child: Text(k, style: Theme.of(context).textTheme.bodySmall)),
          Expanded(child: Text(v, style: Theme.of(context).textTheme.bodyMedium?.copyWith(color: ApexTheme.textHeader))),
        ],
      ),
    );
  }

  Widget _pill(String text) {
    return Container(
      padding: const EdgeInsets.symmetric(horizontal: 8, vertical: 5),
      decoration: BoxDecoration(
        color: ApexTheme.surfaceElevated,
        borderRadius: BorderRadius.circular(999),
        border: Border.all(color: ApexTheme.border),
      ),
      child: Text(text, style: Theme.of(context).textTheme.bodySmall),
    );
  }
}
