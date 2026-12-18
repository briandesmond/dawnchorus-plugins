cmake_minimum_required(VERSION 3.21)

# Set before project(): CMake reads both when it first detects the toolchain.
# 12.0 is the oldest the macOS 27 SDK can build for (11.0 was below its floor).
# Universal, because Intel Macs run up to Tahoe 26 and are still buyers until
# macOS 28 drops Intel software.
set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum macOS")
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Architectures to build")

# The version lives in VERSION and nowhere else: the CLAP descriptor, the
# VST3 and AU versions, every Info.plist, the installer and the release tag all
# read it from here. Each product has its own, because they are sold separately.
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" DC_PRODUCT_VERSION LIMIT_COUNT 1)
if(NOT DC_PRODUCT_VERSION MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+$")
  message(FATAL_ERROR "shoal/VERSION must be major.minor.patch, not '${DC_PRODUCT_VERSION}'")
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/VERSION")

project(Shoal VERSION ${DC_PRODUCT_VERSION} LANGUAGES C CXX)

if(APPLE)
  enable_language(OBJCXX)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# The implementation is a static library linked into a bundle per format.
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# Shared with Swell. See ../seabed -- the CLAP SDK and the Euclid/Weyl
# primitives live there because both products need them identically, and a
# fix in one is a fix in both.
set(SEABED "${CMAKE_CURRENT_SOURCE_DIR}/../seabed")
set(CLAP_SDK_PATH "${SEABED}/vendor/clap")
include("${SEABED}/cmake/DawnChorus.cmake")

# ---- the implementation: everything but clap_entry ------------------------
add_library(shoal-impl STATIC
  src/processor.cpp
  src/plugin.cpp
  src/parameters.cpp
  src/presets.cpp
  src/engine.cpp
  src/userprefs.cpp)

# The descriptor's version string, so the plugin reports what the bundle says.
target_compile_definitions(shoal-impl PRIVATE DC_VERSION="${PROJECT_VERSION}")

target_include_directories(shoal-impl PUBLIC
  "${CMAKE_CURRENT_SOURCE_DIR}/include"
  "${CLAP_SDK_PATH}/include"
  "${SEABED}/include")

if(APPLE)
  target_sources(shoal-impl PRIVATE src/gui_mac.mm)
  # ARC, as Swell has always had. Without it every web view this file made was
  # leaked when the window closed, along with its web content process.
  set_source_files_properties(src/gui_mac.mm PROPERTIES COMPILE_FLAGS "-fobjc-arc -Wno-unused-parameter")
  target_link_libraries(shoal-impl PUBLIC
    "-framework Cocoa" "-framework WebKit" "-framework Foundation"
    "-framework QuartzCore")   # CATransaction, used by the resize path
endif()
target_compile_options(shoal-impl PRIVATE -Wall -Wextra -fvisibility=hidden)

# ---- the bundles ------------------------------------------------------------
# Shoal.clap, Shoal.vst3 and Shoal.component, all from shoal-impl. The AU is
# a MIDI processor (aumi) with codes Dwnc/Shol; never change them once shipped.
if(APPLE)
  dc_plugin(shoal
    OUTPUT_NAME "Shoal"
    BUNDLE_ID "llc.dawnchorus.shoal"
    VERSION "${PROJECT_VERSION}"
    IMPL shoal-impl
    ENTRY "${CMAKE_CURRENT_SOURCE_DIR}/src/entry.cpp"
    FORMATS CLAP VST3 AUV2
    AU_SUBTYPE "Shol"
    GEN_PRESETS_SOURCES src/presets.cpp src/parameters.cpp
    INCLUDES "${CMAKE_CURRENT_SOURCE_DIR}/include" "${SEABED}/include"
             "${CLAP_SDK_PATH}/include")
else()
  # Not shipped; built so the code stays portable and Linux CI can test it.
  add_library(shoal_clap MODULE src/entry.cpp)
  target_link_libraries(shoal_clap PRIVATE shoal-impl)
  set_target_properties(shoal_clap PROPERTIES OUTPUT_NAME "Shoal" PREFIX "" SUFFIX ".clap")
endif()
