import '../analysis/session_report.dart';
import '../domain/entities/candidate_event.dart';

import 'api_payloads.dart';
import 'paddle_api_client.dart';
import 'upload_queue.dart';

/// High-level service that uploads real captured Paddle data to the backend.
///
/// Wiring (real data only):
/// - [uploadSessionSummary] takes a [SessionReport] produced by
///   [SessionReportBuilder] from committed session metadata + decoded candidate
///   events (+ optional raw sync artifact reference). No synthetic data.
/// - [uploadCandidateEvents] takes real [CandidateEvent]s decoded from the
///   synced session artifact.
/// - [uploadFeedbackCorrection] takes a [FeedbackCorrectionUpload] that binds
///   a real [UserFeedback] to the captured event identity
///   (device_id/session_id/event_seq).
///
/// Offline-safe behavior: on network/HTTP failure, the real payload is enqueued
/// in [queue] for later retry via [flushPending]. No fake data is generated.
class PaddleUploadService {
  PaddleUploadService({
    required this.client,
    UploadQueue? queue,
  }) : queue = queue ?? UploadQueue();

  final PaddleApiClient client;
  final UploadQueue queue;

  /// Uploads a real session summary derived from committed captured data.
  Future<ApiUploadResult> uploadSessionSummary(
    SessionReport report, {
    List<CandidateEvent> events = const <CandidateEvent>[],
    bool enqueueOnFailure = true,
  }) async {
    final payload = ApiPayloads.backendIngestPayload(report, events);
    final key = payload['idempotency_key'] as String;
    final result = await client.postIngestSession(payload);
    if (!result.ok && enqueueOnFailure) {
      queue.enqueue(PendingUpload(
        kind: UploadKind.sessionSummary,
        idempotencyKey: key,
        payload: payload,
        lastError: result.errorMessage,
      ));
    }
    return result;
  }

  /// Uploads real captured candidate events via backend ingest endpoint.
  ///
  /// [events] must be real events (e.g. decoded from a synced session file).
  /// The payload is idempotent per event by (device_id, session_id, event_seq).
  Future<ApiUploadResult> uploadCandidateEvents(
    List<CandidateEvent> events, {
    SessionReport? report,
    bool enqueueOnFailure = true,
  }) async {
    if (events.isEmpty) {
      return ApiUploadResult.failure(
        statusCode: 0,
        endpoint: PaddleApiEndpoints.ingestSession,
        errorMessage: 'No events to upload',
      );
    }
    final payload = report != null
        ? ApiPayloads.backendIngestPayload(report, events)
        : <String, Object?>{
            'device_id': events.first.deviceId,
            'session_id': events.first.sessionUuid,
            'events': ApiPayloads.candidateEventsBulkPayload(events)['events'],
          };
    final first = events.first;
    final last = events.last;
    final key =
        '${first.deviceId}:${first.sessionUuid}:${first.eventSeq}-${last.eventSeq}:n=${events.length}';
    final result = await client.postIngestSession(payload);
    if (!result.ok && enqueueOnFailure) {
      queue.enqueue(PendingUpload(
        kind: UploadKind.candidateEvents,
        idempotencyKey: key,
        payload: payload,
        lastError: result.errorMessage,
      ));
    }
    return result;
  }

  /// Uploads a real user feedback correction for a captured event.
  Future<ApiUploadResult> uploadFeedbackCorrection(
    FeedbackCorrectionUpload correction, {
    bool enqueueOnFailure = true,
  }) async {
    final payload = ApiPayloads.feedbackCorrectionPayload(correction);
    final key = payload['idempotency_key'] as String;
    final result = await client.postFeedbackCorrection(payload);
    if (!result.ok && enqueueOnFailure) {
      queue.enqueue(PendingUpload(
        kind: UploadKind.feedbackCorrection,
        idempotencyKey: key,
        payload: payload,
        lastError: result.errorMessage,
      ));
    }
    return result;
  }

  /// Retries pending uploads (offline-safe queue flush).
  Future<int> flushPending() => queue.flush(client);
}
