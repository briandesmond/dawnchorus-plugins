clap SDK — vendored flat, provenance:
  remote: https://github.com/free-audio/clap.git
  commit: a47f6badb49d948fd009998f28309cdab78979c9
  tag:    1.2.10-1-ga47f6ba

clap-wrapper -- vendored flat (tests/ and .github/ left out), provenance:
  remote: https://github.com/free-audio/clap-wrapper.git
  commit: c3a2531a5e66572b4246fc64271e2103d0de37bb
  tag:    v0.18.0
  Builds the VST3 and AUv2 bundles from the same code as the CLAP. Pinned so
  every release builds against a known version; update deliberately.

VST3 SDK -- vendored, trimmed, provenance:
  remote: https://github.com/steinbergmedia/vst3sdk.git (MIT)
  commit: 9fad9770f2ae8542ab1a548a68c1ad1ac690abe0
  tag:    v3.8.0_build_66 (the version clap-wrapper v0.18.0 pins)
  submodules: base 3d2e82f, cmake de6e54e, pluginterfaces 31d6eeb,
              public.sdk a3911a4
  Left out: doc/, tutorials/, vstgui4/, public.sdk/samples/vst/ (sample
  plug-ins) and the usage-guidelines PDF. What stays builds the wrapper and
  the SDK's validator (public.sdk/samples/vst-hosting/validator), which CI runs.
  3.8.1 exists; move when clap-wrapper does.

AudioUnitSDK -- vendored flat, provenance:
  remote: https://github.com/apple/AudioUnitSDK.git (Apache 2.0)
  commit: 53a9a2008aae7fb1b0a9f093dd523b9b12f6c0d9
  tag:    AudioUnitSDK-1.1.0 (the version clap-wrapper v0.18.0 pins)
  1.4.0 exists; move when clap-wrapper does.
