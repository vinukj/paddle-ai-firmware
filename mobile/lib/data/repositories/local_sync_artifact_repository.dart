import 'dart:convert';
import 'dart:io';
import 'dart:typed_data';

import '../../domain/entities/raw_sync_artifact.dart';
import '../../domain/repositories/sync_artifact_repository.dart';

/// Simple file-backed [SyncArtifactRepository] stub using dart:io.
///
/// Stores one `<sessionUuid>.json` metadata file and one `<sessionUuid>.bin`
/// raw-bytes file per artifact in [baseDir]. Intended as a testable local stub
/// behind [SyncArtifactRepository] (no new packages).
class LocalSyncArtifactRepository implements SyncArtifactRepository {
  // ignore: prefer_initializing_formals
  LocalSyncArtifactRepository({required Directory baseDir}) : _baseDir = baseDir;

  final Directory _baseDir;

  File _metaFile(String sessionUuid) =>
      File('${_baseDir.path}/$sessionUuid.json');
  File _binFile(String sessionUuid) => File('${_baseDir.path}/$sessionUuid.bin');

  @override
  Future<void> saveArtifact(RawSyncArtifact artifact) async {
    if (!_baseDir.existsSync()) {
      _baseDir.createSync(recursive: true);
    }
    final binFile = _binFile(artifact.sessionUuid);
    final rawBytes = artifact.rawBytes ?? Uint8List(0);
    await binFile.writeAsBytes(rawBytes, flush: true);

    final meta = <String, Object?>{
      'sessionUuid': artifact.sessionUuid,
      'pathOrBlobRef': artifact.pathOrBlobRef.isNotEmpty
          ? artifact.pathOrBlobRef
          : binFile.path,
      'byteLength': artifact.byteLength,
      'contentDigest': artifact.contentDigest,
      'chunkBitmap': artifact.chunkBitmap,
      'verifiedAtMs': artifact.verifiedAt?.millisecondsSinceEpoch,
      'committedAtMs': artifact.committedAt?.millisecondsSinceEpoch,
    };
    final chunks = artifact.verifiedChunkData;
    if (chunks != null) {
      final verifiedChunkData = <String, String>{};
      for (final entry in chunks.entries) {
        verifiedChunkData[entry.key.toString()] = base64Encode(entry.value);
      }
      meta['verifiedChunkData'] = verifiedChunkData;
    }
    await _metaFile(artifact.sessionUuid).writeAsString(
      jsonEncode(meta),
      flush: true,
    );
  }

  @override
  Future<RawSyncArtifact?> getArtifact(String sessionUuid) async {
    final metaFile = _metaFile(sessionUuid);
    if (!metaFile.existsSync()) return null;
    final decoded = jsonDecode(await metaFile.readAsString());
    if (decoded is! Map<String, dynamic>) {
      throw StateError('Invalid artifact metadata for $sessionUuid');
    }

    final binFile = _binFile(sessionUuid);
    final rawBytes =
        binFile.existsSync() ? await binFile.readAsBytes() : Uint8List(0);

    final chunkDataRaw = decoded['verifiedChunkData'];
    Map<int, Uint8List>? verifiedChunkData;
    if (chunkDataRaw is Map) {
      verifiedChunkData = <int, Uint8List>{};
      for (final entry in chunkDataRaw.entries) {
        final key = int.parse(entry.key.toString());
        verifiedChunkData[key] = base64Decode(entry.value as String);
      }
    }

    DateTime? msToDateTime(Object? value) {
      if (value is int) return DateTime.fromMillisecondsSinceEpoch(value);
      return null;
    }

    return RawSyncArtifact(
      sessionUuid: decoded['sessionUuid'] as String,
      pathOrBlobRef: (decoded['pathOrBlobRef'] as String?) ?? binFile.path,
      byteLength: (decoded['byteLength'] as num).toInt(),
      contentDigest: decoded['contentDigest'] as String,
      chunkBitmap: decoded['chunkBitmap'] as String?,
      verifiedAt: msToDateTime(decoded['verifiedAtMs']),
      committedAt: msToDateTime(decoded['committedAtMs']),
      rawBytes: Uint8List.fromList(rawBytes),
      verifiedChunkData: verifiedChunkData,
    );
  }

  @override
  Future<List<RawSyncArtifact>> listArtifacts() async {
    if (!_baseDir.existsSync()) return const <RawSyncArtifact>[];
    final artifacts = <RawSyncArtifact>[];
    final entities = _baseDir.listSync().whereType<File>();
    for (final entity in entities) {
      if (!entity.path.endsWith('.json')) continue;
      final name = entity.uri.pathSegments.last;
      final sessionUuid = name.substring(0, name.length - '.json'.length);
      final artifact = await getArtifact(sessionUuid);
      if (artifact != null) artifacts.add(artifact);
    }
    artifacts.sort((a, b) => a.sessionUuid.compareTo(b.sessionUuid));
    return List<RawSyncArtifact>.unmodifiable(artifacts);
  }

  @override
  Future<void> deleteArtifact(String sessionUuid) async {
    final metaFile = _metaFile(sessionUuid);
    final binFile = _binFile(sessionUuid);
    if (metaFile.existsSync()) await metaFile.delete();
    if (binFile.existsSync()) await binFile.delete();
  }
}
