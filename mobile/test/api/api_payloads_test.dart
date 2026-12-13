import 'dart:convert';
import 'dart:typed_data';

import 'package:flutter_test/flutter_test.dart';
import 'package:paddle_mobile/analysis/deterministic_metrics.dart';
import 'package:paddle_mobile/analysis/session_report.dart';
import 'package:paddle_mobile/api/api_payloads.dart';
import 'package:paddle_mobile/domain/entities/candidate_event.dart';
import 'package:paddle_mobile/domain/entities/raw_sync_artifact.dart';
import 'package:paddle_mobile/domain/entities/session.dart';
import 'package:paddle_mobile/domain/entities/session_metric.dart';
import 'package:paddle_mobile/domain/entities/user_feedback.dart';

Session _session() {
  return const Session(
    sessionUuid: 'sess-001',
    deviceId: 'dev-abc',
    playerId: 'player-1',
    setupId: 'setup-1',
    sport: 'padel',
    startMonoMs: 1000,
    endMonoMs: 2000,
    firmwareVersion: '0.1.0',
    protocolVersion: 'v0-draft',
    schemaVersion: 0,
    eventCount: 2,
    expectedBytes: 256,
    digest: 'sha256:deadbeef',
    integrityStatus: 'verified',
    syncState: SessionSyncState.committed,
    overflowIncompleteFlags: {'overflow'},
    sensorConfig: <String, Object?>{'imu_odr_hz': 1000},
    qualitySummary: <String, Object?>{'crc_ok': 2},
  );
}

CandidateEvent _event({
  required int seq,
  bool crcOk = true,
  int qualityFlags = 0,
}) {
  return CandidateEvent(
    deviceId: 'dev-abc',
    sessionUuid: 'sess-001',
    eventSeq: seq,
    startMs: seq * 100,
    durationMs: 50,
    schemaVersion: 0,
    qualityFlags: qualityFlags,
    crcOk: crcOk,
    rawBytes: Uint8List.fromList(<int>[0x01, 0x02, seq & 0xFF]),
    decodedFeatures: const <String, Object?>{
      'peak_accel_g': 3.5,
      'axis': 'x',
    },
  );
}

SessionReport _report() {
  final session = _session();
  return SessionReport(
    session: session,
    candidateEventCount: 2,
    crcOkCount: 2,
    crcFailedCount: 0,
    qualityFlaggedEventCount: 0,
    metrics: const <SessionMetric>[
      SessionMetric(
        sessionUuid: 'sess-001',
        metricName: 'Candidate events (ball-hit candidates)',
        value: 2,
        unit: 'count',
        evidenceClass: EvidenceClass.measured,
        formulaOrModelVersion: 'deterministic-metrics-v1',
        sampleCount: 2,
        denominator: 2,
        confidenceOrCoverage: 1.0,
      ),
    ],
    qualityCaveats: const <String>[],
    isPendingValidation: true,
    pendingValidationLabel: 'Pending validation',
    rawSyncArtifact: RawSyncArtifact(
      sessionUuid: 'sess-001',
      pathOrBlobRef: 'artifacts/sess-001.bin',
      byteLength: 256,
      contentDigest: 'sha256:deadbeef',
      verifiedAt: DateTime.utc(2026, 1, 1),
      committedAt: DateTime.utc(2026, 1, 1, 0, 1),
    ),
    deterministicMetrics: DeterministicMetrics.empty,
  );
}

