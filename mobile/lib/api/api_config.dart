/// Configuration for the Paddle backend API.
///
/// The base URL is configurable so the same mobile build can target local dev,
/// staging, or production backends without code changes.
class PaddleApiConfig {
  const PaddleApiConfig({
    required this.baseUrl,
    this.apiKey,
    this.timeout = const Duration(seconds: 15),
    this.userAgent = 'paddle-mobile/0.1.0',
  });

  /// Base URL of the backend, e.g. `https://api.example.com` or
  /// `http://10.0.2.2:8080` for Android emulator local dev.
  final String baseUrl;

  /// Optional bearer/API key sent as `Authorization: Bearer <apiKey>`.
  final String? apiKey;

  /// HTTP request timeout.
  final Duration timeout;

  /// User-Agent header value.
  final String userAgent;

  /// Resolves [path] (e.g. `/api/v1/session-summaries`) against [baseUrl].
  Uri resolve(String path) {
    final normalizedBase = baseUrl.endsWith('/')
        ? baseUrl.substring(0, baseUrl.length - 1)
        : baseUrl;
    final normalizedPath = path.startsWith('/') ? path : '/$path';
    return Uri.parse('$normalizedBase$normalizedPath');
  }

  Map<String, String> headers() {
    final h = <String, String>{
      'Content-Type': 'application/json',
      'Accept': 'application/json',
      'User-Agent': userAgent,
    };
    final key = apiKey;
    if (key != null && key.isNotEmpty) {
      h['Authorization'] = 'Bearer $key';
    }
    return h;
  }

  PaddleApiConfig copyWith({
    String? baseUrl,
    String? apiKey,
    Duration? timeout,
    String? userAgent,
  }) {
    return PaddleApiConfig(
      baseUrl: baseUrl ?? this.baseUrl,
      apiKey: apiKey ?? this.apiKey,
      timeout: timeout ?? this.timeout,
      userAgent: userAgent ?? this.userAgent,
    );
  }
}
