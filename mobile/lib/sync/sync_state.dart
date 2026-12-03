/// BLE sync state machine states, grounded in docs/paddle.md §6 and
/// docs/plans/flutter-mvp-plan.md §5.
///
/// This is a domain-level state model; UI observes it, transport drives it.
/// TODO(M2): persist per device/session transfer state for resumable sync.
enum SyncState {
  disconnected,
  connecting,
  discovering,
  negotiating,
  indexing,
  ready,
  transferring,
  verifyingChunk,
  verifyingSession,
  committingLocal,
  awaitingDeviceAck,
  synced,
  deletingDeviceCopy,
  deleted,
  pausedRecoverable,
  failedTerminal,
}

/// Immutable record of a sync state transition.
class SyncStateTransition {
  const SyncStateTransition({
    required this.from,
    required this.to,
    required this.reason,
    required this.at,
  });

  final SyncState from;
  final SyncState to;
  final String reason;
  final DateTime at;
}

/// Thrown when a sync state transition is not allowed by the plan.
class InvalidSyncStateTransition implements Exception {
  const InvalidSyncStateTransition({
    required this.from,
    required this.to,
    required this.reason,
  });

  final SyncState from;
  final SyncState to;
  final String reason;

  @override
  String toString() =>
      'InvalidSyncStateTransition($from -> $to): $reason';
}

/// Explicit sync state machine with guards matching the plan.
///
/// Guards/behaviors encoded:
/// - idempotent resume path: pausedRecoverable -> connecting
/// - no delete before verified+committed+ACK: deletingDeviceCopy only from
///   synced/ready states that represent explicit user action on committed data
/// - transient failures can pause recoverably from active transfer states
/// - unrecoverable failures move to failedTerminal
/// - failedTerminal/pausedRecoverable require explicit recovery
///
/// TODO(M2): persist transitions, attach per-session/device transfer cursors,
/// add bounded retry/backoff policy, and dedupe by (device_id, session_id, event_sequence).
class SyncSessionStateMachine {
  SyncSessionStateMachine({SyncState initialState = SyncState.disconnected})
      : _state = initialState;

  static const Set<SyncState> _activeTransferStates = <SyncState>{
    SyncState.connecting,
    SyncState.discovering,
    SyncState.negotiating,
    SyncState.indexing,
    SyncState.ready,
    SyncState.transferring,
    SyncState.verifyingChunk,
    SyncState.verifyingSession,
    SyncState.committingLocal,
    SyncState.awaitingDeviceAck,
    SyncState.deletingDeviceCopy,
  };

  /// Allowed transitions per docs/plans/flutter-mvp-plan.md §5.
  static const Map<SyncState, Set<SyncState>> _allowedTransitions =
      <SyncState, Set<SyncState>>{
    SyncState.disconnected: <SyncState>{SyncState.connecting},
    SyncState.connecting: <SyncState>{
      SyncState.discovering,
      SyncState.pausedRecoverable,
      SyncState.failedTerminal,
      SyncState.disconnected,
    },
    SyncState.discovering: <SyncState>{
      SyncState.negotiating,
      SyncState.pausedRecoverable,
      SyncState.failedTerminal,
      SyncState.disconnected,
    },
    SyncState.negotiating: <SyncState>{
      SyncState.indexing,
      SyncState.pausedRecoverable,
      SyncState.failedTerminal,
      SyncState.disconnected,
    },
    SyncState.indexing: <SyncState>{
      SyncState.ready,
      SyncState.pausedRecoverable,
      SyncState.failedTerminal,
      SyncState.disconnected,
    },
    SyncState.ready: <SyncState>{
      SyncState.transferring,
      SyncState.pausedRecoverable,
      SyncState.failedTerminal,
      SyncState.disconnected,
    },
    SyncState.transferring: <SyncState>{
      SyncState.verifyingChunk,
      SyncState.pausedRecoverable,
      SyncState.failedTerminal,
      SyncState.disconnected,
    },
    SyncState.verifyingChunk: <SyncState>{
      SyncState.transferring,
      SyncState.verifyingSession,
      SyncState.pausedRecoverable,
      SyncState.failedTerminal,
      SyncState.disconnected,
    },
    SyncState.verifyingSession: <SyncState>{
      SyncState.committingLocal,
      SyncState.pausedRecoverable,
      SyncState.failedTerminal,
      SyncState.disconnected,
    },
    SyncState.committingLocal: <SyncState>{
      SyncState.awaitingDeviceAck,
      SyncState.failedTerminal,
      SyncState.disconnected,
    },
    SyncState.awaitingDeviceAck: <SyncState>{
      SyncState.synced,
      SyncState.pausedRecoverable,
      SyncState.failedTerminal,
      SyncState.disconnected,
    },
    SyncState.synced: <SyncState>{
      SyncState.deletingDeviceCopy,
      SyncState.ready,
      SyncState.disconnected,
    },
    SyncState.deletingDeviceCopy: <SyncState>{
      SyncState.deleted,
      SyncState.synced,
      SyncState.failedTerminal,
      SyncState.disconnected,
    },
    SyncState.deleted: <SyncState>{
      SyncState.ready,
      SyncState.disconnected,
    },
    SyncState.pausedRecoverable: <SyncState>{
      SyncState.connecting,
      SyncState.failedTerminal,
      SyncState.disconnected,
    },
    SyncState.failedTerminal: <SyncState>{
      SyncState.ready,
      SyncState.disconnected,
    },
  };

  SyncState _state;
  final List<SyncStateTransition> _history = <SyncStateTransition>[];

  SyncState get state => _state;
  List<SyncStateTransition> get history => List<SyncStateTransition>.unmodifiable(_history);

  /// Whether [next] is allowed from the current state.
  bool canTransitionTo(SyncState next) {
    if (next == _state) return false;
    final allowed = _allowedTransitions[_state];
    return allowed != null && allowed.contains(next);
  }

  /// Whether the current state is an active transfer/connection state where a
  /// transient interruption may be recoverable.
  bool get isActive => _activeTransferStates.contains(_state);

  /// Transitions to [next] when allowed by the plan.
  ///
  /// Throws [InvalidSyncStateTransition] when the transition is disallowed.
  /// Records an immutable transition with [reason] and timestamp.
  SyncStateTransition transitionTo(
    SyncState next, {
    String reason = 'unspecified',
    DateTime? at,
  }) {
    if (!canTransitionTo(next)) {
      throw InvalidSyncStateTransition(
        from: _state,
        to: next,
        reason: 'Transition not allowed by sync plan: $_state -> $next',
      );
    }
    final transition = SyncStateTransition(
      from: _state,
      to: next,
      reason: reason,
      at: at ?? DateTime.now(),
    );
    _state = next;
    _history.add(transition);
    return transition;
  }
}
