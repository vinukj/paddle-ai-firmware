import 'dart:convert';

import '../analysis/session_report.dart';
import '../domain/entities/candidate_event.dart';
import '../domain/entities/session.dart';
import '../domain/entities/session_metric.dart';
import '../domain/entities/user_feedback.dart';

/// Stable idempotency key for a session-scoped record.
String sessionIdempotencyKey({
  required String deviceId,
  required String sessionId,
}) {
  return '$deviceId:$sessionId';
}

/// Stable idempotency key for an event-scoped record.
///
/// This is the canonical key required by the backend upload contract:
/// device_id + session_id + event_seq.
String eventIdempotencyKey({
  required String deviceId,
  required String sessionId,
  required int eventSeq,
}) {
  return '$deviceId:$sessionId:$eventSeq';
}

/// Real feedback correction bound to the captured event identity.
///
/// [UserFeedback] stores [UserFeedback.candidateEventKey] but not the
/// decomposed identity fields; this wrapper carries the explicit ids so the
/// upload payload is unambiguous and idempotent.
class FeedbackCorrectionUpload {
  const FeedbackCorrectionUpload({
    required this.deviceId,
    required this.sessionId,
    required this.eventSeq,
    required this.feedback,
  });

  final String deviceId;
  final String sessionId;
  final int eventSeq;
  final UserFeedback feedback;

  /// Builds from a [UserFeedback] whose [UserFeedback.candidateEventKey] is in
  /// the canonical `deviceId:sessionId:eventSeq` format.
  factory FeedbackCorrectionUpload.fromFeedback(UserFeedback feedback) {
    final parts = feedback.candidateEventKey.split(':');
    if (parts.length < 3) {
      throw ArgumentError.value(
        feedback.candidateEventKey,
        'feedback.candidateEventKey',
        'Expected canonical key format deviceId:sessionId:eventSeq',
      );
    }
    // sessionId may theoretically contain ':'? No - UUIDs don't; but be safe by
    // parsing first, last, and joining middle as sessionId.
    final deviceId = parts.first;
    final eventSeq = int.tryParse(parts.last);
    if (eventSeq == null) {
      throw ArgumentError.value(
        feedback.candidateEventKey,
        'feedback.candidateEventKey',
        'Event seq (last segment) must be an integer',
      );
    }
    final sessionId = parts.sublist(1, parts.length - 1).join(':');
    return FeedbackCorrectionUpload(
      deviceId: deviceId,
      sessionId: sessionId,
      eventSeq: eventSeq,
      feedback: feedback,
    );
  }
}

/// Builds JSON-ready payloads from real captured domain objects.
///
/// No synthetic/dummy data is generated here; every field is sourced from the
/// provided domain/report objects.
class ApiPayloads {
  const ApiPayloads._();

  static const String sessionSummaryPayloadVersion =
      'session-summary-upload-v1';
  static const String candidateEventPayloadVersion =
      'candidate-event-upload-v1';
  static const String feedbackCorrectionPayloadVersion =
      'feedback-correction-upload-v1';

  /// Serializes a real [Session] to a JSON-ready map.
  static Map<String, Object?> sessionToJson(Session session) {
    return <String, Object?>{
      'session_id': session.sessionUuid,
      'device_id': session.deviceId,
      'player_id': session.playerId,
      'setup_id': session.setupId,
      'sport': session.sport,
      'start_mono_ms': session.startMonoMs,
      'end_mono_ms': session.endMonoMs,
      'wall_clock_anchor': session.wallClockAnchor?.toIso8601String(),
      'firmware_version': session.firmwareVersion,
      'protocol_version': session.protocolVersion,
      'schema_version': session.schemaVersion,
      'event_count': session.eventCount,
      'expected_bytes': session.expectedBytes,
      'digest': session.digest,
      'integrity_status': session.integrityStatus,
      'sync_state': session.syncState.name,
      'overflow_incomplete_flags':
          session.overflowIncompleteFlags.toList()..sort(),
      'sensor_config': _jsonSafeMap(session.sensorConfig),
      'quality_summary': _jsonSafeMap(session.qualitySummary),
    };
  }

  /// Serializes a [SessionMetric] to a JSON-ready map.
  static Map<String, Object?> metricToJson(SessionMetric metric) {
    return <String, Object?>{
      'session_id': metric.sessionUuid,
      'metric_name': metric.metricName,
      'value': metric.value,
      'unit': metric.unit,
      'evidence_class': metric.evidenceClass.name,
      'formula_or_model_version': metric.formulaOrModelVersion,
      'sample_count': metric.sampleCount,
      'denominator': metric.denominator,
      'confidence_or_coverage': metric.confidenceOrCoverage,
      'comparison_window': metric.comparisonWindow,
    };
  }

  /// Builds an idempotent session-summary upload payload from a real
  /// [SessionReport].
  ///
  /// Idempotency key: `device_id + session_id`.
  static Map<String, Object?> sessionSummaryPayload(SessionReport report) {
    final session = report.session;
    return <String, Object?>{
      'payload_version': sessionSummaryPayloadVersion,
      'idempotency_key': sessionIdempotencyKey(
        deviceId: session.deviceId,
        sessionId: session.sessionUuid,
      ),
      'device_id': session.deviceId,
      'session_id': session.sessionUuid,
      'session': sessionToJson(session),
      'summary': <String, Object?>{
        'candidate_event_count': report.candidateEventCount,
        'crc_ok_count': report.crcOkCount,
        'crc_failed_count': report.crcFailedCount,
        'quality_flagged_event_count': report.qualityFlaggedEventCount,
        'usable_event_count': report.usableEventCount,
        'crc_ok_coverage': report.crcOkCoverage,
        'is_pending_validation': report.isPendingValidation,
        'pending_validation_label': report.pendingValidationLabel,
        'quality_caveats': List<String>.from(report.qualityCaveats),
        'has_raw_sync_artifact': report.hasRawSyncArtifact,
        'raw_sync_artifact': report.rawSyncArtifact == null
            ? null
            : <String, Object?>{
                'path_or_blob_ref': report.rawSyncArtifact!.pathOrBlobRef,
                'byte_length': report.rawSyncArtifact!.byteLength,
                'content_digest': report.rawSyncArtifact!.contentDigest,
                'chunk_bitmap': report.rawSyncArtifact!.chunkBitmap,
                'verified_at':
                    report.rawSyncArtifact!.verifiedAt?.toIso8601String(),
                'committed_at':
                    report.rawSyncArtifact!.committedAt?.toIso8601String(),
              },
      },
      'metrics':
          report.metrics.map(metricToJson).toList(growable: false),
    };
  }

