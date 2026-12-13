# Luh Geeky Tune

Realtime vocal pitch correction and effects by Night Circuit. VST3 on Windows x64; VST3, Audio Unit and a standalone app on macOS 10.13+ (one universal build for Apple Silicon and Intel). 168 presets. Original settings without artist affiliation.

## Download for Mac

Open the [mac-build release](../../releases/tag/mac-build), download `LuhGeekyTune-<version>-macOS.dmg`, open it and run **Install Luh Geeky Tune.pkg**. The installer is not signed with a paid Apple Developer ID, so macOS asks once: see *Read Me First.txt* in the disk image for the Open Anyway step.

## Build

| Platform | Command | Output |
| --- | --- | --- |
| Windows x64 | `Build-Windows.cmd` from an x64 Native Tools prompt | NSIS setup in `build-*/dist` |
| macOS | `Build-macOS.command` (or `LuhGeekyTune/Build-macOS.sh`) | `.dmg` and `.pkg` in `build-mac-*/dist` |

Every push to `main` builds and tests the Mac installer on GitHub Actions (`.github/workflows/macos.yml`) and replaces the `mac-build` release. Developer notes are in [LuhGeekyTune/HANDOFF.md](LuhGeekyTune/HANDOFF.md).

## License

GPLv3, see [LuhGeekyTune/COPYING.txt](LuhGeekyTune/COPYING.txt). Includes JUCE 7.0.12 under its GPLv3 option.
