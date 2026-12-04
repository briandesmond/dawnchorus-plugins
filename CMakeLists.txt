# Dawn Chorus: Swell and Shoal, built together.
#
# Each product still builds on its own (cmake -S swell -B swell/build), which
# is what install.sh and tools/release do. This top level exists so CI and a
# full local build need one command:
#   cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build
cmake_minimum_required(VERSION 3.21)

# Before project(), and repeated here because the products set them before
# THEIR project() calls, which run after the toolchain is already chosen.
set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum macOS")
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Architectures to build")

project(DawnChorus LANGUAGES C CXX)

add_subdirectory(swell)
add_subdirectory(shoal)
