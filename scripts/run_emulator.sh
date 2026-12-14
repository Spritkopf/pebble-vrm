#!/usr/bin/env bash
# Build and launch the app in the Pebble emulator.
# Runs steps 1-4 of "Running the App in the Emulator Manually" (PLAN.md):
#   1. export emulator env vars
#   2. request dev credentials for the build (plain builds embed empty ones)
#   3. pebble build  (regenerates src/pkjs/credentials.js itself)
#   4. pebble install --emulator <platform>
#
# Usage: scripts/run_emulator.sh [platform]   (default: emery)
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"

PLATFORM="${1:-emery}"

[[ -x .venv/bin/pebble ]] || { echo "error: .venv/bin/pebble not found (create the venv first)" >&2; exit 1; }
[[ -x .tools/bin/qemu-pebble ]] || { echo "error: .tools/bin/qemu-pebble not found" >&2; exit 1; }

# 1. Emulator environment
export PEBBLE_QEMU_PATH="$ROOT/.tools/bin/qemu-pebble"
export LD_LIBRARY_PATH="$ROOT/.tools/lib"

# 2. Dev credentials: every build regenerates the gitignored
#    src/pkjs/credentials.js; a plain build embeds empty credentials, so ask
#    for the real dev fallback here.
export DEV_CREDS=1

# 3. Build all platforms -> build/victron-vrm.pbw
.venv/bin/pebble build

# 4. Boot the emulator and install/launch the app
.venv/bin/pebble install --emulator "$PLATFORM"
