# Luh Geeky Tune 1.0.0

Windows x64 VST3 and optional standalone, 12 December 2026. See Quick-Start.txt for recording, key detection, installation and post-limiter routing.

## Product boundary

The user requested a separate product. This fork starts from the completed YeatTune 1.1.0 Windows source. The old early-stage handoff predates that implementation. Keep the new JUCE manufacturer Ngct, code LgTn, identifier audio.nightcircuit.luhgeekytune, product name Luh Geeky Tune and APVTS root LuhGeekyTuneState. Old projects still use YeatTune. There is no automatic import of the other product's states or presets. Windows setup uses NightCircuit.LuhGeekyTune in the uninstall registry, Program Files\LuhGeekyTune and Common Files\VST3\Luh Geeky Tune.vst3. User data goes under Documents\LuhGeekyTune\Presets with the .lgtpreset extension.

## New in this fork

- PitchDetector.cpp compares fractional minima at octave and third-partial relationships before trusting an early YIN dip. Both a relative and an absolute improvement are required. An earlier pitch estimate cannot override a much cleaner match just because it is close.
- Tuner.cpp adds Note grip, a causal dwell time near a scale boundary. Large steps, consistent slides, MIDI overrides and new phrases are handled separately. It adds no host lookahead. The existing Studio stabilizer is a different, lookahead-based control.
- Live.h uses a bounded pitch trend with midpoint validation, the measured period and read position. A linked edge-to-energy detector crossfades short broadband attacks back toward latency-aligned dry audio. VocalEngine.cpp subdivides large Live buffers to reduce control lag, rejects nonfinite Beat samples and publishes the actual input pitch before transpose.
- Tune only taps the corrected lead before vocoder and layers, with a fixed 34-sample delay to match drive. A 12 ms ramp switches paths while the FX keep running. Mix, gain and Safety remain downstream. KeyDetector now clears its old analysis history before a fresh capture.
- The editor has a vector visor mark, retune dial, three tuning sliders, note history, live correction amount, note strip, eight panels, live-only dynamics shortcuts, room view, searchable presets and Hard, Flow and Natural tuning shortcuts. These shortcuts leave the chosen key and mix in place. The browser matches names and categories across factory and custom sounds, including common unaccented spellings.
- Factory data includes 11 new Geeky presets followed by 157 existing ones. Keep this order stable for host program recall. The 93 song entries use the supplied Deezer/SongBPM table. Keys and tempos are estimates. The settings are original interpretations.
- The parameter table contains 89 controls. Keep IDs and normalisation stable. The native host also reports a program selector. Session state includes routing, zoom and tooltips. A/B and edit history are local to an open instance.

## Rebuild

Extract Developer/LuhGeekyTune-Source.zip to a short path. Keep LuhGeekyTune and deps adjacent. Use an x64 Native Tools Command Prompt for Visual Studio 2022 with C++ Build Tools, Windows SDK, CMake 3.22+, Ninja, Python 3.9+ and NSIS 3 Unicode. Set MAKENSIS to the full compiler path if necessary. JUCE 7.0.12 is included. Build-Windows.cmd regenerates the bank, builds, runs CTest and exercises a redirected temporary setup without registry writes. It leaves the distributable in the new build directory under dist.

For individual checks from that root, use the following with NumPy installed for Python signal tests.

~~~bat
python LuhGeekyTune\tools\build_bank.py
cmake -S LuhGeekyTune -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build -j 4
ctest --test-dir build -V
python LuhGeekyTune\tests\tools\matrix.py build
python LuhGeekyTune\tests\tools\check_live.py build
python LuhGeekyTune\tests\tools\regressions.py build
python LuhGeekyTune\installer\build.py build build\dist --sandbox-test
~~~

The Live script optionally takes an earlier render_full.exe as its second argument. The regression script optionally takes an earlier build directory containing render.exe. WinHost.exe accepts an extra path to the old VST3 for side-by-side checks. The standalone is built separately from the installer. Source includes the build and NSIS recipes. Keep the supplied license and dependency notices with the distribution.

