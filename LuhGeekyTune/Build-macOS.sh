#!/bin/bash
# macOS counterpart of Build.cmd: regenerates the bank, builds the universal (Apple Silicon
# + Intel) VST3, Audio Unit and standalone app, runs CTest and builds the installer into
# <build>/dist. Needs Xcode or its command line tools, CMake 3.22+ and Python 3.9+.
# Ninja is used when installed.
#
#   --signal-tests   also run the NumPy signal checks (matrix, Live, regressions)
#   --rosetta        also run the engine and plug-in tests as Intel code under Rosetta
#   --install-test   install, check and uninstall the package on this Mac (sudo, CI only)
#   BUILD_DIR=path   build directory (default: a new build-mac-* folder)
set -euo pipefail
cd "$(dirname "$0")/.."
for tool in xcrun cmake python3; do
    command -v "$tool" >/dev/null || { echo "$tool is required."; exit 1; }
done
xcrun --find clang++ >/dev/null || { echo "Install Xcode or run: xcode-select --install"; exit 1; }
signal=0; rosetta=0; install=()
for arg in "$@"; do
    case "$arg" in
        --signal-tests) signal=1 ;;
        --rosetta) rosetta=1 ;;
        --install-test) install=(--install-test) ;;
        *) echo "Unknown option $arg"; exit 2 ;;
    esac
done
BUILD="${BUILD_DIR:-build-mac-$RANDOM$RANDOM}"
generator=(); command -v ninja >/dev/null && generator=(-G Ninja)
jobs="$(sysctl -n hw.ncpu)"
python3 LuhGeekyTune/tools/build_bank.py
cmake -S LuhGeekyTune -B "$BUILD" "${generator[@]}" -DCMAKE_BUILD_TYPE=Release
cmake --build "$BUILD" --config Release -j "$jobs"
ctest --test-dir "$BUILD" -C Release --output-on-failure
if [ $rosetta -eq 1 ]; then
    arch -x86_64 /usr/bin/true || { echo "Rosetta is not installed."; exit 1; }
    # The same universal binaries, run as Intel code.
    for t in test_fft validation; do arch -x86_64 "$BUILD/$t"; done
    arch -x86_64 "$BUILD/WinHost_artefacts/Release/WinHost" "$BUILD/LuhGeekyTune_artefacts/Release/VST3/Luh Geeky Tune.vst3"
fi
if [ $signal -eq 1 ]; then
    python3 LuhGeekyTune/tests/tools/matrix.py "$BUILD"
    python3 LuhGeekyTune/tests/tools/check_live.py "$BUILD"
    python3 LuhGeekyTune/tests/tools/regressions.py "$BUILD"
fi
python3 LuhGeekyTune/installer/macos/build_macos.py "$BUILD" "$BUILD/dist" ${install[@]+"${install[@]}"}
echo "Installer built in $PWD/$BUILD/dist"
