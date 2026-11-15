import 'dart:typed_data';

/// Where a thumbnail's source video comes from. Pick the variant that matches
/// what you have on hand:
///
/// * [ThumbnailSource.path] — local file path. Cheapest. Used directly by
///   every native decoder.
/// * [ThumbnailSource.bytes] — in-memory bytes. Will be written to a temp file
///   before decoding (native APIs want a path).
/// * [ThumbnailSource.url] — remote video URL. Full file is downloaded to a
///   temp location before decoding; native APIs require local access.
sealed class ThumbnailSource {
  /// Optional caller-provided cache key. When omitted, a default is derived
  /// per variant (see the per-constructor docs).
  String? get explicitKey;

  const ThumbnailSource._();

  factory ThumbnailSource.path(String filePath, {String? cacheKey}) =
      ThumbnailPathSource;

  factory ThumbnailSource.bytes(Uint8List bytes, {String? cacheKey}) =
      ThumbnailBytesSource;

  factory ThumbnailSource.url(
    String url, {
    String? cacheKey,
    Map<String, String>? headers,
  }) = ThumbnailUrlSource;
}

class ThumbnailPathSource extends ThumbnailSource {
  final String filePath;
  @override
  final String? explicitKey;

  const ThumbnailPathSource(this.filePath, {String? cacheKey})
      : explicitKey = cacheKey,
        super._();
}

class ThumbnailBytesSource extends ThumbnailSource {
  final Uint8List bytes;
  @override
  final String? explicitKey;

  const ThumbnailBytesSource(this.bytes, {String? cacheKey})
      : explicitKey = cacheKey,
        super._();
}

class ThumbnailUrlSource extends ThumbnailSource {
  final String url;
  final Map<String, String>? headers;
  @override
  final String? explicitKey;

  const ThumbnailUrlSource(
    this.url, {
    String? cacheKey,
    this.headers,
  })  : explicitKey = cacheKey,
        super._();
}
