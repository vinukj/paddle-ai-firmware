import 'package:flutter_test/flutter_test.dart';
import 'package:paddle_mobile/data/repositories/in_memory_sync_artifact_repository.dart';
import 'package:paddle_mobile/domain/entities/raw_sync_artifact.dart';

RawSyncArtifact _artifact(String sessionUuid, {int bytes = 128}) {
  return RawSyncArtifact(
    sessionUuid: sessionUuid,
    pathOrBlobRef: '/tmp/$sessionUuid.bin',
    byteLength: bytes,
    contentDigest: 'digest-$sessionUuid',
  );
}

void main() {
  group('InMemorySyncArtifactRepository', () {
    test('saves and retrieves artifacts by session uuid', () async {
      final repo = InMemorySyncArtifactRepository();
      final artifact = _artifact('s1');

      await repo.saveArtifact(artifact);

      expect(await repo.getArtifact('s1'), same(artifact));
      expect(await repo.getArtifact('missing'), isNull);
    });

    test('lists artifacts sorted by session uuid', () async {
      final repo = InMemorySyncArtifactRepository();
      await repo.saveArtifact(_artifact('s2'));
      await repo.saveArtifact(_artifact('s1'));

      final artifacts = await repo.listArtifacts();

      expect(artifacts.map((a) => a.sessionUuid), ['s1', 's2']);
    });

    test('deletes artifact by session uuid', () async {
      final repo = InMemorySyncArtifactRepository();
      await repo.saveArtifact(_artifact('s1'));

      await repo.deleteArtifact('s1');

      expect(await repo.getArtifact('s1'), isNull);
    });
  });
}
