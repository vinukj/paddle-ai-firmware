import 'dart:convert';
import 'dart:io';
import 'dart:typed_data';

/// Test helpers for loading draft protocol golden artifacts.
///
/// Artifacts live at repo-root `protocol/golden/`. Tests normally run from
/// `mobile/`, so we resolve `../protocol/golden/...` and also try a few common
/// working directories for portability.
class ProtocolArtifactLoader {
  ProtocolArtifactLoader._();

  static final Directory goldenDir = _resolveGoldenDir();

  static Directory _resolveGoldenDir() {
    const candidates = <String>[
      '../protocol/golden',
      'protocol/golden',
      '../../protocol/golden',
    ];
    for (final path in candidates) {
      final dir = Directory(path);
      if (dir.existsSync()) return dir;
    }
    // Fall back to the most common path; callers will get a clear error.
    return Directory('../protocol/golden');
  }

  static File goldenFile(String name) {
    final file = File('${goldenDir.path}/$name');
    if (!file.existsSync()) {
      throw StateError(
        'Golden artifact not found: ${file.path} (cwd=${Directory.current.path})',
      );
    }
    return file;
  }

  static Uint8List loadBytes(String name) {
    return Uint8List.fromList(goldenFile(name).readAsBytesSync());
  }

  static Map<String, Object?> loadJson(String name) {
    final text = goldenFile(name).readAsStringSync();
    final decoded = jsonDecode(text);
    if (decoded is! Map<String, Object?>) {
      throw StateError('Expected JSON object in $name');
    }
    return decoded;
  }

  static Uint8List loadCandidateEventV0ExampleBin() =>
      loadBytes('candidate-event-v0-example.bin');

  static Map<String, Object?> loadCandidateEventV0ExampleJson() =>
      loadJson('candidate-event-v0-example.json');

  static Uint8List loadSessionHeaderV0ExampleBin() =>
      loadBytes('session-header-v0-example.bin');

  static Map<String, Object?> loadSessionHeaderV0ExampleJson() =>
      loadJson('session-header-v0-example.json');

  static Uint8List loadSessionTrailerV0ExampleBin() =>
      loadBytes('session-trailer-v0-example.bin');

  static Map<String, Object?> loadSessionTrailerV0ExampleJson() =>
      loadJson('session-trailer-v0-example.json');

  static Uint8List loadSessionFileV0ExampleBin() =>
      loadBytes('session-file-v0-example.bin');

  static Map<String, Object?> loadSessionFileV0ExampleJson() =>
      loadJson('session-file-v0-example.json');

  /// Builds a draft session artifact by concatenating header + N candidate
  /// event records + trailer. This is a test convenience for mock end-to-end
  /// sync; the exact session-file layout is DRAFT/NOT FROZEN.
  static Uint8List buildDraftSessionArtifact({
    required Uint8List header,
    required List<Uint8List> eventRecords,
    required Uint8List trailer,
  }) {
    final builder = BytesBuilder(copy: false);
    builder.add(header);
    for (final record in eventRecords) {
      builder.add(record);
    }
    builder.add(trailer);
    return builder.takeBytes();
  }

  /// Splits [bytes] into fixed-size chunks (last chunk may be shorter).
  static List<Uint8List> chunkBytes(Uint8List bytes, {required int chunkSize}) {
    if (chunkSize <= 0) {
      throw ArgumentError.value(chunkSize, 'chunkSize', 'must be > 0');
    }
    final chunks = <Uint8List>[];
    for (var offset = 0; offset < bytes.length; offset += chunkSize) {
      final end = (offset + chunkSize < bytes.length)
          ? offset + chunkSize
          : bytes.length;
      chunks.add(Uint8List.sublistView(bytes, offset, end));
    }
    return chunks;
  }
}
