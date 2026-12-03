import 'dart:typed_data';

/// Immutable raw sync artifact / verified bytes reference (§6, §7).
class RawSyncArtifact {
  const RawSyncArtifact({
    required this.sessionUuid,
    required this.pathOrBlobRef,
    required this.byteLength,
    required this.contentDigest,
    this.chunkBitmap,
    this.verifiedAt,
    this.committedAt,
    this.rawBytes,
    this.verifiedChunkData,
  });

  final String sessionUuid;
  final String pathOrBlobRef;
  final int byteLength;
  final String contentDigest;
  final String? chunkBitmap; // TODO(M2): compact bitmap/interval representation.
  final DateTime? verifiedAt;
  final DateTime? committedAt;

  /// Optional in-memory/stub raw bytes for persisted-resume flows.
  /// Real implementations should prefer durable file/blob storage referenced by
  /// [pathOrBlobRef].
  final Uint8List? rawBytes;

  /// Optional in-memory chunk data for persisted-resume flows (stub).
  /// Keys are chunk indices; values are chunk bytes.
  final Map<int, Uint8List>? verifiedChunkData;
}
