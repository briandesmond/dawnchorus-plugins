cmake_minimum_required(VERSION 3.21)

# Set before project(): CMake reads both when it first detects the toolchain.
# Without a deployment target the compiler targets the macOS that builds it, so
# a build made on macOS 27 refused to load on 26. 12.0 is the oldest the macOS
# 27 SDK can build for. Universal, because Intel Macs run up to Tahoe 26 and
# are still buyers until macOS 28 drops Intel software.
set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum macOS")
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Architectures to build")

# The version lives in VERSION and nowhere else: the CLAP descriptor, the
# VST3 and AU versions, every Info.plist, the installer and the release tag all
# read it from here. Each product has its own, because they are sold separately.
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" DC_PRODUCT_VERSION LIMIT_COUNT 1)
if(NOT DC_PRODUCT_VERSION MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+$")
  message(FATAL_ERROR "swell/VERSION must be major.minor.patch, not '${DC_PRODUCT_VERSION}'")
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/VERSION")

project(Swell VERSION ${DC_PRODUCT_VERSION} LANGUAGES C CXX)

if(APPLE)
  enable_language(OBJCXX)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# The implementation is a static library linked into a bundle per format.
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

set(SEABED "${CMAKE_CURRENT_SOURCE_DIR}/../seabed")
set(CLAP_SDK_PATH "${SEABED}/vendor/clap")
set(MTS_ESP_SDK_PATH "${CMAKE_CURRENT_SOURCE_DIR}/vendor/mts-esp")
include("${SEABED}/cmake/DawnChorus.cmake")

# ---- the implementation: everything but clap_entry ------------------------
add_library(swell-impl STATIC
  src/plugin.cpp
  src/processor.cpp
  src/parameters.cpp
  src/arpeggiator.cpp
  src/anchor.cpp
  src/movement.cpp
  src/chord_state.cpp
  src/modifiers.cpp
  src/presets.cpp
  # MTS-ESP: the client finds a tuning master at run time, if there is one.
  src/mts_esp_client.cpp
  "${MTS_ESP_SDK_PATH}/Client/libMTSClient.cpp")

# The descriptor's version string, so the plugin reports what the bundle says.
target_compile_definitions(swell-impl PRIVATE DC_VERSION="${PROJECT_VERSION}")

target_include_directories(swell-impl PUBLIC
  "${CMAKE_CURRENT_SOURCE_DIR}/include"
  "${CLAP_SDK_PATH}/include"
  "${SEABED}/include"
  "${MTS_ESP_SDK_PATH}/Client")
target_compile_definitions(swell-impl PUBLIC ENABLE_MTS_ESP=1)

if(APPLE)
  # The editor is a WKWebView loading ui.html from the bundle's Resources.
  target_sources(swell-impl PRIVATE src/gui_mac.mm)
  set_source_files_properties(src/gui_mac.mm PROPERTIES
    COMPILE_FLAGS "-fobjc-arc -Wno-unused-parameter")
  target_link_libraries(swell-impl PUBLIC
    # QuartzCore for CATransaction: the view's frame is set inside one during a
    # resize, so a layer-backed view does not animate its way to each new size.
    "-framework CoreFoundation" "-framework Cocoa" "-framework WebKit"
    "-framework QuartzCore")
endif()

if(MSVC)
  target_compile_options(swell-impl PRIVATE /W4 /WX)
  target_compile_definitions(swell-impl PRIVATE _USE_MATH_DEFINES)
else()
  target_compile_options(swell-impl PRIVATE -Wall -Wextra -fvisibility=hidden)
  # Errors under Clang, which ships. GCC's flow-based warnings (stringop,
  # format-truncation) fire on code Clang accepts, and GCC only builds the
  # unshipped Linux copy.
  if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_options(swell-impl PRIVATE -Werror)
  endif()
endif()
# The vendored client is third-party code; our warning rules are not its rules.
set_source_files_properties("${MTS_ESP_SDK_PATH}/Client/libMTSClient.cpp"
  PROPERTIES COMPILE_OPTIONS "-Wno-error")

# ---- the bundles ------------------------------------------------------------
# Swell.clap, Swell.vst3 and Swell.component, all from swell-impl. The AU is
# a MIDI processor (aumi) with codes Dwnc/Swel; never change them once shipped.
if(APPLE)
  dc_plugin(swell
    OUTPUT_NAME "Swell"
    BUNDLE_ID "llc.dawnchorus.swell"
    VERSION "${PROJECT_VERSION}"
    IMPL swell-impl
    ENTRY "${CMAKE_CURRENT_SOURCE_DIR}/src/entry.cpp"
    FORMATS CLAP VST3 AUV2
    AU_SUBTYPE "Swel"
    GEN_PRESETS_SOURCES src/presets.cpp src/parameters.cpp
    INCLUDES "${CMAKE_CURRENT_SOURCE_DIR}/include" "${SEABED}/include"
             "${CLAP_SDK_PATH}/include")
else()
  # Not shipped; built so the code stays portable and Linux CI can test it.
  add_library(swell_clap MODULE src/entry.cpp)
  target_link_libraries(swell_clap PRIVATE swell-impl)
  set_target_properties(swell_clap PROPERTIES OUTPUT_NAME "Swell" PREFIX "" SUFFIX ".clap")
endif()
