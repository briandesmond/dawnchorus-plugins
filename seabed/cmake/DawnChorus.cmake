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

# dc_plugin_resources(<target>
#     GEN_PRESETS_SOURCES <files...>     # what tools/gen-presets.cpp links with
#     INCLUDES <dirs...>)
function(dc_plugin_resources target)
  cmake_parse_arguments(DC "" "" "GEN_PRESETS_SOURCES;INCLUDES" ${ARGN})
  set(dir "${CMAKE_CURRENT_SOURCE_DIR}")
  set(seabed "${dir}/../seabed")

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
    COMMENT "Assembling ${target} ui/ui.html")
  # A bundle resource, so CMake copies it into Contents/Resources whenever it
  # changes -- relink or not.
  target_sources(${target} PRIVATE "${dir}/ui/ui.html")
  set_source_files_properties("${dir}/ui/ui.html" PROPERTIES
    MACOSX_PACKAGE_LOCATION Resources)

  # ---- the factory presets ------------------------------------------------
  # Generated from the same table the plugin reports from, so the files and
  # the plugin cannot drift apart. A host tool, built for this machine only.
  add_executable(${target}-gen-presets "${dir}/tools/gen-presets.cpp" ${DC_GEN_PRESETS_SOURCES})
  target_include_directories(${target}-gen-presets PRIVATE ${DC_INCLUDES})
  set_target_properties(${target}-gen-presets PROPERTIES
    OSX_ARCHITECTURES "${CMAKE_HOST_SYSTEM_PROCESSOR}"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/tools")

  set(presets "$<TARGET_BUNDLE_CONTENT_DIR:${target}>/Resources/Presets")
  add_custom_target(${target}-presets ALL
    COMMAND "${CMAKE_COMMAND}" -E rm -rf "${presets}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${presets}"
    COMMAND $<TARGET_FILE:${target}-gen-presets> "${presets}"
    DEPENDS ${target}-gen-presets
    COMMENT "Writing ${target} factory presets into the bundle"
    VERBATIM)
  add_dependencies(${target}-presets ${target})
endfunction()
