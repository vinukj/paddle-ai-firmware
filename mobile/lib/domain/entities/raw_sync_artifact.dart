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
  });

  final String sessionUuid;
  final String pathOrBlobRef;
  final int byteLength;
  final String contentDigest;
  final String? chunkBitmap; // TODO(M2): compact bitmap/interval representation.
  final DateTime? verifiedAt;
  final DateTime? committedAt;
}
