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

  # ui.html is declared a SOURCE of the target, not merely something a
  # POST_BUILD copies. Without this the target is "up to date" whenever only
  # the page changed, CMake skips every POST_BUILD step, and the build bundle
  # keeps a stale ui.html that install.sh then faithfully copies -- which looks
  # exactly like "the fixes did not land" and wastes a round trip to find.
  set(SHOAL_UI "${CMAKE_CURRENT_SOURCE_DIR}/ui/ui.html")
  target_sources(shoal-clap PRIVATE "${SHOAL_UI}")
  set_source_files_properties("${SHOAL_UI}" PROPERTIES HEADER_FILE_ONLY TRUE)

  # Stage the UI before signing, so the signature covers it. Signing a bundle
  # and then adding files invalidates it -- the mistake Swell's comment records.
  add_custom_command(TARGET shoal-clap POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory
            $<TARGET_BUNDLE_DIR:shoal-clap>/Contents/Resources
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/ui/ui.html"
            $<TARGET_BUNDLE_DIR:shoal-clap>/Contents/Resources/ui.html
    COMMENT "Staging ui.html into the bundle")

  add_custom_command(TARGET shoal-clap POST_BUILD
    COMMAND xattr -cr $<TARGET_BUNDLE_DIR:shoal-clap> || true
    COMMAND codesign --force --deep -s - $<TARGET_BUNDLE_DIR:shoal-clap>
    COMMENT "Ad-hoc signing for local use")
endif()
