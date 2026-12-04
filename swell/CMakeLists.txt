cmake_minimum_required(VERSION 3.20)

# Set before project(): CMake reads both when it first detects the toolchain.
# Without a deployment target the compiler targets the macOS that builds it, so
# a build made on macOS 27 refused to load on 26. 12.0 is the oldest the macOS
# 27 SDK can build for. Universal, because Intel Macs run up to Tahoe 26 and
# are still buyers until macOS 28 drops Intel software.
set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum macOS")
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Architectures to build")

project(SwellCLAP LANGUAGES CXX)

if(APPLE)
  enable_language(OBJCXX)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# CLAP SDK
set(CLAP_SDK_PATH "${CMAKE_CURRENT_SOURCE_DIR}/../seabed/vendor/clap")
if(NOT EXISTS "${CLAP_SDK_PATH}")
  message(FATAL_ERROR "CLAP SDK not found at ${CLAP_SDK_PATH}. Run: git clone https://github.com/free-audio/clap ${CLAP_SDK_PATH}")
endif()

# MTS-ESP SDK
set(MTS_ESP_SDK_PATH "${CMAKE_CURRENT_SOURCE_DIR}/vendor/mts-esp")
if(NOT EXISTS "${MTS_ESP_SDK_PATH}")
  message(WARNING "MTS-ESP SDK not found at ${MTS_ESP_SDK_PATH}. MTS-ESP integration will be disabled.")
  set(ENABLE_MTS_ESP OFF)
else()
  set(ENABLE_MTS_ESP ON)
endif()

# Plugin definition
add_library(swell-clap MODULE
  src/plugin.cpp
  src/processor.cpp
  src/parameters.cpp
  src/arpeggiator.cpp
  src/anchor.cpp
  src/movement.cpp
  src/chord_state.cpp
  src/modifiers.cpp
  src/presets.cpp
)

target_include_directories(swell-clap PRIVATE
  "${CMAKE_CURRENT_SOURCE_DIR}/include"
  "${CLAP_SDK_PATH}/include"

  ${CMAKE_CURRENT_SOURCE_DIR}/../seabed/include)

if(ENABLE_MTS_ESP)
  target_include_directories(swell-clap PRIVATE
    "${MTS_ESP_SDK_PATH}/Client"
  )
  target_compile_definitions(swell-clap PRIVATE ENABLE_MTS_ESP=1)
  target_sources(swell-clap PRIVATE
    src/mts_esp_client.cpp
    "${MTS_ESP_SDK_PATH}/Client/libMTSClient.cpp"
  )
endif()

# Platform-specific settings
if(WIN32)
  set_target_properties(swell-clap PROPERTIES PREFIX "" SUFFIX ".clap")
  target_compile_definitions(swell-clap PRIVATE _USE_MATH_DEFINES)
elseif(APPLE)
  # macOS CLAP bundles need special handling
  set_target_properties(swell-clap PROPERTIES
    PREFIX ""
    SUFFIX ""
    BUNDLE TRUE
    BUNDLE_EXTENSION "clap"
  )
  # The editor is a WKWebView loading ui.html from the bundle's Resources.
  target_sources(swell-clap PRIVATE src/gui_mac.mm)
  set_source_files_properties(src/gui_mac.mm PROPERTIES
    COMPILE_FLAGS "-fobjc-arc -Wno-unused-parameter")
  target_link_libraries(swell-clap PRIVATE
    # QuartzCore for CATransaction: the view's frame is set inside one during a
    # resize, so a layer-backed view does not animate its way to each new size.
    "-framework CoreFoundation" "-framework Cocoa" "-framework WebKit"
    "-framework QuartzCore")

  # Create the bundle structure
  set_target_properties(swell-clap PROPERTIES MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/cmake/Info.plist.in")
  set_target_properties(swell-clap PROPERTIES MACOSX_BUNDLE_BUNDLE_NAME "Swell")
  set_target_properties(swell-clap PROPERTIES MACOSX_BUNDLE_BUNDLE_VERSION "1.0.0")
  set_target_properties(swell-clap PROPERTIES MACOSX_BUNDLE_SHORT_VERSION_STRING "1.0.0")
else()
  set_target_properties(swell-clap PROPERTIES PREFIX "" SUFFIX ".clap")
endif()

# Compiler flags
if(MSVC)
  target_compile_options(swell-clap PRIVATE /W4 /WX)
else()
  target_compile_options(swell-clap PRIVATE -Wall -Wextra -Werror -fvisibility=hidden)
endif()

# macOS post-build steps
if(APPLE)
  # Strip debug symbols in release
  if(CMAKE_BUILD_TYPE STREQUAL "Release")
    add_custom_command(TARGET swell-clap POST_BUILD
      COMMAND strip -x $<TARGET_BUNDLE_DIR:swell-clap>/Contents/MacOS/swell-clap
      COMMENT "Stripping debug symbols"
    )
  endif()

  # The interface and the factory presets, staged into the bundle by the
  # build itself. Signing is done by install.sh and tools/release, on the
  # finished bundle -- see ../seabed/cmake/DawnChorus.cmake for why.
  include("${CMAKE_CURRENT_SOURCE_DIR}/../seabed/cmake/DawnChorus.cmake")
  dc_plugin_resources(swell-clap
    GEN_PRESETS_SOURCES src/presets.cpp src/parameters.cpp
    INCLUDES "${CMAKE_CURRENT_SOURCE_DIR}/include"
             "${CMAKE_CURRENT_SOURCE_DIR}/../seabed/include"
             "${CLAP_SDK_PATH}/include")
endif()
