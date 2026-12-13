import 'paddle_api_client.dart';

/// Kind of upload payload (maps to a backend endpoint).
enum UploadKind {
  sessionSummary,
  candidateEvents,
  feedbackCorrection,
}

/// A real payload waiting to be uploaded (or retried).
///
/// No synthetic data: [payload] must be built from real captured domain data.
class PendingUpload {
  PendingUpload({
    required this.kind,
    required this.idempotencyKey,
    required this.payload,
    DateTime? enqueuedAt,
    this.attempts = 0,
    this.lastError,
  }) : enqueuedAt = enqueuedAt ?? DateTime.now().toUtc();

  final UploadKind kind;
  final String idempotencyKey;
  final Map<String, Object?> payload;
  final DateTime enqueuedAt;
  final int attempts;
  final String? lastError;

  PendingUpload copyWith({int? attempts, String? lastError}) {
    return PendingUpload(
      kind: kind,
      idempotencyKey: idempotencyKey,
      payload: payload,
      enqueuedAt: enqueuedAt,
      attempts: attempts ?? this.attempts,
      lastError: lastError ?? this.lastError,
    );
  }
}

/// In-memory offline-safe upload queue / retry stub.
///
/// - Stores real payloads only (no fake/synthetic data generation).
/// - Dedupes by (kind, idempotencyKey) so the same real record is not queued
///   multiple times; the latest payload for that key replaces the previous one
///   (safe because payloads are idempotent).
/// - [flush] attempts delivery in FIFO order and keeps failures for retry.
///
/// This is a stub: it is not durable across app restarts. A durable
/// implementation can persist [PendingUpload] records behind the same interface.
class UploadQueue {
  UploadQueue({this.maxAttempts = 5});

  final int maxAttempts;
  final List<PendingUpload> _items = <PendingUpload>[];

  List<PendingUpload> get pending => List<PendingUpload>.unmodifiable(_items);

  int get length => _items.length;
  bool get isEmpty => _items.isEmpty;

  /// Enqueues a real payload. If the same (kind, idempotencyKey) is already
  /// pending, the payload is replaced (idempotent upsert) and attempt count is
  /// preserved.
  void enqueue(PendingUpload upload) {
    final idx = _items.indexWhere(
      (p) => p.kind == upload.kind && p.idempotencyKey == upload.idempotencyKey,
    );
    if (idx >= 0) {
      final existing = _items[idx];
      _items[idx] = PendingUpload(
        kind: upload.kind,
        idempotencyKey: upload.idempotencyKey,
        payload: upload.payload,
        enqueuedAt: existing.enqueuedAt,
        attempts: existing.attempts,
        lastError: existing.lastError,
      );
      return;
    }
    _items.add(upload);
  }

  /// Attempts to upload all pending items using [client].
  ///
  /// Returns the number of items successfully delivered. Failures remain queued
  /// (unless maxAttempts is exceeded, in which case they are dropped and
  /// reported via [onDropped]).
  Future<int> flush(
    PaddleApiClient client, {
    void Function(PendingUpload dropped)? onDropped,
  }) async {
    var delivered = 0;
    // Work on a snapshot order; mutate the underlying list carefully.
    var i = 0;
    while (i < _items.length) {
      final item = _items[i];
      final result = await _send(client, item);
      if (result.ok) {
        _items.removeAt(i);
        delivered++;
        continue;
      }

      final updated = item.copyWith(
        attempts: item.attempts + 1,
        lastError: result.errorMessage ?? result.responseBody ?? 'unknown error',
      );
      if (updated.attempts >= maxAttempts) {
        _items.removeAt(i);
        onDropped?.call(updated);
        continue;
      }
      _items[i] = updated;
      i++;
    }
    return delivered;
  }

  Future<ApiUploadResult> _send(PaddleApiClient client, PendingUpload item) {
    switch (item.kind) {
      case UploadKind.sessionSummary:
        return client.postSessionSummary(item.payload);
      case UploadKind.candidateEvents:
        return client.postCandidateEvents(item.payload);
      case UploadKind.feedbackCorrection:
        return client.postFeedbackCorrection(item.payload);
    }
  }

  void remove(String idempotencyKey, UploadKind kind) {
    _items.removeWhere(
      (p) => p.kind == kind && p.idempotencyKey == idempotencyKey,
    );
  }

  void clear() => _items.clear();
}
