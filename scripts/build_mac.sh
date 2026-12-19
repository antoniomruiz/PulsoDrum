#!/bin/bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD="$ROOT/build-macos"
INSTALL=0
AU_ONLY=0
ARCHS="arm64;x86_64"
usage() {
  printf '%s\n' "Usage: bash scripts/build_mac.sh [--install] [--au-only] [--native]"
}
for arg in "$@"; do
  case "$arg" in
    --install) INSTALL=1 ;;
    --au-only) AU_ONLY=1 ;;
    --native) ARCHS="$(uname -m)" ;;
    --help|-h) usage; exit 0 ;;
    *) usage; exit 2 ;;
  esac
done
if [[ "$(uname -s)" != "Darwin" ]]; then
  echo "This script must run on macOS."; exit 1
fi
if ! xcodebuild -version >/dev/null 2>&1; then
  echo "Install Xcode from the Mac App Store, open it once, and select it in Xcode > Settings > Locations > Command Line Tools."
  exit 1
fi
if command -v cmake >/dev/null 2>&1; then
  CMAKE="$(command -v cmake)"
elif [[ -x /Applications/CMake.app/Contents/bin/cmake ]]; then
  CMAKE=/Applications/CMake.app/Contents/bin/cmake
else
  echo "Install CMake 3.22+ from https://cmake.org/download/ (or with Homebrew: brew install cmake)."
  exit 1
fi
CTEST="$(dirname "$CMAKE")/ctest"
if [[ ! -x "$CTEST" ]]; then CTEST="$(command -v ctest)"; fi
echo "Configuring Pulso Drum for $ARCHS (JUCE 8.0.8). First configuration needs GitHub access."
"$CMAKE" -S "$ROOT" -B "$BUILD" -G Xcode \
  "-DCMAKE_OSX_ARCHITECTURES=$ARCHS" -DCMAKE_OSX_DEPLOYMENT_TARGET=11.0 \
  -DPULSO_BUILD_PLUGIN=ON -DPULSO_TESTS=ON
TARGETS=(PulsoDrum_AU PulsoDSPTests)
if [[ "$AU_ONLY" == 0 ]]; then TARGETS+=(PulsoDrum_VST3); fi
"$CMAKE" --build "$BUILD" --config Release --target "${TARGETS[@]}" --parallel
"$CTEST" --test-dir "$BUILD" -C Release --output-on-failure

ARTIFACTS="$BUILD/PulsoDrum_artefacts/Release"
COMPONENT="$ARTIFACTS/AU/Pulso Drum.component"
[[ -d "$COMPONENT" ]] || { echo "AU bundle not found at $COMPONENT"; exit 1; }
# Ad-hoc signing for testing on the same Mac, not Developer ID distribution.
codesign --force --sign - --timestamp=none "$COMPONENT"
codesign --verify --strict "$COMPONENT"
if [[ "$AU_ONLY" == 0 && -d "$ARTIFACTS/VST3/Pulso Drum.vst3" ]]; then
    codesign --force --sign - --timestamp=none "$ARTIFACTS/VST3/Pulso Drum.vst3"
fi
echo ""
echo "AU built: $COMPONENT"
if [[ "$AU_ONLY" == 0 ]]; then echo "VST3 built: $ARTIFACTS/VST3/Pulso Drum.vst3"; fi
if [[ "$INSTALL" == 1 ]]; then
  DEST="$HOME/Library/Audio/Plug-Ins/Components"
  mkdir -p "$DEST"
  if [[ -e "$DEST/Pulso Drum.component" ]]; then
    BACKUP="$HOME/Library/Application Support/Pulso Drum/Backups/$(date +%Y%m%d-%H%M%S)-$$"
    mkdir -p "$BACKUP"
    mv "$DEST/Pulso Drum.component" "$BACKUP/"
    echo "Previous component backed up to: $BACKUP"
  fi
  ditto "$COMPONENT" "$DEST/Pulso Drum.component"
  echo "Installed: $DEST/Pulso Drum.component"
  echo "Close and reopen Logic Pro, or rescan this AU in Plug-in Manager."
  echo "To validate manually: auval -v aufx Pldr Plso"
fi
