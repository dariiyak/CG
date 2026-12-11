#!/bin/bash
set -euo pipefail
LAB_ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$LAB_ROOT"
mkdir -p screenshots build-debug/verification
ctest --test-dir build-debug --output-on-failure
for preset in 0 1 2; do
  ./scripts/run-macos.sh --frames 60 --preset "$preset" --resize-test --capture "screenshots/preset-$preset.ppm" > "build-debug/verification/preset-$preset.log" 2>&1
  tail -1 "build-debug/verification/preset-$preset.log"
done
