#include "include/zero_cached_thumbnail/zero_cached_thumbnail_plugin_c_api.h"

#include <flutter/plugin_registrar_windows.h>

#include "zero_cached_thumbnail_plugin.h"

void ZeroCachedThumbnailPluginCApiRegisterWithRegistrar(
    FlutterDesktopPluginRegistrarRef registrar) {
  zero_cached_thumbnail::ZeroCachedThumbnailPlugin::RegisterWithRegistrar(
      flutter::PluginRegistrarManager::GetInstance()
          ->GetRegistrar<flutter::PluginRegistrarWindows>(registrar));
}
