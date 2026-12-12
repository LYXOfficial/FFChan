#!/usr/bin/env bash
# Launch FFChan offscreen and fail unless it is still alive after a few seconds.
#
# Why: a deployed bundle that lost a Qt plugin or QML module starts, prints an
# error and exits within a second; a bundle that is fine keeps running (FFChan is
# a resident app). Exit 124 from timeout(1) would mean the same thing, but macOS
# has no timeout(1) and the app must run inside tools/test/run-isolated.sh anyway.
#
# The app's own output is checked too: a missing QML module can leave a
# window-less process alive, so "module \"QtQuick.Controls.Basic\" is not installed"
# must fail the run even when the process survives.
#
# Usage: packaging/macos/smoke-launch.sh <path-to-FFChan-binary> [seconds]
set -euo pipefail

BIN="${1:-}"
SECONDS_TO_STAY="${2:-8}"
if [[ -z "$BIN" ]]; then
  echo "usage: $0 <path-to-FFChan-binary> [seconds]" >&2
  exit 2
fi
[[ -x "$BIN" ]] || { echo "smoke-launch: '$BIN' is not executable" >&2; exit 2; }

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"

# A single-arch build can only run on a matching host: an arm64 Mac cannot
# execute the x86_64 DMG without Rosetta, and an Intel Mac cannot run the arm64
# one at all. Say so instead of pretending the build passed.
host_arch="$(uname -m)"
bin_archs="$(lipo -archs "$BIN" 2>/dev/null || true)"
if [[ -n "$bin_archs" && " $bin_archs " != *" $host_arch "* ]]; then
  if [[ "$host_arch" == "arm64" && " $bin_archs " == *" x86_64 "* ]] && arch -x86_64 /usr/bin/true >/dev/null 2>&1; then
    echo "==> smoke: $bin_archs build, running under Rosetta on $host_arch"
  else
    echo "smoke: SKIPPED - this $host_arch host cannot execute $bin_archs" >&2
    exit 0
  fi
fi

LOG="${TMPDIR:-/tmp}/ffchan-smoke-$$.log"
trap 'rm -f "$LOG"' EXIT
echo "==> smoke: $BIN must stay alive for ${SECONDS_TO_STAY}s"

"$ROOT/tools/test/run-isolated.sh" --offscreen bash -eu -c '
  bin="$1"
  limit="$2"
  log="$3"
  "$bin" >"$log" 2>&1 & pid=$!
  # Poll in 0.2s steps: FFChan exiting on its own is the failure we look for.
  for _ in $(seq 1 $((limit * 5))); do
    if ! kill -0 "$pid" 2>/dev/null; then
      wait "$pid" 2>/dev/null || true
      echo "smoke: FFChan exited before ${limit}s" >&2
      sed -n "1,20p" "$log" >&2
      exit 1
    fi
    sleep 0.2
  done
  kill "$pid" 2>/dev/null || true
  wait "$pid" 2>/dev/null || true
  echo "smoke: still running after ${limit}s"
' smoke "$BIN" "$SECONDS_TO_STAY" "$LOG"

# A surviving process with a broken QML import is still a broken build.
pattern='is not installed|is not a type|Cannot assign to non-existent|failed to load component|Cannot load library'
if grep -Eq "$pattern" "$LOG"; then
  echo "smoke: the app reported QML/plugin errors:" >&2
  grep -En "$pattern" "$LOG" | head -8 >&2
  exit 1
fi
