# Dawn Chorus plugins

Two note generators for CLAP, VST3 and Audio Unit hosts, sold as companions:

- **Swell** (`swell/`): a duophonic note generator. An Anchor voice on Euclidean and clave rhythms, and a Waves voice on classical arpeggio figures, with MTS-ESP tuning.
- **Shoal** (`shoal/`): a Euclidean drum generator. Eight lanes, one note each, on a shared clock.
- **seabed** (`seabed/`): what both share. The CLAP, VST3 and Audio Unit SDKs and clap-wrapper (vendored, see `seabed/VENDOR.md`), the Euclid and Weyl maths, the interface core, the build helper, and the install and release scripts.

## Supported systems

Supported on macOS 26.7 and later, on Apple silicon and Intel. The plugins are built to load on macOS 12 and later, but versions older than 26.7 are not supported.

## Build and install on this Mac

```
swell/install.sh
shoal/install.sh
```

Each script builds universal Release bundles in all three formats, signs them ad-hoc, and installs them in `~/Library/Audio/Plug-Ins` (`CLAP/`, `VST3/` and `Components/`). Then rescan plugins in your DAW.

The CLAP is the only implementation. [clap-wrapper](https://github.com/free-audio/clap-wrapper) builds the VST3 and the Audio Unit from the same static library, so state, presets, parameters and the window behave the same in every format. The Audio Units are MIDI processors (type `aumi`, manufacturer `Dwnc`, subtypes `Swel` and `Shol`). Never change these codes after release, because hosts save projects against them.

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

Both test the installed bundle, so run `install.sh` first. CI runs the same checks, clap-validator, the VST3 SDK validator, `auval`, and an unsigned installer dry run on every pull request and every push to `main`.

## Release

```
swell/tools/release
shoal/tools/release
```

This signs every bundle with Developer ID, builds one installer, `dist/<Product>-<version>.pkg`, signs it with Developer ID Installer, notarizes it, and staples it. The installer puts all three formats in `/Library/Audio/Plug-Ins`, and its Customize button lets people leave formats out.

Before the first release, do these steps once (the top of `seabed/tools/release` has the details):

1. Set up a notary profile with `xcrun notarytool store-credentials`.
2. Make sure the keychain has both a Developer ID Application and a Developer ID Installer certificate.

### Versions

Each product has its own version, in `swell/VERSION` and `shoal/VERSION` (semver: major.minor.patch). That file is the only place the version is written. The CLAP descriptor, the VST3 and AU versions, every Info.plist, the installer and the settings menu all read it. 1.0.0 is the first paid release; builds before it are 0.x.

To release a new version:

1. Change the product's `VERSION` file and commit the change.
2. Run the product's `tools/release`.

The release script stops if there are uncommitted changes, or if the tag for that version already marks a different commit. When the installer is notarized, it tags the commit `<product>-v<version>` (for example `swell-v0.9.0`) and pushes the tag. Each bundle's `CFBundleVersion` holds the build number (the commit count), so two builds of one version are different.

Keep the checkout out of iCloud-synced folders such as Desktop and Documents. iCloud adds quarantine flags to new files, and macOS refuses to load a quarantined plugin.
