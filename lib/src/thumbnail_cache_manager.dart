import 'dart:async';
import 'dart:io';

import 'package:path_provider/path_provider.dart';

import 'cache_entry.dart';
import 'cache_store.dart';

/// Configures the on-disk JPEG cache. Single shared instance accessed via
/// [ZeroThumbnailCacheManager.instance]; override for tests or custom budgets
/// by assigning the setter before any thumbnail is requested.
class ZeroThumbnailCacheManager {
  static const int defaultMaxCacheSize = 100 * 1024 * 1024; // 100 MB
  static const int defaultEvictionCheckInterval = 100;

  static ZeroThumbnailCacheManager? _instance;
  static ZeroThumbnailCacheManager get instance =>
      _instance ??= ZeroThumbnailCacheManager();
  static set instance(ZeroThumbnailCacheManager manager) => _instance = manager;

  final int maxCacheSize;
  final String cacheDirName;
  final int _evictionCheckInterval;

  CacheStore? _store;
  String? _cacheDir;
  Completer<void>? _initCompleter;
  int _writeCount = 0;

  ZeroThumbnailCacheManager({
    this.maxCacheSize = defaultMaxCacheSize,
    this.cacheDirName = 'zero_cached_thumbnail',
    int evictionCheckInterval = defaultEvictionCheckInterval,
  }) : _evictionCheckInterval = evictionCheckInterval;

  Future<void> init() async {
    if (_initCompleter != null) return _initCompleter!.future;
    _initCompleter = Completer<void>();

    try {
      final appDir = await getApplicationSupportDirectory();
      _cacheDir = '${appDir.path}${Platform.pathSeparator}$cacheDirName';
      await Directory(_cacheDir!).create(recursive: true);

      _store = CacheStore('$_cacheDir${Platform.pathSeparator}index.json');
      await _store!.init();

      _runEviction();

      _initCompleter!.complete();
    } catch (e, st) {
      _initCompleter!.completeError(e, st);
    }
  }

  /// Look up a cached thumbnail path. Returns null on miss or if the file has
  /// been deleted from disk.
  Future<String?> lookup(String key) async {
    await init();
    final entry = _store!.get(key);
    if (entry == null) return null;
    if (!File(entry.path).existsSync()) {
      _store!.remove(key);
      return null;
    }
    return entry.path;
  }

  /// Reserve an on-disk destination path for a new thumbnail keyed by [key].
  /// The caller writes JPEG bytes there, then calls [recordWrite] with the
  /// final byte size so the index can track LRU and eviction.
  Future<String> destPathFor(String key) async {
    await init();
    return '$_cacheDir${Platform.pathSeparator}$key.jpg';
  }

  Future<void> recordWrite(String key, String path, int size) async {
    await init();
    _store!.put(CacheEntry(key: key, path: path, size: size));

    _writeCount++;
    if (_writeCount % _evictionCheckInterval == 0) {
      _runEviction();
    }
  }

  Future<void> evict(String key) async {
    await init();
    final entry = _store!.get(key);
    if (entry != null) {
      _store!.remove(key);
      try {
        await File(entry.path).delete();
      } catch (_) {}
    }
  }

  Future<void> clear() async {
    await init();
    for (final entry in _store!.entries.values.toList()) {
      try {
        await File(entry.path).delete();
      } catch (_) {}
    }
    _store!.clear();
    await _store!.flush();
  }

  void dispose() {
    _store?.dispose();
  }

  void _runEviction() {
    final evictedPaths = _store!.evictToSize(maxCacheSize);
    for (final path in evictedPaths) {
      try {
        File(path).deleteSync();
      } catch (_) {}
    }
  }
}