## macOS

The same source builds on macOS 10.13 or later as one universal binary (arm64 and x86_64): VST3, Audio Unit (aumf LgTn Ngct, so MIDI target notes work) and the standalone app, which declares microphone use. Bundles share the identifier audio.nightcircuit.luhgeekytune. Platform differences are limited to font choices in Paint.h (Helvetica Neue, Menlo, DIN Alternate, Arial Black), Trash wording, a Documents permission hint, Control-click as reset, and trackpad scrolling, which is measured by distance with one undo step per gesture. Notched wheels behave as on Windows. ytcore is now position independent so the plug-in also links on Linux.

Run Build-macOS.command, or LuhGeekyTune/Build-macOS.sh with --rosetta (Intel slices under Rosetta), --signal-tests (NumPy checks) and --install-test (real install and removal with sudo, CI only). installer/macos/build_macos.py ad-hoc signs the bundles, adds the app icon rendered by Preview, builds component packages (VST3, AU, app, support) with relocation disabled, a product archive with Customize choices and a .dmg with Read Me First.txt. Support files go in /Library/Application Support/LuhGeekyTune, including the uninstaller, which keeps saved presets and unrelated files. Set MACOS_SIGN_APP, MACOS_SIGN_INSTALLER and MACOS_NOTARY_PROFILE to sign with a Developer ID and notarize.

The GitHub workflow runs on macos-15 and publishes the dmg, pkg, checksums, screenshots and logs as the mac-build release. Its install test loads the installed VST3 and AU in WinHost natively and under Rosetta, runs auval -strict for both architectures and pluginval at strictness 10, starts the standalone app, then uninstalls, reinstalls without the app and uninstalls again.

## Verification and scope

The Checks folder in the full handoff contains logs. The native Windows test host scans and opens the effect, processes a synthetic vowel, tests state recall and verifies Live, Studio and dedicated room routes. CTest exercises all 168 sounds, browser search, shortcut hit areas, undo, save and reload, invalid presets, sidechain isolation, MIDI, key links, sample rates, bypass alignment and realtime processing under automation.

| Synthetic test | Result |
| --- | --- |
| Dominant second or third harmonic, 91 to 457 Hz fundamentals | 18/18 median input estimates within 5 cents. The prior build got 0/18 on this deliberately difficult fixture |
| Boundary oscillation | 50 changes at grip 0%, zero at 90%. The separate continuous slide still moved through 11 target changes |
| Consonant attack | Correlation to the unshifted first 8 ms of the noise burst increased from 0.210 to 0.9999 |
| Tune only vs clean lead | Zero peak difference in both modes on the fixture |
| Live hard tuning, A minor | 99.72% of 1,442 evaluated melody frames and 100% of 840 low-register frames within 5 cents of a scale tone |
| Live glide | 89.59% within 5 cents vs 88.45% previously. Median error 0.20 vs 2.78 cents. The looser 10-cent count dipped from 91.37% to 90.74% |
| Live delay | 96 samples at 48 kHz. Thirty impulse checks over six rates and five block sizes |
| Studio delay | 2,218 samples at 48 kHz, Mid, Stabilizer off. Layer paths in Live use the longer analysis |
| Reverb | Dedicated routes reported zero delay. The room decayed after the send and input closed |

The guided pitch tests omit abrupt edges and can miss octave errors. The harmonic fixture checks the raw estimate separately. Scores describe synthetic signals, not a real singer. The graph shows decisions before mix and effects. Hardware round-trip latency, FL Studio sessions, human listening trials, pluginval and other platforms were not tested. No digital signing or system-wide install is included in the test procedure. Large shifts can color vowels, key estimates are ambiguous, and downstream gates can still mute tails. Stop transport for structure changes. Prioritize real dry vocal takes and fast register changes for further listening tests.