void main() {
  group('ApiPayloads session summary', () {
    test('builds idempotent payload from real session report', () {
      final payload = ApiPayloads.sessionSummaryPayload(_report());

      expect(payload['payload_version'], 'session-summary-upload-v1');
      expect(payload['idempotency_key'], 'dev-abc:sess-001');
      expect(payload['device_id'], 'dev-abc');
      expect(payload['session_id'], 'sess-001');

      final session = payload['session'] as Map<String, Object?>;
      expect(session['session_id'], 'sess-001');
      expect(session['device_id'], 'dev-abc');
      expect(session['firmware_version'], '0.1.0');
      expect(session['sync_state'], 'committed');
      expect(session['overflow_incomplete_flags'], <Object?>['overflow']);

      final summary = payload['summary'] as Map<String, Object?>;
      expect(summary['candidate_event_count'], 2);
      expect(summary['crc_ok_count'], 2);
      expect(summary['crc_ok_coverage'], 1.0);
      expect(summary['is_pending_validation'], true);
      expect(summary['has_raw_sync_artifact'], true);

      final metrics = payload['metrics'] as List<Object?>;
      expect(metrics, hasLength(1));
      final metric = metrics.single as Map<String, Object?>;
      expect(metric['metric_name'], 'Candidate events (ball-hit candidates)');
      expect(metric['evidence_class'], 'measured');

      // Must be JSON-encodable (no Uint8List/DateTime leaks).
      final encoded = jsonEncode(payload);
      final decoded = jsonDecode(encoded) as Map<String, Object?>;
      expect(decoded['idempotency_key'], 'dev-abc:sess-001');
    });
  });

  group('ApiPayloads candidate events', () {
    test('builds idempotent event payload with real captured bytes', () {
      final event = _event(seq: 7, qualityFlags: 0x02);
      final payload = ApiPayloads.candidateEventPayload(event);

      expect(payload['payload_version'], 'candidate-event-upload-v1');
      expect(payload['idempotency_key'], 'dev-abc:sess-001:7');
      expect(payload['device_id'], 'dev-abc');
      expect(payload['session_id'], 'sess-001');
      expect(payload['event_seq'], 7);
      expect(payload['start_ms'], 700);
      expect(payload['duration_ms'], 50);
      expect(payload['schema_version'], 0);
      expect(payload['quality_flags'], 0x02);
      expect(payload['crc_ok'], true);

      // Raw bytes are real captured bytes, encoded as base64 for transport.
      expect(payload['raw_bytes_length'], 3);
      expect(payload['raw_bytes_b64'], base64Encode(<int>[0x01, 0x02, 7]));
      final decodedBytes = base64Decode(payload['raw_bytes_b64'] as String);
      expect(decodedBytes, <int>[0x01, 0x02, 7]);

      final features = payload['decoded_features'] as Map<String, Object?>;
      expect(features['peak_accel_g'], 3.5);
      expect(features['axis'], 'x');

      // JSON-safe.
      final encoded = jsonEncode(payload);
      final roundTrip = jsonDecode(encoded) as Map<String, Object?>;
      expect(roundTrip['idempotency_key'], 'dev-abc:sess-001:7');
    });

    test('builds bulk payload preserving per-event idempotency keys', () {
      final payload = ApiPayloads.candidateEventsBulkPayload(<CandidateEvent>[
        _event(seq: 1),
        _event(seq: 2, crcOk: false),
      ]);

      expect(payload['payload_version'], 'candidate-event-upload-v1');
      final events = payload['events'] as List<Object?>;
      expect(events, hasLength(2));

      final e1 = events[0] as Map<String, Object?>;
      final e2 = events[1] as Map<String, Object?>;
      expect(e1['idempotency_key'], 'dev-abc:sess-001:1');
      expect(e2['idempotency_key'], 'dev-abc:sess-001:2');
      expect(e2['crc_ok'], false);

      // Each item carries the full idempotent identity triple.
      for (final e in events.cast<Map<String, Object?>>()) {
        expect(e.containsKey('device_id'), isTrue);
        expect(e.containsKey('session_id'), isTrue);
        expect(e.containsKey('event_seq'), isTrue);
      }

      expect(() => jsonEncode(payload), returnsNormally);
    });
  });

  group('ApiPayloads feedback correction', () {
    test('builds idempotent feedback payload keyed by device/session/event seq',
        () {
      final feedback = UserFeedback(
        candidateEventKey: 'dev-abc:sess-001:7',
        originalPrediction: 'forehand',
        correctedLabel: 'backhand',
        reason: 'wrong swing direction',
        createdAt: DateTime.utc(2026, 5, 20, 12, 0, 0),
      );
      final upload = FeedbackCorrectionUpload.fromFeedback(feedback);
      final payload = ApiPayloads.feedbackCorrectionPayload(upload);

      expect(payload['payload_version'], 'feedback-correction-upload-v1');
      expect(payload['idempotency_key'], 'dev-abc:sess-001:7');
      expect(payload['device_id'], 'dev-abc');
      expect(payload['session_id'], 'sess-001');
      expect(payload['event_seq'], 7);
      expect(payload['candidate_event_key'], 'dev-abc:sess-001:7');
      expect(payload['original_prediction'], 'forehand');
      expect(payload['corrected_label'], 'backhand');
      expect(payload['reason'], 'wrong swing direction');
      expect(payload['created_at'], '2026-05-20T12:00:00.000Z');

      final encoded = jsonEncode(payload);
      final decoded = jsonDecode(encoded) as Map<String, Object?>;
      expect(decoded['idempotency_key'], 'dev-abc:sess-001:7');
    });

    test('parses canonical feedback key with UUID-like session id', () {
      final feedback = UserFeedback(
        candidateEventKey: 'dev-1:550e8400-e29b-41d4-a716-446655440000:42',
        originalPrediction: 'unknown',
        correctedLabel: 'serve',
        createdAt: DateTime.utc(2026, 1, 1),
      );
      final upload = FeedbackCorrectionUpload.fromFeedback(feedback);
      expect(upload.deviceId, 'dev-1');
      expect(upload.sessionId, '550e8400-e29b-41d4-a716-446655440000');
      expect(upload.eventSeq, 42);
    });

    test('rejects malformed feedback key', () {
      final feedback = UserFeedback(
        candidateEventKey: 'broken-key',
        originalPrediction: 'x',
        correctedLabel: 'y',
        createdAt: DateTime.utc(2026, 1, 1),
      );
      expect(
        () => FeedbackCorrectionUpload.fromFeedback(feedback),
        throwsArgumentError,
      );
    });
  });

  group('Idempotency keys', () {
    test('session key is device_id + session_id', () {
      expect(
        sessionIdempotencyKey(deviceId: 'd1', sessionId: 's1'),
        'd1:s1',
      );
    });

    test('event key is device_id + session_id + event_seq', () {
      expect(
        eventIdempotencyKey(deviceId: 'd1', sessionId: 's1', eventSeq: 9),
        'd1:s1:9',
      );
    });
  });
}
