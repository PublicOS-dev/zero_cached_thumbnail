import 'dart:async';
import 'dart:convert';
import 'dart:io';

import 'package:crypto/crypto.dart';
import 'package:flutter/foundation.dart';
import 'package:flutter/services.dart';

import 'thumbnail_cache_manager.dart';
import 'thumbnail_source.dart';

/// Static entry point. See package README for usage.
class ZeroCachedThumbnail {
  static const MethodChannel _channel =
      MethodChannel('zero_cached_thumbnail');

  static final Map<String, Future<String>> _inFlight = {};

  /// Returns the JPEG bytes of a thumbnail for [source].
  ///
  /// Decodes on cache miss; serves from disk on hit. Two concurrent callers
  /// asking for the same `cacheKey` share one decode.
  static Future<Uint8List> bytes(
    ThumbnailSource source, {
    int timeMs = 0,
    int maxWidth = 256,
    int maxHeight = 256,
    int quality = 80,
  }) async {
    final path = await file(
      source,
      timeMs: timeMs,
      maxWidth: maxWidth,
      maxHeight: maxHeight,
      quality: quality,
    );
    return await File(path).readAsBytes();
  }

  /// Returns the on-disk path of the JPEG thumbnail for [source].
  static Future<String> file(
    ThumbnailSource source, {
    int timeMs = 0,
    int maxWidth = 256,
    int maxHeight = 256,
    int quality = 80,
  }) {
    if (kIsWeb) {
      throw UnsupportedError(
        'zero_cached_thumbnail does not support web yet.',
      );
    }
    if (!Platform.isAndroid &&
        !Platform.isIOS &&
        !Platform.isMacOS &&
        !Platform.isWindows) {
      throw UnsupportedError(
        'zero_cached_thumbnail does not support ${Platform.operatingSystem}. '
        'Supported platforms: Android, iOS, macOS, Windows.',
      );
    }

    return _resolveAndExtract(
      source: source,
      timeMs: timeMs,
      maxWidth: maxWidth,
      maxHeight: maxHeight,
      quality: quality,
    );
  }

  /// Warm the cache for [source] without consuming the bytes. No-op if the
  /// thumbnail is already cached.
  static Future<void> precache(
    ThumbnailSource source, {
    int timeMs = 0,
    int maxWidth = 256,
    int maxHeight = 256,
    int quality = 80,
  }) async {
    await file(
      source,
      timeMs: timeMs,
      maxWidth: maxWidth,
      maxHeight: maxHeight,
      quality: quality,
    );
  }

  /// Drop a single cached thumbnail by its key.
  static Future<void> evict(String cacheKey) {
    return ZeroThumbnailCacheManager.instance.evict(cacheKey);
  }

  /// Drop every cached thumbnail.
  static Future<void> clear() {
    return ZeroThumbnailCacheManager.instance.clear();
  }

  static Future<String> _resolveAndExtract({
    required ThumbnailSource source,
    required int timeMs,
    required int maxWidth,
    required int maxHeight,
    required int quality,
  }) async {
    final cacheKey = await _cacheKeyFor(source);

    final cached = await ZeroThumbnailCacheManager.instance.lookup(cacheKey);
    if (cached != null) return cached;

    if (_inFlight.containsKey(cacheKey)) {
      return _inFlight[cacheKey]!;
    }

    final completer = Completer<String>();
    _inFlight[cacheKey] = completer.future;

    _extract(
      source: source,
      cacheKey: cacheKey,
      timeMs: timeMs,
      maxWidth: maxWidth,
      maxHeight: maxHeight,
      quality: quality,
    ).then(
      (path) {
        _inFlight.remove(cacheKey);
        completer.complete(path);
      },
      onError: (Object e, StackTrace st) {
        _inFlight.remove(cacheKey);
        completer.completeError(e, st);
      },
    );

    return completer.future;
  }

  static Future<String> _extract({
    required ThumbnailSource source,
    required String cacheKey,
    required int timeMs,
    required int maxWidth,
    required int maxHeight,
    required int quality,
  }) async {
    final videoPath = await _materializeAsLocalFile(source);
    final destPath =
        await ZeroThumbnailCacheManager.instance.destPathFor(cacheKey);

    try {
      await _channel.invokeMethod<void>('extractThumbnail', {
        'videoPath': videoPath.path,
        'destPath': destPath,
        'timeMs': timeMs,
        'maxWidth': maxWidth,
        'maxHeight': maxHeight,
        'quality': quality,
      });
    } finally {
      if (videoPath.deleteWhenDone) {
        try {
          await File(videoPath.path).delete();
        } catch (_) {}
      }
    }

    final size = await File(destPath).length();
    await ZeroThumbnailCacheManager.instance
        .recordWrite(cacheKey, destPath, size);
    return destPath;
  }

  static Future<_LocalVideo> _materializeAsLocalFile(
    ThumbnailSource source,
  ) async {
    switch (source) {
      case ThumbnailPathSource(:final filePath):
        return _LocalVideo(path: filePath, deleteWhenDone: false);

      case ThumbnailBytesSource(:final bytes):
        final tmp = await _writeTempFile(bytes, extension: '.bin');
        return _LocalVideo(path: tmp, deleteWhenDone: true);

      case ThumbnailUrlSource(:final url, :final headers):
        final downloaded = await _downloadToTemp(url, headers: headers);
        return _LocalVideo(path: downloaded, deleteWhenDone: true);
    }
  }

  static Future<String> _writeTempFile(
    Uint8List bytes, {
    required String extension,
  }) async {
    final dir = Directory.systemTemp.createTempSync('zct_');
    final path = '${dir.path}${Platform.pathSeparator}src$extension';
    await File(path).writeAsBytes(bytes, flush: true);
    return path;
  }

  static Future<String> _downloadToTemp(
    String url, {
    Map<String, String>? headers,
  }) async {
    final client = HttpClient();
    try {
      final request = await client.getUrl(Uri.parse(url));
      headers?.forEach((k, v) => request.headers.set(k, v));
      final response = await request.close();
      if (response.statusCode != HttpStatus.ok) {
        await response.drain<void>();
        throw HttpException('HTTP ${response.statusCode} for $url');
      }

      final dir = Directory.systemTemp.createTempSync('zct_');
      final path = '${dir.path}${Platform.pathSeparator}src';
      final sink = File(path).openWrite();
      try {
        await response.pipe(sink);
      } catch (e) {
        await sink.close();
        rethrow;
      }
      return path;
    } finally {
      client.close(force: true);
    }
  }

  static Future<String> _cacheKeyFor(ThumbnailSource source) async {
    if (source.explicitKey != null) return _sanitizeKey(source.explicitKey!);

    switch (source) {
      case ThumbnailPathSource(:final filePath):
        final stat = await FileStat.stat(filePath);
        final raw = '$filePath|${stat.modified.millisecondsSinceEpoch}';
        return _sanitizeKey(_sha256OfString(raw));

      case ThumbnailBytesSource(:final bytes):
        return _sanitizeKey(sha256.convert(bytes).toString());

      case ThumbnailUrlSource(:final url):
        return _sanitizeKey(_sha256OfString(url));
    }
  }

  static String _sha256OfString(String input) =>
      sha256.convert(utf8.encode(input)).toString();

  /// Strip filesystem-hostile characters so a key can be used as a filename.
  static String _sanitizeKey(String key) {
    return key.replaceAll(RegExp(r'[^A-Za-z0-9_-]'), '_');
  }
}

class _LocalVideo {
  final String path;
  final bool deleteWhenDone;
  const _LocalVideo({required this.path, required this.deleteWhenDone});
}
