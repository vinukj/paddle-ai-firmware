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

/// TODO(M2): implement explicit state machine with guards:
/// - idempotent resume from first missing chunk/record
/// - dedupe by (device_id, session_id, event_sequence)
/// - no delete before verified + durably committed + phone ACK
/// - bounded retries/backoff for transient failures
/// - distinct UI labels: transferred/verified/committed/deleted
class SyncSessionStateMachine {
  SyncSessionStateMachine({SyncState initialState = SyncState.disconnected})
      : _state = initialState;

  SyncState _state;
  SyncState get state => _state;

  // TODO(M2): add typed events/guards and persist transitions.
  void transitionTo(SyncState next, {String reason = 'TODO'}) {
    _state = next;
    // TODO(M2): emit/persist transition with reason/timestamp.
  }
}
