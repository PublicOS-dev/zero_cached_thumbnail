#include "zero_cached_thumbnail_plugin.h"

#include <flutter/encodable_value.h>
#include <flutter/method_channel.h>
#include <flutter/plugin_registrar_windows.h>
#include <flutter/standard_method_codec.h>

#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <variant>

#include "thumbnail_extractor.h"

namespace zero_cached_thumbnail {

namespace {

// Pulls a string out of an EncodableMap by key, or returns the default.
std::string GetStringArg(const flutter::EncodableMap& args,
                         const char* key,
                         const std::string& fallback = "") {
  auto it = args.find(flutter::EncodableValue(key));
  if (it == args.end()) return fallback;
  if (std::holds_alternative<std::string>(it->second)) {
    return std::get<std::string>(it->second);
  }
  return fallback;
}

// Pulls an int out of an EncodableMap. Accepts either int32 or int64 because
// the Dart standard codec picks whichever fits.
int64_t GetIntArg(const flutter::EncodableMap& args,
                  const char* key,
                  int64_t fallback) {
  auto it = args.find(flutter::EncodableValue(key));
  if (it == args.end()) return fallback;
  if (std::holds_alternative<int32_t>(it->second)) {
    return std::get<int32_t>(it->second);
  }
  if (std::holds_alternative<int64_t>(it->second)) {
    return std::get<int64_t>(it->second);
  }
  return fallback;
}

}  // namespace

// static
void ZeroCachedThumbnailPlugin::RegisterWithRegistrar(
    flutter::PluginRegistrarWindows* registrar) {
  auto channel =
      std::make_unique<flutter::MethodChannel<flutter::EncodableValue>>(
          registrar->messenger(), "zero_cached_thumbnail",
          &flutter::StandardMethodCodec::GetInstance());

  auto plugin = std::make_unique<ZeroCachedThumbnailPlugin>();

  channel->SetMethodCallHandler(
      [plugin_pointer = plugin.get()](const auto& call, auto result) {
        plugin_pointer->HandleMethodCall(call, std::move(result));
      });

  registrar->AddPlugin(std::move(plugin));
}

ZeroCachedThumbnailPlugin::ZeroCachedThumbnailPlugin() = default;
ZeroCachedThumbnailPlugin::~ZeroCachedThumbnailPlugin() = default;

void ZeroCachedThumbnailPlugin::HandleMethodCall(
    const flutter::MethodCall<flutter::EncodableValue>& method_call,
    std::unique_ptr<flutter::MethodResult<flutter::EncodableValue>> result) {
  if (method_call.method_name() != "extractThumbnail") {
    result->NotImplemented();
    return;
  }

  const auto* args =
      std::get_if<flutter::EncodableMap>(method_call.arguments());
  if (args == nullptr) {
    result->Error("BAD_ARGS", "extractThumbnail expects a Map argument.");
    return;
  }

  ExtractRequest request;
  request.video_path = GetStringArg(*args, "videoPath");
  request.dest_path = GetStringArg(*args, "destPath");
  request.time_ms = GetIntArg(*args, "timeMs", 0);
  request.max_width = static_cast<int>(GetIntArg(*args, "maxWidth", 256));
  request.max_height = static_cast<int>(GetIntArg(*args, "maxHeight", 256));
  request.quality = static_cast<int>(GetIntArg(*args, "quality", 80));

  if (request.video_path.empty() || request.dest_path.empty()) {
    result->Error("BAD_ARGS",
                  "videoPath and destPath are required and must be non-empty.");
    return;
  }

  // Decode + scale + JPEG-encode off the platform thread. MF and WIC are both
  // happy from a fresh thread that calls CoInitialize itself.
  auto shared_result =
      std::shared_ptr<flutter::MethodResult<flutter::EncodableValue>>(
          std::move(result));

  std::thread([request, shared_result]() {
    auto outcome = ExtractThumbnail(request);
    if (outcome.ok) {
      shared_result->Success(flutter::EncodableValue());
    } else {
      shared_result->Error(outcome.error_code, outcome.error_message);
    }
  }).detach();
}

}  // namespace zero_cached_thumbnail
