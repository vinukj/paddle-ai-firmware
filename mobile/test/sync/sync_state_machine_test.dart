import 'package:flutter_test/flutter_test.dart';
import 'package:paddle_mobile/sync/sync_state.dart';

void main() {
  group('SyncSessionStateMachine', () {
    test('starts disconnected by default', () {
      final machine = SyncSessionStateMachine();
      expect(machine.state, SyncState.disconnected);
      expect(machine.history, isEmpty);
    });

    test('allows happy-path sync transitions from plan', () {
      final machine = SyncSessionStateMachine();
      final at = DateTime.utc(2026, 1, 1);

      machine.transitionTo(SyncState.connecting, reason: 'connect', at: at);
      machine.transitionTo(SyncState.discovering, reason: 'discover', at: at);
      machine.transitionTo(SyncState.negotiating, reason: 'negotiate', at: at);
      machine.transitionTo(SyncState.indexing, reason: 'index', at: at);
      machine.transitionTo(SyncState.ready, reason: 'ready', at: at);
      machine.transitionTo(SyncState.transferring, reason: 'transfer', at: at);
      machine.transitionTo(
        SyncState.verifyingChunk,
        reason: 'chunk verified',
        at: at,
      );
      machine.transitionTo(
        SyncState.verifyingSession,
        reason: 'session verified',
        at: at,
      );
      machine.transitionTo(
        SyncState.committingLocal,
        reason: 'commit local',
        at: at,
      );
      machine.transitionTo(
        SyncState.awaitingDeviceAck,
        reason: 'await ack',
        at: at,
      );
      machine.transitionTo(SyncState.synced, reason: 'acked', at: at);
      machine.transitionTo(
        SyncState.deletingDeviceCopy,
        reason: 'user delete',
        at: at,
      );
      machine.transitionTo(SyncState.deleted, reason: 'deleted', at: at);

      expect(machine.state, SyncState.deleted);
      expect(machine.history, hasLength(13));
      expect(machine.history.first.from, SyncState.disconnected);
      expect(machine.history.first.to, SyncState.connecting);
      expect(machine.history.first.reason, 'connect');
      expect(machine.history.last.to, SyncState.deleted);
    });

    test('records transition metadata', () {
      final machine = SyncSessionStateMachine();
      final at = DateTime.utc(2026, 5, 1, 12);

      final transition = machine.transitionTo(
        SyncState.connecting,
        reason: 'user initiated',
        at: at,
      );

      expect(transition.from, SyncState.disconnected);
      expect(transition.to, SyncState.connecting);
      expect(transition.reason, 'user initiated');
      expect(transition.at, at);
      expect(machine.history.single, same(transition));
    });

    test('rejects invalid transitions', () {
      final machine = SyncSessionStateMachine();

      expect(machine.canTransitionTo(SyncState.transferring), isFalse);
      expect(
        () => machine.transitionTo(SyncState.transferring, reason: 'bad'),
        throwsA(isA<InvalidSyncStateTransition>()),
      );
      expect(machine.state, SyncState.disconnected);
      expect(machine.history, isEmpty);
    });

    test('supports recoverable pause and resume path', () {
      final machine = SyncSessionStateMachine();
      machine.transitionTo(SyncState.connecting);
      machine.transitionTo(SyncState.discovering);
      machine.transitionTo(SyncState.negotiating);
      machine.transitionTo(SyncState.indexing);
      machine.transitionTo(SyncState.ready);
      machine.transitionTo(SyncState.transferring);
      machine.transitionTo(SyncState.pausedRecoverable, reason: 'disconnect');

      expect(machine.state, SyncState.pausedRecoverable);
      expect(machine.canTransitionTo(SyncState.connecting), isTrue);

      machine.transitionTo(SyncState.connecting, reason: 'resume');
      expect(machine.state, SyncState.connecting);
    });

    test('does not allow deleting device copy before synced', () {
      final machine = SyncSessionStateMachine();
      machine.transitionTo(SyncState.connecting);
      machine.transitionTo(SyncState.discovering);
      machine.transitionTo(SyncState.negotiating);
      machine.transitionTo(SyncState.indexing);
      machine.transitionTo(SyncState.ready);

      expect(machine.canTransitionTo(SyncState.deletingDeviceCopy), isFalse);
      expect(
        () => machine.transitionTo(SyncState.deletingDeviceCopy),
        throwsA(isA<InvalidSyncStateTransition>()),
      );
    });

    test('allows failed terminal recovery to ready', () {
      final machine = SyncSessionStateMachine();
      machine.transitionTo(SyncState.connecting);
      machine.transitionTo(SyncState.failedTerminal, reason: 'schema mismatch');

      expect(machine.canTransitionTo(SyncState.ready), isTrue);
      machine.transitionTo(SyncState.ready, reason: 'user cleaned up');
      expect(machine.state, SyncState.ready);
    });

    test('marks active transfer states correctly', () {
      final machine = SyncSessionStateMachine();
      expect(machine.isActive, isFalse);

      machine.transitionTo(SyncState.connecting);
      expect(machine.isActive, isTrue);

      machine.transitionTo(SyncState.disconnected);
      expect(machine.isActive, isFalse);
    });

    test('allows chunk verification loop back to transferring', () {
      final machine = SyncSessionStateMachine(initialState: SyncState.transferring);

      machine.transitionTo(SyncState.verifyingChunk);
      expect(machine.canTransitionTo(SyncState.transferring), isTrue);
      machine.transitionTo(SyncState.transferring, reason: 'next chunk');
      expect(machine.state, SyncState.transferring);
    });
  });
}
