import 'dart:io';
import 'dart:typed_data';

import 'package:flutter_test/flutter_test.dart';
import 'package:paddle_mobile/data/repositories/local_sync_artifact_repository.dart';
import 'package:paddle_mobile/domain/entities/raw_sync_artifact.dart';

RawSyncArtifact _artifact(
  String sessionUuid, {
  List<int> bytes = const [1, 2, 3, 4],
  String? contentDigest,
  Map<int, Uint8List>? verifiedChunkData,
}) {
  final rawBytes = Uint8List.fromList(bytes);
  return RawSyncArtifact(
    sessionUuid: sessionUuid,
    pathOrBlobRef: 'artifacts/$sessionUuid.bin',
    byteLength: rawBytes.length,
    contentDigest: contentDigest ?? 'digest-$sessionUuid',
    rawBytes: rawBytes,
    verifiedChunkData: verifiedChunkData,
  );
}

void main() {
  group('LocalSyncArtifactRepository (file-backed stub)', () {
    late Directory tempDir;
    late LocalSyncArtifactRepository repo;

    setUp(() {
      tempDir = Directory.systemTemp.createTempSync('paddle_sync_artifact_');
      repo = LocalSyncArtifactRepository(baseDir: tempDir);
    });

    tearDown(() {
      if (tempDir.existsSync()) {
        tempDir.deleteSync(recursive: true);
      }
    });

    test('saves and retrieves artifacts by session uuid', () async {
      final artifact = _artifact('s1', bytes: [10, 20, 30]);

      await repo.saveArtifact(artifact);
      final loaded = await repo.getArtifact('s1');

      expect(loaded, isNotNull);
      expect(loaded!.sessionUuid, 's1');
      expect(loaded.pathOrBlobRef, 'artifacts/s1.bin');
      expect(loaded.byteLength, 3);
      expect(loaded.contentDigest, 'digest-s1');
      expect(loaded.rawBytes, Uint8List.fromList([10, 20, 30]));
      expect(await repo.getArtifact('missing'), isNull);
    });

    test('persists across repository instances', () async {
      await repo.saveArtifact(_artifact('s1', bytes: [7, 8, 9]));

      final repo2 = LocalSyncArtifactRepository(baseDir: tempDir);
      final loaded = await repo2.getArtifact('s1');

      expect(loaded, isNotNull);
      expect(loaded!.sessionUuid, 's1');
      expect(loaded.rawBytes, Uint8List.fromList([7, 8, 9]));
      expect(loaded.contentDigest, 'digest-s1');
    });

    test('lists artifacts sorted by session uuid', () async {
      await repo.saveArtifact(_artifact('s2'));
      await repo.saveArtifact(_artifact('s1'));

      final artifacts = await repo.listArtifacts();

      expect(artifacts.map((a) => a.sessionUuid), ['s1', 's2']);
    });

    test('deletes artifact by session uuid', () async {
      await repo.saveArtifact(_artifact('s1'));

      await repo.deleteArtifact('s1');

      expect(await repo.getArtifact('s1'), isNull);
      expect(await repo.listArtifacts(), isEmpty);
    });

    test('overwrites existing artifact on save', () async {
      await repo.saveArtifact(_artifact('s1', bytes: [1], contentDigest: 'old'));
      await repo.saveArtifact(_artifact('s1', bytes: [2, 3], contentDigest: 'new'));

      final loaded = await repo.getArtifact('s1');
      expect(loaded, isNotNull);
      expect(loaded!.contentDigest, 'new');
      expect(loaded.byteLength, 2);
      expect(loaded.rawBytes, Uint8List.fromList([2, 3]));
    });
  });
}