  /// Backend-compatible ingest payload (POST /v1/ingest/session).
  /// Includes session + summary + real events (idempotent by device/session/event_seq).
  static Map<String, Object?> backendIngestPayload(
    SessionReport report,
    List<CandidateEvent> events,
  ) {
    final session = report.session;
    return <String, Object?>{
      'idempotency_key': sessionIdempotencyKey(
        deviceId: session.deviceId,
        sessionId: session.sessionUuid,
      ),
      'device_id': session.deviceId,
      'session_id': session.sessionUuid,
      'session': sessionToJson(session),
      'summary': <String, Object?>{
        ...((sessionSummaryPayload(report)['summary'] as Map<String, Object?>)),
        'metrics_json': report.metrics.map(metricToJson).toList(growable: false),
      },
      'events': events.map((e) => <String, Object?>{
        'device_id': e.deviceId,
        'session_id': e.sessionUuid,
        'event_seq': e.eventSeq,
        'start_ms': e.startMs,
        'duration_ms': e.durationMs,
        'schema_version': e.schemaVersion,
        'quality_flags': e.qualityFlags,
        'crc_ok': e.crcOk,
        'raw_bytes_b64': base64Encode(e.rawBytes),
        'decoded_features': _jsonSafeMap(e.decodedFeatures),
      }).toList(growable: false),
      'sync_state': <String, Object?>{
        'device_id': session.deviceId,
        'session_id': session.sessionUuid,
        'state': session.syncState.name,
      },
    };
  }

  /// Serializes a real captured [CandidateEvent] to an idempotent JSON payload.
  ///
  /// Idempotency key: `device_id + session_id + event_seq`.
  static Map<String, Object?> candidateEventPayload(CandidateEvent event) {
    return <String, Object?>{
      'payload_version': candidateEventPayloadVersion,
      'idempotency_key': eventIdempotencyKey(
        deviceId: event.deviceId,
        sessionId: event.sessionUuid,
        eventSeq: event.eventSeq,
      ),
      'device_id': event.deviceId,
      'session_id': event.sessionUuid,
      'event_seq': event.eventSeq,
      'start_ms': event.startMs,
      'duration_ms': event.durationMs,
      'schema_version': event.schemaVersion,
      'quality_flags': event.qualityFlags,
      'crc_ok': event.crcOk,
      // Real captured bytes, base64-encoded for JSON transport (no fake data).
      'raw_bytes_b64': base64Encode(event.rawBytes),
      'raw_bytes_length': event.rawBytes.length,
      'decoded_features': _jsonSafeMap(event.decodedFeatures),
    };
  }

  /// Builds a bulk events upload payload containing only real captured events.
  static Map<String, Object?> candidateEventsBulkPayload(
    List<CandidateEvent> events,
  ) {
    return <String, Object?>{
      'payload_version': candidateEventPayloadVersion,
      'events': events.map(candidateEventPayload).toList(growable: false),
    };
  }

  /// Builds an idempotent feedback-correction upload payload.
  ///
  /// Idempotency key: `device_id + session_id + event_seq`.
  static Map<String, Object?> feedbackCorrectionPayload(
    FeedbackCorrectionUpload upload,
  ) {
    final feedback = upload.feedback;
    return <String, Object?>{
      'payload_version': feedbackCorrectionPayloadVersion,
      'idempotency_key': eventIdempotencyKey(
        deviceId: upload.deviceId,
        sessionId: upload.sessionId,
        eventSeq: upload.eventSeq,
      ),
      'device_id': upload.deviceId,
      'session_id': upload.sessionId,
      'event_seq': upload.eventSeq,
      'candidate_event_key': feedback.candidateEventKey,
      'original_prediction': feedback.originalPrediction,
      'corrected_label': feedback.correctedLabel,
      'reason': feedback.reason,
      'created_at': feedback.createdAt.toIso8601String(),
    };
  }

  /// Ensures a map contains only JSON-safe values (converts non-safe values
  /// to strings). This prevents runtime encoding errors from unexpected domain
  /// map values while preserving real data.
  static Map<String, Object?> _jsonSafeMap(Map<String, Object?> source) {
    final out = <String, Object?>{};
    for (final entry in source.entries) {
      out[entry.key] = _jsonSafeValue(entry.value);
    }
    return out;
  }

  static Object? _jsonSafeValue(Object? value) {
    if (value == null || value is String || value is num || value is bool) {
      return value;
    }
    if (value is List) {
      return value.map(_jsonSafeValue).toList(growable: false);
    }
    if (value is Map) {
      final out = <String, Object?>{};
      for (final entry in value.entries) {
        out[entry.key.toString()] = _jsonSafeValue(entry.value);
      }
      return out;
    }
    // Preserve real value as string rather than dropping it.
    return value.toString();
  }
}
