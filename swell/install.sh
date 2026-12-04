#!/bin/bash
# Build Swell and install it where the DAW will find it.
#
# Why this script exists rather than "cp the .clap":
# this project lives on ~/Desktop, which is synced by iCloud. The file provider
# re-applies com.apple.quarantine to the freshly built bundle moments after the
# build finishes -- after CMake's own xattr pass has run. A quarantined bundle
# is refused by dlopen ("library load disallowed by system policy"), so the
# plugin never loads and the host silently shows nothing.
#
# ~/Library is not synced, so clearing xattrs there sticks.
set -euo pipefail
cd "$(dirname "$0")"   # so it works when run by path, as Shoal's does

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
DEST="$HOME/Library/Audio/Plug-Ins/CLAP"
NAME="swell-clap.clap"

echo "==> Staging UI"
# ui-preview.html is the single source for the interface; ui/ui.html is the
# wrapped copy that ships. Regenerate every build so an edit to one can never
# ship the other.
python3 "$ROOT/stage-ui.py"

echo "==> Building"
cmake -S "$ROOT" -B "$ROOT/build" -DCMAKE_BUILD_TYPE=Release >/dev/null
cmake --build "$ROOT/build" --config Release

# EVERYTHING IS STAGED AND SIGNED IN build/, THEN COPIED. Never the reverse.
#
# This script used to ditto to the destination, add the UI and the presets
# there, and re-sign in place. codesign called the result valid and dyld
# refused it: "library load disallowed by system policy". Worse, it refused it
# only in a host's hardened plug-in process -- a plain dlopen from the test
# harness loaded it fine, so all 30 checks passed while Bitwig showed the
# plugin's path in its cache with no metadata beside it and listed nothing.
#
# Sign a finished bundle, then move the finished bundle. Shoal's installer
# already worked this way; this is the same discipline.
echo "==> Staging the bundle"

# Copy the UI explicitly rather than trusting the build to have staged it.
# CMake POST_BUILD steps only fire when the target relinks, so a UI-only edit
# can leave a stale ui.html inside build/.
cp "$ROOT/ui/ui.html" "$ROOT/build/$NAME/Contents/Resources/ui.html"

# The factory presets ship inside the bundle, so they travel with the plugin
# and anyone who installs it has them without a second step. Generated from the
# same table the plugin reports from, so the two can never drift apart.
echo "==> Generating factory presets into the bundle"
c++ -std=c++17 -O1 -o "$ROOT/tools/gen-presets" "$ROOT/tools/gen-presets.cpp" \
    "$ROOT/src/presets.cpp" "$ROOT/src/parameters.cpp" \
    -I"$ROOT/include" -I"$ROOT/../seabed/include" \
    -I"$ROOT/../seabed/vendor/clap/include"
mkdir -p "$ROOT/build/$NAME/Contents/Resources/Presets"
"$ROOT/tools/gen-presets" "$ROOT/build/$NAME/Contents/Resources/Presets"

# Nothing is copied to /Library/Audio/Presets, and nothing needs admin rights.
# The factory presets are read from inside the bundle, where they already are;
# Bitwig does crawl inside a .clap package. ~/Library/Audio/Presets/"Swell" is
# declared as the USER location and stays empty until you save something there.

echo "==> Signing the staged bundle"
xattr -cr "$ROOT/build/$NAME"
codesign --force --deep -s - "$ROOT/build/$NAME" 2>&1 | sed 's/^/    /'

echo "==> Installing to $DEST"
mkdir -p "$DEST"
rm -rf "${DEST:?}/${NAME}"
# ditto rather than cp -R: it preserves bundle structure and metadata correctly.
ditto "$ROOT/build/$NAME" "$DEST/$NAME"
# Clearing quarantine is safe; re-signing here is what broke it.
xattr -cr "$DEST/$NAME"

echo "==> Verifying"
codesign --verify --deep "$DEST/$NAME" && echo "    signature OK"
if xattr -p com.apple.quarantine "$DEST/$NAME" >/dev/null 2>&1; then
  echo "    WARNING: still quarantined -- the plugin will not load"
  exit 1
fi
echo "    no quarantine"
# Compare, don't just check for existence: a stale ui.html is still "present",
# and the whole failure mode here is shipping the previous interface.
if cmp -s "$ROOT/ui/ui.html" "$DEST/$NAME/Contents/Resources/ui.html"; then
  echo "    ui.html matches the staged UI"
else
  echo "    ERROR: installed ui.html does not match ui/ui.html"
  exit 1
fi

echo
echo "Done. Rescan plugins in your DAW and look for 'Swell' under Note FX."
echo "Do NOT double-click the .clap in Finder -- it is a plugin, not an app,"
echo "and Finder will show a Gatekeeper dialog that means nothing here."
