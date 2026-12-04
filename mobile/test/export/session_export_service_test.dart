import 'dart:convert';
import 'dart:io';

import 'package:flutter_test/flutter_test.dart';
import 'package:paddle_mobile/analysis/session_report.dart';
import 'package:paddle_mobile/domain/entities/raw_sync_artifact.dart';
import 'package:paddle_mobile/domain/entities/session.dart';
import 'package:paddle_mobile/domain/entities/session_metric.dart';
import 'package:paddle_mobile/export/session_export_service.dart';
import 'package:paddle_mobile/presentation/screens/debug_ble_sync_demo_screen.dart';

SessionReport _report({RawSyncArtifact? artifact}) {
  return SessionReport(
    session: Session(
      sessionUuid: 'session-1',
      deviceId: 'device-1',
      playerId: 'player-1',
      setupId: 'setup-1',
      sport: 'padel',
      startMonoMs: 100,
      endMonoMs: 200,
      firmwareVersion: 'fw-1',
      protocolVersion: 'v0-draft',
      schemaVersion: 0,
      eventCount: 2,
      expectedBytes: 512,
      digest: 'session-digest',
      integrityStatus: 'verified',
      syncState: SessionSyncState.committed,
    ),
    candidateEventCount: 2,
    crcOkCount: 2,
    crcFailedCount: 0,
    qualityFlaggedEventCount: 0,
    metrics: const <SessionMetric>[
      SessionMetric(
        sessionUuid: 'session-1',
        metricName: 'Candidate events',
        value: 2,
        unit: 'count',
        evidenceClass: EvidenceClass.measured,
        formulaOrModelVersion: 'session-report-skeleton-v1',
        sampleCount: 2,
        denominator: 2,
        confidenceOrCoverage: 1,
      ),
    ],
    qualityCaveats: const <String>[],
    isPendingValidation: true,
    pendingValidationLabel: SessionReportBuilderPendingLabel.label,
    rawSyncArtifact: artifact,
  );
}

class SessionReportBuilderPendingLabel {
  static const String label =
      'Pending validation: deterministic skeleton only. '
      'No ML stroke classification or validated performance claims.';
}

