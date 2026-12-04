import 'dart:convert';
import 'dart:io';

import '../analysis/session_report.dart';
import 'session_export_models.dart';

/// Draft local export/share-prep boundary.
///
/// Implementations prepare local export artifacts from deterministic report data.
/// No cloud upload. No sharing side effects.
abstract interface class SessionExportService {
  Future<SessionExportBundle> prepareSessionExport(SessionReport report);
}

/// Stub local export service that writes deterministic metadata files.
///
/// Files are written under `[baseDirectory]/session_exports/<sessionUuid>/`.
/// This is intended for tests and local share-prep flows; it performs no cloud
/// upload and does not copy raw artifact bytes. When raw artifact bytes are
/// available locally, it may include a parsed draft/TBD session-file summary JSON
/// with clear privacy/no-cloud labels.
class LocalSessionExportServiceStub implements SessionExportService {
  LocalSessionExportServiceStub({
    required this.baseDirectory,
    DateTime Function()? nowUtc,
    this.formatVersion = 'session-export-v1',
  }) : _nowUtc = nowUtc ?? (() => DateTime.now().toUtc());

  final Directory baseDirectory;
  final DateTime Function() _nowUtc;
  final String formatVersion;

  @override
  Future<SessionExportBundle> prepareSessionExport(SessionReport report) async {
    final sessionUuid = report.session.sessionUuid;
    final outDir = Directory(
      '${baseDirectory.path}/session_exports/$sessionUuid',
    );
    await outDir.create(recursive: true);

    final createdAt = _nowUtc().toIso8601String();
    final artifact = report.rawSyncArtifact;
    final rawBytes = artifact?.rawBytes;
    final parsedDraftSessionFileSummaryIncluded = rawBytes != null;
    final privacyLabels = <ExportPrivacyLabel>[
      ExportPrivacyLabel.localOnlyNoCloudUpload,
      ExportPrivacyLabel.containsSessionMetadata,
      if (artifact != null) ExportPrivacyLabel.containsRawArtifactMetadata,
      if (parsedDraftSessionFileSummaryIncluded)
        ExportPrivacyLabel.containsParsedDraftSessionFileSummary,
      ExportPrivacyLabel.reviewBeforeSharing,
    ];

    final metadata = SessionExportMetadata(
      formatVersion: formatVersion,
      sessionUuid: sessionUuid,
      createdAtIso8601: createdAt,
      privacyLabels: List<ExportPrivacyLabel>.unmodifiable(privacyLabels),
      reportIncluded: true,
      artifactMetadataIncluded: artifact != null,
      rawArtifactBytesIncluded: false,
      parsedDraftSessionFileSummaryIncluded:
          parsedDraftSessionFileSummaryIncluded,
      artifactPresent: artifact != null,
      artifactByteLength: artifact?.byteLength,
      artifactContentDigest: artifact?.contentDigest,
    );

    final summary = buildSessionExportReportSummary(report);
    // Ensure summary reflects the same selected privacy labels and createdAt
    // for deterministic file content when the caller controls nowUtc.
    final summaryWithMetadata = <String, Object?>{
      ...summary,
      'exportMetadata': metadata.toJson(),
    };

    final files = <SessionExportFile>[];
    files.add(
      await _writeJsonFile(
        kind: 'export_metadata',
        file: File('${outDir.path}/export_metadata.json'),
        value: metadata.toJson(),
      ),
    );
    files.add(
      await _writeJsonFile(
        kind: 'session_report_summary',
        file: File('${outDir.path}/session_report_summary.json'),
        value: summaryWithMetadata,
      ),
    );
    if (rawBytes != null) {
      final parsedSummary = buildParsedDraftSessionFileSummary(rawBytes);
      final parsedSummaryWithMetadata = <String, Object?>{
        ...parsedSummary,
        'exportMetadata': metadata.toJson(),
      };
      files.add(
        await _writeJsonFile(
          kind: 'parsed_draft_session_file_summary',
          file: File('${outDir.path}/parsed_draft_session_file_summary.json'),
          value: parsedSummaryWithMetadata,
        ),
      );
    }

    return SessionExportBundle(
      sessionUuid: sessionUuid,
      outputDirectoryPath: outDir.path,
      metadata: metadata,
      files: List<SessionExportFile>.unmodifiable(files),
    );
  }

  Future<SessionExportFile> _writeJsonFile({
    required String kind,
    required File file,
    required Object? value,
  }) async {
    final encoded = const JsonEncoder.withIndent('  ').convert(value);
    await file.writeAsString(encoded, flush: true);
    final byteLength = await file.length();
    return SessionExportFile(
      kind: kind,
      path: file.path,
      byteLength: byteLength,
    );
  }
}
