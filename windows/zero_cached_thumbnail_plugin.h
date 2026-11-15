#ifndef FLUTTER_PLUGIN_ZERO_CACHED_THUMBNAIL_PLUGIN_H_
#define FLUTTER_PLUGIN_ZERO_CACHED_THUMBNAIL_PLUGIN_H_

#include <flutter/method_channel.h>
#include <flutter/plugin_registrar_windows.h>
#include <flutter/standard_method_codec.h>

#include <memory>

namespace zero_cached_thumbnail {

class ZeroCachedThumbnailPlugin : public flutter::Plugin {
 public:
  static void RegisterWithRegistrar(flutter::PluginRegistrarWindows* registrar);

  ZeroCachedThumbnailPlugin();
  ~ZeroCachedThumbnailPlugin() override;

  ZeroCachedThumbnailPlugin(const ZeroCachedThumbnailPlugin&) = delete;
  ZeroCachedThumbnailPlugin& operator=(const ZeroCachedThumbnailPlugin&) = delete;

 private:
  void HandleMethodCall(
      const flutter::MethodCall<flutter::EncodableValue>& method_call,
      std::unique_ptr<flutter::MethodResult<flutter::EncodableValue>> result);
};

}  // namespace zero_cached_thumbnail

#endif  // FLUTTER_PLUGIN_ZERO_CACHED_THUMBNAIL_PLUGIN_H_
