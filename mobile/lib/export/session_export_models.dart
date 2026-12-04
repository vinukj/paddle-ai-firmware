import 'dart:typed_data';

import '../analysis/session_report.dart';
import '../domain/entities/raw_sync_artifact.dart';
import '../protocol/session_file_v0.dart';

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
  containsParsedDraftSessionFileSummary(
    id: 'contains_parsed_draft_session_file_summary',
    description:
        'Contains parsed draft/TBD session-file summary derived from local raw artifact bytes. No raw bytes included. No cloud upload.',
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
    required this.parsedDraftSessionFileSummaryIncluded,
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
  final bool parsedDraftSessionFileSummaryIncluded;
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
        'parsedDraftSessionFileSummaryIncluded':
            parsedDraftSessionFileSummaryIncluded,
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

String _formatDraftSessionUuidBytes(List<int> bytes) {
  if (bytes.length != 16) {
    return bytes.map((b) => b.toRadixString(16).padLeft(2, '0')).join();
  }
  String hex(int i) => bytes[i].toRadixString(16).padLeft(2, '0');
  final part1 = List<int>.generate(4, (i) => i).map(hex).join();
  final part2 = List<int>.generate(2, (i) => i + 4).map(hex).join();
  final part3 = List<int>.generate(2, (i) => i + 6).map(hex).join();
  final part4 = List<int>.generate(2, (i) => i + 8).map(hex).join();
  final part5 = List<int>.generate(6, (i) => i + 10).map(hex).join();
  return '$part1-$part2-$part3-$part4-$part5';
}

/// Builds a deterministic parsed draft session-file summary from raw artifact bytes.
///
/// DRAFT/TBD/NOT FINAL. Parsing uses [SessionFileV0Draft]. This summary includes
/// structural metadata and placeholder-CRC validity only; it does not include raw
/// artifact bytes or raw frame payloads. No cloud upload.
Map<String, Object?> buildParsedDraftSessionFileSummary(
  Uint8List rawBytes, {
  bool verifyCrc16Placeholder = false,
}) {
  SessionFileV0Draft? parsed;
  String? parseError;
  try {
    parsed = SessionFileV0Draft.parse(
      rawBytes,
      verifyCrc16Placeholder: verifyCrc16Placeholder,
    );
  } catch (e) {
    parseError = '$e';
  }

  final header = parsed?.header;
  final trailer = parsed?.trailer;
  final frames = parsed?.frames ?? const <SessionFileV0DraftFrame>[];
  final framePayloadCrcValidFlags =
      frames.map((f) => f.payloadCrc16PlaceholderValid).toList(growable: false);
  final allFramePayloadCrcValid = framePayloadCrcValidFlags.isEmpty
      ? null
      : framePayloadCrcValidFlags.every((v) => v);

  final frameTypeCounts = <String, int>{};
  for (final frame in frames) {
    frameTypeCounts.update(frame.typeName, (v) => v + 1, ifAbsent: () => 1);
  }
  final sortedFrameTypeCounts = <String, int>{
    for (final key in frameTypeCounts.keys.toList()..sort())
      key: frameTypeCounts[key]!,
  };

  final sessionUuidBytes = header?.deviceSessionUuid ?? trailer?.deviceSessionUuid;
  final sessionUuid =
      sessionUuidBytes == null ? null : _formatDraftSessionUuidBytes(sessionUuidBytes);

  return <String, Object?>{
    'formatVersion': 'parsed-draft-session-file-summary-v1',
    'draft': true,
    'notFinal': true,
    'parser': 'SessionFileV0Draft',
    'rawByteLength': rawBytes.length,
    'parseError': parseError,
    'parsed': parsed != null,
    'sessionUuid': sessionUuid,
    'header': header == null
        ? null
        : <String, Object?>{
            'headerVersion': header.headerVersion,
            'schemaVersion': header.schemaVersion,
            'protocolVersion': header.protocolVersion,
            'firmwareVersion': header.firmwareVersion,
            'featureAlgoVersion': header.featureAlgoVersion,
            'sensorProfileId': header.sensorProfileId,
            'imuOdrHz': header.imuOdrHz,
            'axisMapId': header.axisMapId,
            'calibrationId': header.calibrationId,
            'sportSelected': header.sportSelected,
            'sessionStartUnixMs': header.sessionStartUnixMs,
            'eventCount': header.eventCount,
            'recordSizeBytes': header.recordSizeBytes,
            'sessionStatus': header.sessionStatus,
            'crc16PlaceholderValid': header.crc16PlaceholderValid,
          },
    'trailer': trailer == null
        ? null
        : <String, Object?>{
            'trailerVersion': trailer.trailerVersion,
            'schemaVersion': trailer.schemaVersion,
            'sessionStatus': trailer.sessionStatus,
            'finalEventCount': trailer.finalEventCount,
            'firstEventSeq': trailer.firstEventSeq,
            'lastEventSeq': trailer.lastEventSeq,
            'sessionBytes': trailer.sessionBytes,
            'checkpointIndex': trailer.checkpointIndex,
            'checkpointOffset': trailer.checkpointOffset,
            'flags': trailer.flags,
            'crc16PlaceholderValid': trailer.crc16PlaceholderValid,
          },
    'counts': <String, Object?>{
      'frameCount': frames.length,
      'eventRecordCount': parsed?.events.length ?? 0,
      'checkpointCount': parsed?.checkpoints.length ?? 0,
      'frameTypeCounts': sortedFrameTypeCounts,
    },
    'crcPlaceholder': <String, Object?>{
      'verifyCrc16Placeholder': verifyCrc16Placeholder,
      'allFramePayloadCrcValid': allFramePayloadCrcValid,
      'framePayloadCrcValidFlags': framePayloadCrcValidFlags,
    },
    'privacy': <String, Object?>{
      'localOnly': true,
      'cloudUpload': false,
      'sharingPrepOnly': true,
      'containsRawArtifactBytes': false,
      'containsRawFramePayloads': false,
      'note':
          'Parsed draft session-file summary only. Review privacy labels before sharing externally. No cloud upload.',
    },
  };
}
