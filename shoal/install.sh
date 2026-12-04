#!/bin/bash
# Build Shoal and install it where a host will find it.
set -e
cd "$(dirname "$0")"

# The page is generated from the fragment. Skipping this stages a page one
# edit behind.
python3 stage-ui.py

cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j8

BUNDLE=build/shoal-clap.clap

# Stage the page HERE rather than trusting CMake's POST_BUILD.
#
# ui.html is declared a source of the target, but a HEADER_FILE_ONLY source
# does not reliably force a relink -- so when only the page changed, CMake
# reported "Built target" without running a single POST_BUILD step and the
# bundle kept a stale ui.html. That is invisible: the plugin loads, the binary
# is new, and none of the interface changes are there.
cp ui/ui.html "$BUNDLE/Contents/Resources/ui.html"

# The factory presets, generated from the same table the provider reports.
# They live INSIDE the bundle; Bitwig crawls a .clap package, and nothing
# goes to /Library/Audio/Presets (see Swell's install.sh for the history).
c++ -std=c++17 -O1 -o tools/gen-presets tools/gen-presets.cpp src/presets.cpp src/parameters.cpp \
    -Iinclude -I../seabed/include -I../seabed/vendor/clap/include
mkdir -p "$BUNDLE/Contents/Resources/Presets"
rm -f "$BUNDLE/Contents/Resources/Presets"/*.shoal
tools/gen-presets "$BUNDLE/Contents/Resources/Presets"

# Re-sign the BUILD bundle after changing its contents. Signing here is fine
# and necessary; what is not fine is re-signing the INSTALLED copy, which
# produces a signature codesign calls valid while dyld refuses it with
# "library load disallowed by system policy".
xattr -cr "$BUNDLE"
codesign --force --deep -s - "$BUNDLE" 2>/dev/null

DEST=~/Library/Audio/Plug-Ins/CLAP/shoal-clap.clap
rm -rf "$DEST"
ditto "$BUNDLE" "$DEST"
xattr -cr "$DEST"

# Verify rather than assume. A stale page inside a fresh bundle is invisible
# until you are staring at the running plugin wondering why nothing changed.
if ! diff -q ui/ui.html "$DEST/Contents/Resources/ui.html" >/dev/null; then
  echo "ERROR: installed ui.html does not match ui/ui.html" >&2
  exit 1
fi

echo "Installed: $DEST"
