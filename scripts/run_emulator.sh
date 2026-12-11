#!/usr/bin/env bash
# Build and launch the app in the Pebble emulator.
# Runs steps 1-4 of "Running the App in the Emulator Manually" (PLAN.md):
#   1. export emulator env vars
#   2. generate the pkjs credentials bundle
#   3. pebble build
#   4. pebble install --emulator <platform>
#
# Usage: scripts/run_emulator.sh [platform]   (default: basalt)
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"

PLATFORM="${1:-basalt}"

[[ -x .venv/bin/pebble ]] || { echo "error: .venv/bin/pebble not found (create the venv first)" >&2; exit 1; }
[[ -x .tools/bin/qemu-pebble ]] || { echo "error: .tools/bin/qemu-pebble not found" >&2; exit 1; }

# 1. Emulator environment
export PEBBLE_QEMU_PATH="$ROOT/.tools/bin/qemu-pebble"
export LD_LIBRARY_PATH="$ROOT/.tools/lib"

# 2. Credentials bundle (gitignored) for pkjs
python3 scripts/gen_credentials.py

# 3. Build all platforms -> build/victron-vrm.pbw
.venv/bin/pebble build

# 4. Boot the emulator and install/launch the app
.venv/bin/pebble install --emulator "$PLATFORM"