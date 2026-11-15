cmake_minimum_required(VERSION 3.14)
set(PROJECT_NAME "zero_cached_thumbnail")
project(${PROJECT_NAME} LANGUAGES CXX)

set(PLUGIN_NAME "${PROJECT_NAME}_plugin")

list(APPEND PLUGIN_SOURCES
  "zero_cached_thumbnail_plugin.cpp"
  "zero_cached_thumbnail_plugin.h"
  "thumbnail_extractor.cpp"
  "thumbnail_extractor.h"
)

add_library(${PLUGIN_NAME} SHARED
  "include/zero_cached_thumbnail/zero_cached_thumbnail_plugin_c_api.h"
  "zero_cached_thumbnail_plugin_c_api.cpp"
  ${PLUGIN_SOURCES}
)

apply_standard_settings(${PLUGIN_NAME})

set_target_properties(${PLUGIN_NAME} PROPERTIES
  CXX_VISIBILITY_PRESET hidden)

target_compile_definitions(${PLUGIN_NAME} PRIVATE FLUTTER_PLUGIN_IMPL)
target_compile_features(${PLUGIN_NAME} PRIVATE cxx_std_17)

target_include_directories(${PLUGIN_NAME} INTERFACE
  "${CMAKE_CURRENT_SOURCE_DIR}/include")

target_link_libraries(${PLUGIN_NAME} PRIVATE flutter flutter_wrapper_plugin)

# Media Foundation + WIC + Shell helpers.
target_link_libraries(${PLUGIN_NAME} PRIVATE
  mf
  mfplat
  mfreadwrite
  mfuuid
  windowscodecs
  shlwapi
  propsys)

set(zero_cached_thumbnail_bundled_libraries
  ""
  PARENT_SCOPE
)
