import 'dart:convert';

import 'package:http/http.dart' as http;

import 'api_config.dart';

/// Backend endpoints (aligned with backend/app/server.py).
///
/// Idempotent ingest:
/// - POST /v1/ingest/session : session+summary+events (idempotent by device_id+session_id+event_seq)
/// - POST /v1/sessions/{device_id}/{session_id}/feedback : feedback correction
class PaddleApiEndpoints {
  const PaddleApiEndpoints._();

  static const String ingestSession = '/v1/ingest/session';
  static String feedback(String deviceId, String sessionId) =>
      '/v1/sessions/$deviceId/$sessionId/feedback';
}

/// Outcome of an API upload attempt.
class ApiUploadResult {
  const ApiUploadResult._({
    required this.ok,
    required this.statusCode,
    required this.endpoint,
    this.responseBody,
    this.errorMessage,
  });

  factory ApiUploadResult.success({
    required int statusCode,
    required String endpoint,
    String? responseBody,
  }) {
    return ApiUploadResult._(
      ok: true,
      statusCode: statusCode,
      endpoint: endpoint,
      responseBody: responseBody,
    );
  }

  factory ApiUploadResult.failure({
    required int statusCode,
    required String endpoint,
    String? responseBody,
    String? errorMessage,
  }) {
    return ApiUploadResult._(
      ok: false,
      statusCode: statusCode,
      endpoint: endpoint,
      responseBody: responseBody,
      errorMessage: errorMessage,
    );
  }

  final bool ok;
  final int statusCode;
  final String endpoint;
  final String? responseBody;
  final String? errorMessage;

  @override
  String toString() {
    if (ok) return 'ApiUploadResult(ok, status=$statusCode, endpoint=$endpoint)';
    return 'ApiUploadResult(err, status=$statusCode, endpoint=$endpoint, '
        'message=${errorMessage ?? responseBody ?? ''})';
  }
}

/// Minimal HTTP client for posting real captured data to the Paddle backend.
///
/// This client does not generate or fake data; it only serializes and posts the
/// payloads it is given.
class PaddleApiClient {
  PaddleApiClient({
    required this.config,
    http.Client? httpClient,
  }) : _httpClient = httpClient ?? http.Client();

  final PaddleApiConfig config;
  final http.Client _httpClient;

  /// POSTs a real session+summary+events ingest payload to backend.
  Future<ApiUploadResult> postIngestSession(
    Map<String, Object?> payload,
  ) {
    return _postJson(PaddleApiEndpoints.ingestSession, payload);
  }

  /// Back-compat wrapper: posts as ingest-session payload.
  Future<ApiUploadResult> postSessionSummary(
    Map<String, Object?> payload,
  ) {
    return postIngestSession(payload);
  }

  /// Back-compat wrapper: posts events as part of an ingest payload.
  /// Caller should prefer postIngestSession with full session context.
  Future<ApiUploadResult> postCandidateEvents(
    Map<String, Object?> payload,
  ) {
    return postIngestSession(payload);
  }

  /// POSTs a real feedback correction payload.
  Future<ApiUploadResult> postFeedbackCorrection(
    Map<String, Object?> payload, {
    String? deviceId,
    String? sessionId,
  }) {
    final did = deviceId ?? (payload['device_id']?.toString() ?? '');
    final sid = sessionId ?? (payload['session_id']?.toString() ?? '');
    return _postJson(PaddleApiEndpoints.feedback(did, sid), payload);
  }

  Future<ApiUploadResult> _postJson(
    String path,
    Map<String, Object?> payload,
  ) async {
    final uri = config.resolve(path);
    try {
      final response = await _httpClient
          .post(
            uri,
            headers: config.headers(),
            body: jsonEncode(payload),
          )
          .timeout(config.timeout);

      if (response.statusCode >= 200 && response.statusCode < 300) {
        return ApiUploadResult.success(
          statusCode: response.statusCode,
          endpoint: path,
          responseBody: response.body,
        );
      }
      return ApiUploadResult.failure(
        statusCode: response.statusCode,
        endpoint: path,
        responseBody: response.body,
        errorMessage: 'HTTP ${response.statusCode}',
      );
    } catch (e) {
      return ApiUploadResult.failure(
        statusCode: 0,
        endpoint: path,
        errorMessage: '$e',
      );
    }
  }

  void close() {
    _httpClient.close();
  }
}
