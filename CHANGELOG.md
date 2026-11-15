# Changelog

## 0.2.0

- **Windows support.** Native pipeline: Media Foundation (`IMFSourceReader`
  for demux + decode + seek) plus WIC (`IWICBitmapScaler` for downscale and
  `IWICBitmapEncoder` for JPEG). Honors source rotation
  (`MF_MT_VIDEO_ROTATION` → `IWICBitmapFlipRotator`) so portrait clips
  thumbnail right-side up, matching the iOS/macOS behavior.
- Codec coverage is whatever Media Foundation supports on the host: H.264 in
  MP4/MOV/MKV/AVI is always covered on stock Windows 10/11; HEVC needs the
  Microsoft HEVC Video Extensions; AV1 and VP9/WebM need the free AV1 and
  Web Media Extensions from the Store. On codec-missing the call returns a
  `PlatformException(code: 'CODEC_UNSUPPORTED')` so callers can keep their
  placeholder fallback.
- Web and Linux remain on the roadmap.

## 0.1.0

- Initial release.
- `ZeroCachedThumbnail.bytes(source, ...)` and `.file(source, ...)` API.
- `ThumbnailSource` sealed type with `.path`, `.bytes`, `.url` variants.
- `ZeroCachedThumbnail.widget(source, ...)` convenience widget.
- On-disk JPEG cache keyed by content digest (or caller-provided key). LRU
  eviction, atomic JSON index with backup recovery, debounced flush.
- Concurrent decode dedup: parallel callers asking for the same key share
  one in-flight decode.
- Native implementations:
  - Android: `MediaMetadataRetriever`.
  - iOS / macOS: `AVAssetImageGenerator`.
- Web, Windows, and Linux are not supported in this release. Callers receive
  an `UnsupportedError` and can fall back to a placeholder.
