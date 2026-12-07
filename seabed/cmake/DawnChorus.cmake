# What a Dawn Chorus plugin bundle needs besides its code, in one place.
#
# This used to be done three times -- in each product's CMakeLists, again in
# install.sh, and again in tools/release -- and each copy had its own bug
# history: a ui.html that went stale because POST_BUILD only runs on a relink,
# presets that shipped in one path and not another. Now the build makes the
# bundle complete, and the scripts only sign and copy it.
#
# Signing is deliberately NOT done here. A signature has to cover everything in
# the bundle, and a POST_BUILD step only runs when the binary relinks, so a
# UI-only or preset-only change left a stale signature. install.sh and
# tools/release sign the finished bundle instead.

find_package(Python3 REQUIRED COMPONENTS Interpreter)

set(DC_SEABED "${CMAKE_CURRENT_LIST_DIR}/.." CACHE INTERNAL "")

# ---- clap-wrapper ----------------------------------------------------------
# The CLAP is the only implementation. clap-wrapper builds the other formats
# from the same static library, so state, presets, parameters and the window
# are one code path everywhere. Vendored and pinned: see ../VENDOR.md.
if(NOT COMMAND make_clapfirst_plugins)
  set(CLAP_SDK_ROOT "${DC_SEABED}/vendor/clap" CACHE PATH "CLAP SDK" FORCE)
  set(VST3_SDK_ROOT "${DC_SEABED}/vendor/vst3sdk" CACHE PATH "VST3 SDK" FORCE)
  set(AUDIOUNIT_SDK_ROOT "${DC_SEABED}/vendor/AudioUnitSDK" CACHE PATH "AudioUnit SDK" FORCE)
  set(CLAP_WRAPPER_DOWNLOAD_DEPENDENCIES OFF CACHE BOOL "" FORCE)
  add_subdirectory("${DC_SEABED}/vendor/clap-wrapper"
                   "${CMAKE_BINARY_DIR}/clap-wrapper" EXCLUDE_FROM_ALL)
endif()

# dc_plugin(<product>
#     OUTPUT_NAME <name>             # "Swell" -> Swell.clap
#     BUNDLE_ID <id>                 # the CLAP id; format suffixes are added
#     VERSION <x.y.z>
#     IMPL <static library target>
#     ENTRY <entry.cpp>
#     FORMATS <CLAP VST3 AUV2 ...>
#     AU_SUBTYPE <4 chars>           # AUv2 only; type aumi, manufacturer Dwnc
#     GEN_PRESETS_SOURCES <files...>
#     INCLUDES <dirs...>)
function(dc_plugin product)
  cmake_parse_arguments(DC "" "OUTPUT_NAME;BUNDLE_ID;VERSION;IMPL;ENTRY;AU_SUBTYPE"
                        "FORMATS;GEN_PRESETS_SOURCES;INCLUDES" ${ARGN})
  # Both products are note effects, so the AU is a MIDI processor (aumi).
  # Codes are fixed once shipped: a host keys saved projects on them.
  set(au_args "")
  if("AUV2" IN_LIST DC_FORMATS)
    if(NOT DC_AU_SUBTYPE)
      message(FATAL_ERROR "dc_plugin(${product}): AUV2 needs AU_SUBTYPE")
    endif()
    set(au_args
      AUV2_MANUFACTURER_NAME "Dawn Chorus"
      AUV2_MANUFACTURER_CODE "Dwnc"
      AUV2_SUBTYPE_CODE "${DC_AU_SUBTYPE}"
      AUV2_INSTRUMENT_TYPE "aumi")
  endif()
  make_clapfirst_plugins(
    TARGET_NAME ${product}
    IMPL_TARGET ${DC_IMPL}
    OUTPUT_NAME "${DC_OUTPUT_NAME}"
    ENTRY_SOURCE "${DC_ENTRY}"
    BUNDLE_IDENTIFIER "${DC_BUNDLE_ID}"
    BUNDLE_VERSION "${DC_VERSION}"
    COPY_AFTER_BUILD FALSE
    ${au_args}
    PLUGIN_FORMATS ${DC_FORMATS})

  # The build number: the commit count, so two builds of one version can be
  # told apart and every build sorts after the one before it (Installer will
  # not replace a bundle with one whose CFBundleVersion is lower). The version
  # people read stays in CFBundleShortVersionString. Worked out when CMake
  # configures; tools/release always reconfigures, so a release is never
  # stamped with a stale count. DC_BUILD_NUMBER overrides it.
  if(NOT DEFINED DC_BUILD_NUMBER)
    execute_process(COMMAND git rev-list --count HEAD
      WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
      OUTPUT_VARIABLE DC_BUILD_NUMBER OUTPUT_STRIP_TRAILING_WHITESPACE
      ERROR_QUIET RESULT_VARIABLE git_failed)
    if(git_failed OR NOT DC_BUILD_NUMBER MATCHES "^[0-9]+$")
      set(DC_BUILD_NUMBER 0)
    endif()
  endif()
  message(STATUS "${DC_OUTPUT_NAME} ${DC_VERSION} (build ${DC_BUILD_NUMBER})")

  set(bundles "")
  foreach(fmt IN LISTS DC_FORMATS)
    string(TOLOWER "${fmt}" f)
    if(TARGET ${product}_${f})
      list(APPEND bundles ${product}_${f})
      set_target_properties(${product}_${f} PROPERTIES
        MACOSX_BUNDLE_COPYRIGHT "Copyright 2026 Dawn Chorus LLC")
      if(CMAKE_BUILD_TYPE STREQUAL "Release")
        add_custom_command(TARGET ${product}_${f} POST_BUILD
          COMMAND strip -x "$<TARGET_FILE:${product}_${f}>"
          COMMENT "Stripping ${product}_${f}")
      endif()
    endif()
  endforeach()
  dc_plugin_resources(${product}
    BUILD_NUMBER ${DC_BUILD_NUMBER}
    BUNDLES ${bundles}
    GEN_PRESETS_SOURCES ${DC_GEN_PRESETS_SOURCES}
    INCLUDES ${DC_INCLUDES})
