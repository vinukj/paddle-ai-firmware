import '../analysis/session_report.dart';
import '../domain/entities/raw_sync_artifact.dart';

/// Clear privacy labels for local export/share-prep bundles.
///
/// These labels are metadata only - they do not enforce sharing policy.
/// No cloud upload is performed by this export boundary.
enum ExportPrivacyLabel {
  localOnlyNoCloudUpload(
    id: 'local_only_no_cloud_upload',
    description: 'Local-only export. No cloud upload is performed.',
  ),
  containsSessionMetadata(
    id: 'contains_session_metadata',
    description: 'Contains session metadata and deterministic report summary.',
  ),
  containsRawArtifactMetadata(
    id: 'contains_raw_artifact_metadata',
    description: 'Contains raw sync artifact metadata (path/ref, digest, size).',
  ),
  mayContainRawArtifactBytes(
    id: 'may_contain_raw_artifact_bytes',
    description:
        'May include raw artifact bytes if present locally; review before sharing.',
  ),
  reviewBeforeSharing(
    id: 'review_before_sharing',
    description:
        'Review contents and privacy implications before sharing externally.',
  );

  const ExportPrivacyLabel({required this.id, required this.description});

  final String id;
  final String description;

  Map<String, String> toJson() => <String, String>{
        'id': id,
        'description': description,
      };
}

/// Deterministic metadata describing a prepared local export bundle.
class SessionExportMetadata {
  const SessionExportMetadata({
    required this.formatVersion,
    required this.sessionUuid,
    required this.createdAtIso8601,
    required this.privacyLabels,
    required this.reportIncluded,
    required this.artifactMetadataIncluded,
    required this.rawArtifactBytesIncluded,
    required this.artifactPresent,
    required this.artifactByteLength,
    required this.artifactContentDigest,
  });

  final String formatVersion;
  final String sessionUuid;
  final String createdAtIso8601;
  final List<ExportPrivacyLabel> privacyLabels;
  final bool reportIncluded;
  final bool artifactMetadataIncluded;
  final bool rawArtifactBytesIncluded;
  final bool artifactPresent;
  final int? artifactByteLength;
  final String? artifactContentDigest;

  Map<String, Object?> toJson() => <String, Object?>{
        'formatVersion': formatVersion,
        'sessionUuid': sessionUuid,
        'createdAt': createdAtIso8601,
        'privacyLabels':
            privacyLabels.map((l) => l.toJson()).toList(growable: false),
        'reportIncluded': reportIncluded,
        'artifactMetadataIncluded': artifactMetadataIncluded,
        'rawArtifactBytesIncluded': rawArtifactBytesIncluded,
        'artifactPresent': artifactPresent,
        'artifactByteLength': artifactByteLength,
        'artifactContentDigest': artifactContentDigest,
      };
}

/// A local file created as part of export/share-prep.
class SessionExportFile {
  const SessionExportFile({
    required this.kind,
    required this.path,
    required this.byteLength,
  });

  final String kind;
  final String path;
  final int byteLength;

  Map<String, Object?> toJson() => <String, Object?>{
        'kind': kind,
        'path': path,
        'byteLength': byteLength,
      };
}

/// Result of preparing a local export bundle. No cloud upload.
class SessionExportBundle {
  const SessionExportBundle({
    required this.sessionUuid,
    required this.outputDirectoryPath,
    required this.metadata,
    required this.files,
  });

  final String sessionUuid;
  final String outputDirectoryPath;
  final SessionExportMetadata metadata;
  final List<SessionExportFile> files;

  Map<String, Object?> toJson() => <String, Object?>{
        'sessionUuid': sessionUuid,
        'outputDirectoryPath': outputDirectoryPath,
        'metadata': metadata.toJson(),
        'files': files.map((f) => f.toJson()).toList(growable: false),
      };
}

/// Builds a deterministic export summary map from a [SessionReport].
///
/// The summary contains report/artifact metadata only. It does not include raw
/// artifact bytes. No ML claims are added or validated by export.
Map<String, Object?> buildSessionExportReportSummary(SessionReport report) {
  final session = report.session;
  final RawSyncArtifact? artifact = report.rawSyncArtifact;
  return <String, Object?>{
    'formatVersion': 'session-export-report-summary-v1',
    'session': <String, Object?>{
      'sessionUuid': session.sessionUuid,
      'deviceId': session.deviceId,
      'playerId': session.playerId,
      'setupId': session.setupId,
      'sport': session.sport,
      'startMonoMs': session.startMonoMs,
      'endMonoMs': session.endMonoMs,
      'firmwareVersion': session.firmwareVersion,
      'protocolVersion': session.protocolVersion,
      'schemaVersion': session.schemaVersion,
      'eventCount': session.eventCount,
      'expectedBytes': session.expectedBytes,
      'digest': session.digest,
      'integrityStatus': session.integrityStatus,
      'syncState': session.syncState.name,
    },
    'report': <String, Object?>{
      'candidateEventCount': report.candidateEventCount,
      'crcOkCount': report.crcOkCount,
      'crcFailedCount': report.crcFailedCount,
      'qualityFlaggedEventCount': report.qualityFlaggedEventCount,
      'usableEventCount': report.usableEventCount,
      'crcOkCoverage': report.crcOkCoverage,
      'isPendingValidation': report.isPendingValidation,
      'pendingValidationLabel': report.pendingValidationLabel,
      'qualityCaveats': List<String>.from(report.qualityCaveats),
      'metrics': report.metrics
          .map(
            (m) => <String, Object?>{
              'metricName': m.metricName,
              'value': m.value,
              'unit': m.unit,
              'evidenceClass': m.evidenceClass.name,
              'formulaOrModelVersion': m.formulaOrModelVersion,
              'sampleCount': m.sampleCount,
              'denominator': m.denominator,
              'confidenceOrCoverage': m.confidenceOrCoverage,
            },
          )
          .toList(growable: false),
    },
    'artifact': artifact == null
        ? null
        : <String, Object?>{
            'sessionUuid': artifact.sessionUuid,
            'pathOrBlobRef': artifact.pathOrBlobRef,
            'byteLength': artifact.byteLength,
            'contentDigest': artifact.contentDigest,
            'chunkBitmap': artifact.chunkBitmap,
            'verifiedAt': artifact.verifiedAt?.toIso8601String(),
            'committedAt': artifact.committedAt?.toIso8601String(),
            'rawBytesAvailable': artifact.rawBytes != null,
          },
    'privacy': <String, Object?>{
      'localOnly': true,
      'cloudUpload': false,
      'sharingPrepOnly': true,
      'note': 'Review privacy labels in exportMetadata before sharing externally.',
    },
  };
}