void main() {
  group('LocalSessionExportServiceStub', () {
    test('creates deterministic export metadata/files in base dir', () async {
      final baseDir = await Directory.systemTemp.createTemp('paddle-export-test-');
      addTearDown(() async {
        if (await baseDir.exists()) {
          await baseDir.delete(recursive: true);
        }
      });

      final service = LocalSessionExportServiceStub(
        baseDirectory: baseDir,
        nowUtc: () => DateTime.utc(2026, 1, 2, 3, 4, 5),
      );
      final report = _report();

      final bundle = await service.prepareSessionExport(report);

      expect(bundle.sessionUuid, 'session-1');
      expect(bundle.outputDirectoryPath, '${baseDir.path}/session_exports/session-1');
      expect(bundle.metadata.formatVersion, 'session-export-v1');
      expect(bundle.metadata.createdAtIso8601, '2026-01-02T03:04:05.000Z');
      expect(bundle.metadata.reportIncluded, isTrue);
      expect(bundle.metadata.rawArtifactBytesIncluded, isFalse);
      expect(bundle.metadata.parsedDraftSessionFileSummaryIncluded, isFalse);
      expect(bundle.metadata.artifactPresent, isFalse);

      final metadataFile = File('${bundle.outputDirectoryPath}/export_metadata.json');
      final summaryFile = File('${bundle.outputDirectoryPath}/session_report_summary.json');
      expect(await metadataFile.exists(), isTrue);
      expect(await summaryFile.exists(), isTrue);

      final metadataJson =
          jsonDecode(await metadataFile.readAsString()) as Map<String, dynamic>;
      final summaryJson =
          jsonDecode(await summaryFile.readAsString()) as Map<String, dynamic>;

      expect(metadataJson['sessionUuid'], 'session-1');
      expect(metadataJson['createdAt'], '2026-01-02T03:04:05.000Z');
      expect(metadataJson['rawArtifactBytesIncluded'], isFalse);
      expect(metadataJson['parsedDraftSessionFileSummaryIncluded'], isFalse);
      expect(summaryJson['exportMetadata']['sessionUuid'], 'session-1');
      expect(summaryJson['privacy']['cloudUpload'], isFalse);
      expect(summaryJson['privacy']['localOnly'], isTrue);

      // Deterministic: second run with same inputs overwrites same content.
      final bundle2 = await service.prepareSessionExport(report);
      expect(bundle2.outputDirectoryPath, bundle.outputDirectoryPath);
      expect(
        await metadataFile.readAsString(),
        const JsonEncoder.withIndent('  ').convert(metadataJson),
      );
      expect(bundle2.files.map((f) => f.kind), ['export_metadata', 'session_report_summary']);
    });

    test('includes clear privacy labels and no-cloud-upload boundary', () async {
      final baseDir = await Directory.systemTemp.createTemp('paddle-export-test-');
      addTearDown(() async {
        if (await baseDir.exists()) {
          await baseDir.delete(recursive: true);
        }
      });

      final service = LocalSessionExportServiceStub(
        baseDirectory: baseDir,
        nowUtc: () => DateTime.utc(2026, 1, 2),
      );
      final bundle = await service.prepareSessionExport(_report());

      final labelIds = bundle.metadata.privacyLabels.map((l) => l.id).toList();
      expect(labelIds, contains('local_only_no_cloud_upload'));
      expect(labelIds, contains('contains_session_metadata'));
      expect(labelIds, contains('review_before_sharing'));
      expect(
        bundle.metadata.privacyLabels
            .any((l) => l.description.toLowerCase().contains('no cloud upload')),
        isTrue,
      );
      expect(bundle.metadata.rawArtifactBytesIncluded, isFalse);
    });

    test('includes artifact metadata when artifact is present', () async {
      final baseDir = await Directory.systemTemp.createTemp('paddle-export-test-');
      addTearDown(() async {
        if (await baseDir.exists()) {
          await baseDir.delete(recursive: true);
        }
      });

      final service = LocalSessionExportServiceStub(
        baseDirectory: baseDir,
        nowUtc: () => DateTime.utc(2026, 1, 2),
      );
      final report = _report(
        artifact: RawSyncArtifact(
          sessionUuid: 'session-1',
          pathOrBlobRef: 'artifact/session-1.bin',
          byteLength: 123,
          contentDigest: 'sha256:abc',
          committedAt: DateTime.utc(2026, 1, 1),
        ),
      );

      final bundle = await service.prepareSessionExport(report);
      final labelIds = bundle.metadata.privacyLabels.map((l) => l.id).toList();
      expect(labelIds, contains('contains_raw_artifact_metadata'));
      expect(bundle.metadata.artifactMetadataIncluded, isTrue);
      expect(bundle.metadata.artifactPresent, isTrue);
      expect(bundle.metadata.artifactByteLength, 123);
      expect(bundle.metadata.artifactContentDigest, 'sha256:abc');

      final summaryJson = jsonDecode(
        await File('${bundle.outputDirectoryPath}/session_report_summary.json')
            .readAsString(),
      ) as Map<String, dynamic>;
      expect(summaryJson['artifact']['pathOrBlobRef'], 'artifact/session-1.bin');
      expect(summaryJson['artifact']['rawBytesAvailable'], isFalse);
    });

    test(
      'includes parsed draft session-file summary JSON when raw artifact bytes are available',
      () async {
        final baseDir =
            await Directory.systemTemp.createTemp('paddle-export-test-');
        addTearDown(() async {
          if (await baseDir.exists()) {
            await baseDir.delete(recursive: true);
          }
        });

        final service = LocalSessionExportServiceStub(
          baseDirectory: baseDir,
          nowUtc: () => DateTime.utc(2026, 1, 2, 3, 4, 5),
        );
        final rawBytes = sessionFileV0ExampleBytes();
        final report = _report(
          artifact: RawSyncArtifact(
            sessionUuid: 'session-1',
            pathOrBlobRef: 'artifact/session-1.bin',
            byteLength: rawBytes.length,
            contentDigest: 'sha256:example',
            rawBytes: rawBytes,
          ),
        );

        final bundle = await service.prepareSessionExport(report);

        expect(bundle.metadata.rawArtifactBytesIncluded, isFalse);
        expect(bundle.metadata.parsedDraftSessionFileSummaryIncluded, isTrue);
        final labelIds =
            bundle.metadata.privacyLabels.map((l) => l.id).toList(growable: false);
        expect(labelIds, contains('local_only_no_cloud_upload'));
        expect(labelIds, contains('contains_parsed_draft_session_file_summary'));
        expect(labelIds, contains('review_before_sharing'));
        expect(
          bundle.metadata.privacyLabels
              .where((l) => l.id == 'contains_parsed_draft_session_file_summary')
              .single
              .description
              .toLowerCase(),
          contains('no cloud upload'),
        );

        expect(
          bundle.files.map((f) => f.kind),
          [
            'export_metadata',
            'session_report_summary',
            'parsed_draft_session_file_summary',
          ],
        );

        final parsedFile = File(
          '${bundle.outputDirectoryPath}/parsed_draft_session_file_summary.json',
        );
        expect(await parsedFile.exists(), isTrue);
        final parsedJson =
            jsonDecode(await parsedFile.readAsString()) as Map<String, dynamic>;

        expect(parsedJson['formatVersion'], 'parsed-draft-session-file-summary-v1');
        expect(parsedJson['draft'], isTrue);
        expect(parsedJson['notFinal'], isTrue);
        expect(parsedJson['parsed'], isTrue);
        expect(parsedJson['parseError'], isNull);
        expect(parsedJson['rawByteLength'], rawBytes.length);
        expect(parsedJson['sessionUuid'], '01234567-89ab-cdef-0123-456789abcdef');
        expect(parsedJson['counts']['eventRecordCount'], 1);
        expect(parsedJson['privacy']['localOnly'], isTrue);
        expect(parsedJson['privacy']['cloudUpload'], isFalse);
        expect(parsedJson['privacy']['containsRawArtifactBytes'], isFalse);
        expect(parsedJson['privacy']['containsRawFramePayloads'], isFalse);
        expect(parsedJson['exportMetadata']['parsedDraftSessionFileSummaryIncluded'], isTrue);

        final metadataJson = jsonDecode(
          await File('${bundle.outputDirectoryPath}/export_metadata.json')
              .readAsString(),
        ) as Map<String, dynamic>;
        expect(metadataJson['parsedDraftSessionFileSummaryIncluded'], isTrue);
        expect(metadataJson['rawArtifactBytesIncluded'], isFalse);
      },
    );
  });
}
