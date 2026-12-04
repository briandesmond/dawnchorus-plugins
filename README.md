# Dawn Chorus plugins

Two CLAP note generators, sold as companions:

- **Swell** (`swell/`): a duophonic note generator. An Anchor voice on Euclidean and clave rhythms, and a Waves voice on classical arpeggio figures, with MTS-ESP tuning.
- **Shoal** (`shoal/`): a Euclidean drum generator. Eight lanes, one note each, on a shared clock.
- **seabed** (`seabed/`): what both share. The CLAP SDK (vendored, see `seabed/VENDOR.md`), the Euclid and Weyl maths, the interface core, the build helper, and the install and release scripts.

## Supported systems

Supported on macOS 26.7 and later, on Apple silicon and Intel. The plugins are built to load on macOS 12 and later, but versions older than 26.7 are not supported.

## Build and install on this Mac

```
swell/install.sh
shoal/install.sh
```

Each script builds a universal Release bundle, signs it ad-hoc, and installs it in `~/Library/Audio/Plug-Ins/CLAP`. Then rescan plugins in your DAW.

To build both plugins at once without installing them:

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

The build assembles `ui/ui.html` and writes the factory presets into each bundle. Do not edit `ui/ui.html` by hand, because the build regenerates it.

## Test

```
swell/tools/run-tests
shoal/tools/run-tests
```

Both test the installed bundle, so run `install.sh` first. CI runs the same checks and clap-validator on every pull request and every push to `main`.

## Release

```
swell/tools/release
shoal/tools/release
```

This signs with Developer ID, notarizes, staples, and writes `dist/<product>-clap.zip`. Before the first release, set up a notary profile once (see the top of `seabed/tools/release`).

Keep the checkout out of iCloud-synced folders such as Desktop and Documents. iCloud adds quarantine flags to new files, and macOS refuses to load a quarantined plugin.
