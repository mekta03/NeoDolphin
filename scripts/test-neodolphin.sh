#!/usr/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
build=$(realpath "${1:-$root/build-tests}")
[[ -f "$build/CMakeCache.txt" ]] || { echo "Configure $build with BUILD_TESTING=ON first" >&2; exit 1; }
command -v dbus-run-session >/dev/null
sandbox=$(mktemp -d "${TMPDIR:-/tmp}/neo-regression.XXXXXXXX")
trap 'rm -rf -- "$sandbox"' EXIT
# Build before changing HOME; tests themselves run with disposable paths.
cmake --build "$build" --target neoworkspacestatetest dolphinmainwindowtest -j "${JOBS:-6}"
# Preserve the display connection; no real home or production session bus.
if [[ -z ${XAUTHORITY:-} && -f $HOME/.Xauthority ]]; then export XAUTHORITY="$HOME/.Xauthority"; fi
export HOME="$sandbox" NEO_REGRESSION_HOME="$sandbox"
export XDG_CONFIG_HOME="$sandbox/config" XDG_DATA_HOME="$sandbox/data"
export XDG_CACHE_HOME="$sandbox/cache" XDG_STATE_HOME="$sandbox/state"
mkdir -p "$XDG_CONFIG_HOME" "$XDG_DATA_HOME" "$XDG_CACHE_HOME" "$XDG_STATE_HOME"
dbus-run-session -- ctest --test-dir "$build" -R '^neoworkspacestatetest$' --output-on-failure --no-tests=error
# Run only the Neo-specific GUI cases, not the complete upstream suite.
dbus-run-session -- timeout 180 "$build/bin/dolphinmainwindowtest" testReuseOpenTabs testNeoWorkspaceRoundTrip
