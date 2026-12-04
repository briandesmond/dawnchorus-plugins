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

  # Track ui.html as a real source so editing it marks the target dirty.
  # Without this the POST_BUILD staging below never runs on a UI-only change
  # (POST_BUILD fires only when the target actually relinks) and the bundle
  # silently keeps the previous UI.
  set(SWELL_UI "${CMAKE_CURRENT_SOURCE_DIR}/ui/ui.html")
  target_sources(swell-clap PRIVATE "${SWELL_UI}")
  set_source_files_properties("${SWELL_UI}" PROPERTIES HEADER_FILE_ONLY TRUE)

  # Stage the UI into Contents/Resources before signing, so the signature
  # covers it. Signing a bundle and then adding files invalidates it.
  add_custom_command(TARGET swell-clap POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory
            $<TARGET_BUNDLE_DIR:swell-clap>/Contents/Resources
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/ui/ui.html"
            $<TARGET_BUNDLE_DIR:swell-clap>/Contents/Resources/ui.html
    COMMENT "Staging ui.html into the bundle"
  )

  # The factory presets, staged the same way and for the same reason. They used
  # to exist ONLY inside a built bundle -- nothing in the source tree, nothing
  # in CMake -- so a clean checkout produced a plugin with no presets at all and
  # the only copies lived in dist/, beside a binary that could be any age. They
  # are source now, in src_presets/, and the build puts them in.
  add_custom_command(TARGET swell-clap POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_CURRENT_SOURCE_DIR}/src_presets"
            $<TARGET_BUNDLE_DIR:swell-clap>/Contents/Resources/Presets
    COMMENT "Staging the factory presets into the bundle"
  )

  # Ad-hoc sign for local use.
  #
  # Deliberately NOT --options=runtime and NOT the Apple Development cert:
  # a hardened-runtime bundle signed with a Development identity is refused by
  # dlopen ("library load disallowed by system policy"), so no host can load it.
  # Ad-hoc is the correct signature for a locally-built plugin.
  # For distribution to other machines, re-sign with a "Developer ID
  # Application" certificate and notarize.
  set(SWELL_CODESIGN_IDENTITY "-" CACHE STRING "codesign identity for the plugin bundle")

  add_custom_command(TARGET swell-clap POST_BUILD
    COMMAND xattr -cr $<TARGET_BUNDLE_DIR:swell-clap> || true
    COMMAND codesign --force --deep -s "${SWELL_CODESIGN_IDENTITY}" $<TARGET_BUNDLE_DIR:swell-clap>
    COMMENT "Clearing xattrs and ad-hoc signing bundle"
  )
endif()
