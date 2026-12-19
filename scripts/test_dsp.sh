#!/bin/bash
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
mkdir -p "$ROOT/build-tests"
"${CXX:-c++}" -std=c++17 -O2 -Wall -Wextra -Wpedantic -pthread -I "$ROOT/Source" \
    "$ROOT/tests/dsp_tests.cpp" -o "$ROOT/build-tests/PulsoDSPTests"
"$ROOT/build-tests/PulsoDSPTests" "$ROOT/Examples/Pulso-Demo.pulso"
