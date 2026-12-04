cmake_minimum_required(VERSION 3.20)

# Set before project(): CMake reads both when it first detects the toolchain.
# 12.0 is the oldest the macOS 27 SDK can build for (11.0 was below its floor).
# Universal, because Intel Macs run up to Tahoe 26 and are still buyers until
# macOS 28 drops Intel software.
set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum macOS")
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Architectures to build")

project(shoal-clap VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Shared with Swell. See ../seabed -- the CLAP SDK and the Euclid/Weyl
# primitives live there because both products need them identically, and a
# fix in one is a fix in both.
set(SEABED "${CMAKE_CURRENT_SOURCE_DIR}/../seabed")
set(CLAP_SDK_PATH "${SEABED}/vendor/clap")

add_library(shoal-clap MODULE
  src/processor.cpp
  src/plugin.cpp
  src/parameters.cpp
  src/presets.cpp
  src/engine.cpp
  src/userprefs.cpp
)

target_include_directories(shoal-clap PRIVATE
  "${CMAKE_CURRENT_SOURCE_DIR}/include"
  "${CLAP_SDK_PATH}/include"
  "${SEABED}/include")

if(APPLE)
  target_sources(shoal-clap PRIVATE src/gui_mac.mm)
  target_link_libraries(shoal-clap PRIVATE
    "-framework Cocoa" "-framework WebKit" "-framework Foundation"
    "-framework QuartzCore")   # CATransaction, used by the resize path
  set_target_properties(shoal-clap PROPERTIES
    BUNDLE TRUE
    BUNDLE_EXTENSION "clap"
    PREFIX "" SUFFIX ".clap"
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/cmake/Info.plist.in"
    MACOSX_BUNDLE_BUNDLE_NAME "Shoal"
    MACOSX_BUNDLE_BUNDLE_VERSION "1.0.0"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "1.0.0")
  target_compile_options(shoal-clap PRIVATE -Wall -Wextra -fvisibility=hidden)

  # The interface and the factory presets, staged into the bundle by the
  # build itself. Signing is done by install.sh and tools/release, on the
  # finished bundle -- see ../seabed/cmake/DawnChorus.cmake for why.
  include("${SEABED}/cmake/DawnChorus.cmake")
  dc_plugin_resources(shoal-clap
    GEN_PRESETS_SOURCES src/presets.cpp src/parameters.cpp
    INCLUDES "${CMAKE_CURRENT_SOURCE_DIR}/include" "${SEABED}/include"
             "${CLAP_SDK_PATH}/include")
endif()
