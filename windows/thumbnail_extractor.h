#ifndef FLUTTER_PLUGIN_ZERO_CACHED_THUMBNAIL_EXTRACTOR_H_
#define FLUTTER_PLUGIN_ZERO_CACHED_THUMBNAIL_EXTRACTOR_H_

#include <cstdint>
#include <string>

namespace zero_cached_thumbnail {

struct ExtractRequest {
  std::string video_path;  // UTF-8.
  std::string dest_path;   // UTF-8.
  int64_t time_ms = 0;
  int max_width = 256;
  int max_height = 256;
  int quality = 80;
};

struct ExtractOutcome {
  bool ok = false;
  std::string error_code;     // Stable error code surfaced to Dart as PlatformException.code.
  std::string error_message;  // Human-readable detail.
};

ExtractOutcome ExtractThumbnail(const ExtractRequest& request);

}  // namespace zero_cached_thumbnail

#endif  // FLUTTER_PLUGIN_ZERO_CACHED_THUMBNAIL_EXTRACTOR_H_
