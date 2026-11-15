# zero_cached_thumbnail

A minimal cross-platform video-thumbnail Flutter plugin. Calls each platform's
built-in media APIs; no third-party native dependencies. On-disk JPEG cache
with LRU eviction. Concurrent callers asking for the same thumbnail share one
decode.

## Why

`video_thumbnail` (the most popular pub.dev option) ships Android + iOS only.
This plugin covers Android, iOS, macOS and Windows with their respective
platform APIs and stays out of the codec business entirely — every supported
platform already has a hardware-accelerated decoder, so we just call it.

## Install

```yaml
dependencies:
  zero_cached_thumbnail: ^0.2.0
```

## Usage

### Bytes (the common case)

```dart
final jpegBytes = await ZeroCachedThumbnail.bytes(
  ThumbnailSource.bytes(videoBytes, cacheKey: messageId),
);
// → Uint8List of a JPEG, ready for Image.memory.
```

### From a local file

```dart
final jpegPath = await ZeroCachedThumbnail.file(
  ThumbnailSource.path('/storage/.../clip.mp4'),
);
// → absolute path to the JPEG on disk.
```

### From a network URL

```dart
final jpegBytes = await ZeroCachedThumbnail.bytes(
  ThumbnailSource.url('https://example.com/clip.mp4'),
);
```

The URL path **downloads the full video file** to a temp location before
decoding. The native platform APIs all want a file path, not a URL. For very
large videos this means the whole file is fetched just to extract one frame.
If you already cache videos in your app (e.g. via `zero_cached_video`), point
the source at the already-cached path instead with `ThumbnailSource.path(...)`
and skip the redundant download.

### Widget

```dart
ZeroCachedThumbnail.widget(
  ThumbnailSource.bytes(videoBytes, cacheKey: id),
  fit: BoxFit.cover,
  placeholder: (ctx) => const ColoredBox(color: Colors.black12),
)
```

Shows the placeholder while decoding, then swaps to `Image.memory` of the
JPEG. Caches across rebuilds.

## API

```dart
class ZeroCachedThumbnail {
  static Future<Uint8List> bytes(
    ThumbnailSource source, {
    int timeMs = 0,
    int maxWidth = 256,
    int maxHeight = 256,
    int quality = 80,
  });

  static Future<String> file(ThumbnailSource source, { /* same params */ });

  static Widget widget(ThumbnailSource source, { /* sizing + builders */ });

  static Future<void> precache(ThumbnailSource source, { /* params */ });

  static Future<void> evict(String cacheKey);
}
```

### `ThumbnailSource`

```dart
ThumbnailSource.path(String filePath, {String? cacheKey})
ThumbnailSource.bytes(Uint8List bytes, {String? cacheKey})
ThumbnailSource.url(String url, {String? cacheKey, Map<String, String>? headers})
```

The `cacheKey` controls the on-disk filename. Supply a stable one (content
digest, message ID, content-addressable hash) whenever you have it — that
avoids hashing the video bytes on every cache miss.

Defaults when `cacheKey` is omitted:
- `.path` → `sha256(absolutePath + lastModified)`. Stable until the file is
  replaced. Fast.
- `.bytes` → `sha256(bytes)`. Correct but slow on large videos. Strongly
  recommend supplying an explicit key.
- `.url` → the URL itself.

## Cache configuration

```dart
ZeroThumbnailCacheManager.instance = ZeroThumbnailCacheManager(
  maxCacheSize: 200 * 1024 * 1024, // 200 MB; default is 100 MB
  cacheDirName: 'zero_cached_thumbnail',
);
```

The cache lives under `getApplicationSupportDirectory()/<cacheDirName>/` with
a JSON index at `index.json`. Writes are atomic (`.tmp` + rename); a `.bak`
copy is kept for corruption recovery. LRU eviction kicks in once the cache
exceeds the budget. Cache survives app restarts.

## Platforms

| Platform | Implementation | Notes |
|---|---|---|
| Android | `MediaMetadataRetriever.getFrameAtTime(OPTION_CLOSEST_SYNC)` | API 1+ |
| iOS | `AVAssetImageGenerator.copyCGImage` | iOS 9+ |
| macOS | Same as iOS | macOS 10.13+ |
| Windows | Media Foundation (`IMFSourceReader`) + WIC | Windows 10+ |
| Web | Not supported | Roadmap: `<video>` + `<canvas>` + `toDataURL`. |
| Linux | Not supported | Roadmap: GStreamer playbin + appsink. |

On unsupported platforms, the call throws `UnsupportedError`. Callers should
catch and fall back to a placeholder.

### Windows codec coverage

The Windows path uses whatever decoders Media Foundation has available, which
depends on the host. The shape of it:

- **Always covered on stock Windows 10/11:** H.264 in `.mp4`/`.m4v`/`.mov`/
  `.mkv`/`.3gp`, plus MPEG-2 (`.ts`/`.m2ts`/`.mpg`), Windows Media (`.wmv`/
  `.asf`), and `.avi` when its inner codec is one of those.
- **Needs the free Web Media Extensions from the Store:** VP8/VP9 in `.webm`.
- **Needs the free AV1 Video Extension from the Store:** AV1.
- **Needs the HEVC Video Extensions ($0.99 in the Store, or the free OEM
  variant preinstalled on many laptops):** H.265 / HEVC. **iPhone videos
  default to HEVC** — if your app accepts iPhone-uploaded media, expect a
  meaningful fraction of Windows users to hit this.
- **Not supported on any current Windows configuration:** Theora/Vorbis
  (`.ogv`), RealMedia, Flash video, ProRes.

On any decoder-missing case the plugin returns
`PlatformException(code: 'CODEC_UNSUPPORTED')`. Treat it the same as any
other thumbnail failure — show your placeholder and move on. You can pair
that with a one-time hint to the user pointing at the relevant Store page if
you want to recover gracefully.

## Concurrent decode dedup

If two callers ask for the same `cacheKey` and a decode is already in flight,
they share the same `Future`. Useful for grid layouts where the same
thumbnail can appear in multiple tiles or re-render during scroll.

## License

MIT