endfunction()

# dc_plugin_resources(<product>
#     BUILD_NUMBER <n>                   # into every Info.plist's CFBundleVersion
#     BUNDLES <bundle targets...>        # every format's bundle gets the same
#     GEN_PRESETS_SOURCES <files...>     # what tools/gen-presets.cpp links with
#     INCLUDES <dirs...>)
function(dc_plugin_resources product)
  cmake_parse_arguments(DC "" "BUILD_NUMBER" "BUNDLES;GEN_PRESETS_SOURCES;INCLUDES" ${ARGN})
  set(dir "${CMAKE_CURRENT_SOURCE_DIR}")
  set(seabed "${DC_SEABED}")

  # ---- the interface ------------------------------------------------------
  # ui/ui.html is generated from the product's layer and seabed's core. It is
  # still committed, because the audits read it, but the build regenerates it
  # whenever an input changes, so an edit to one can never ship the other.
  add_custom_command(
    OUTPUT "${dir}/ui/ui.html"
    COMMAND "${Python3_EXECUTABLE}" stage-ui.py
    WORKING_DIRECTORY "${dir}"
    DEPENDS "${dir}/stage-ui.py" "${dir}/ui-product.html" "${dir}/ui-product.css"
            "${dir}/ui-product.js" "${seabed}/ui/core.css" "${seabed}/ui/core.js"
            "${seabed}/ui/size.js"
    COMMENT "Assembling ${product} ui/ui.html")
  add_custom_target(${product}-ui DEPENDS "${dir}/ui/ui.html")

  # ---- the factory presets ------------------------------------------------
  # Generated from the same table the plugin reports from, so the files and
  # the plugin cannot drift apart. A host tool, built for this machine only.
  add_executable(${product}-gen-presets "${dir}/tools/gen-presets.cpp" ${DC_GEN_PRESETS_SOURCES})
  target_include_directories(${product}-gen-presets PRIVATE ${DC_INCLUDES})
  set_target_properties(${product}-gen-presets PROPERTIES
    OSX_ARCHITECTURES "${CMAKE_HOST_SYSTEM_PROCESSOR}"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/tools")

  # Into every bundle, after it is built. Custom targets always run, so a
  # UI- or preset-only change always lands; nothing here signs, so nothing
  # here can leave a stale signature behind.
  foreach(b IN LISTS DC_BUNDLES)
    set(res "$<TARGET_BUNDLE_CONTENT_DIR:${b}>/Resources")
    add_custom_target(${b}-resources ALL
      COMMAND "${CMAKE_COMMAND}" -E make_directory "${res}"
      COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${dir}/ui/ui.html" "${res}/ui.html"
      COMMAND "${CMAKE_COMMAND}" -E rm -rf "${res}/Presets"
      COMMAND "${CMAKE_COMMAND}" -E make_directory "${res}/Presets"
      COMMAND $<TARGET_FILE:${product}-gen-presets> "${res}/Presets"
      # clap-wrapper writes the version into CFBundleVersion as well as
      # CFBundleShortVersionString, and the AU's Info.plist is copied in at
      # link time. Stamping here, in a target that always runs, means the
      # build number is right even when a reconfigure did not relink.
      COMMAND plutil -replace CFBundleVersion -string "${DC_BUILD_NUMBER}"
              "$<TARGET_BUNDLE_CONTENT_DIR:${b}>/Info.plist"
      DEPENDS ${product}-gen-presets ${product}-ui
      COMMENT "Interface, factory presets and build ${DC_BUILD_NUMBER} into ${b}"
      VERBATIM)
    add_dependencies(${b}-resources ${b} ${product}-ui)
  endforeach()
endfunction()
