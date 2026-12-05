#!/usr/bin/env bash
# Run FFChan (or any command) in a fully isolated session.
#
# Why: agents that launch build/src/FFChan directly inherit the developer's
# DISPLAY / DBUS / WAYLAND and the default FFCHAN_CONFIG_DIR. That leaks
# windows onto the real desktop and makes the agent's instance share the
# single-instance lock with the developer's own running copy.
#
# Usage:
#   tools/test/run-isolated.sh [--offscreen] <command> [args...]
#
#   --offscreen : use QT_QPA_PLATFORM=offscreen (no X server at all)
#   default     : start a private Xvfb and use xcb
#
# Everything runs under an isolated root (config/data/cache/tmp) that is
# removed on exit. Override the root with FFCHAN_ISO_ROOT.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
MODE="gui"
SINGLE_INSTANCE=0
while [[ $# -gt 0 ]]; do
  case "$1" in
    --offscreen) MODE="offscreen"; shift ;;
    --single-instance) SINGLE_INSTANCE=1; shift ;;
    --) shift; break ;;
    *) break ;;
  esac
done
if [[ $# -eq 0 ]]; then
  echo "usage: $0 [--offscreen] <command> [args...]" >&2
  exit 2
fi

ISO_ROOT="${FFCHAN_ISO_ROOT:-${TMPDIR:-/tmp}/ffchan-iso/$$}"
if [[ -z "$ISO_ROOT" || "$ISO_ROOT" == "/" ]]; then
  echo "run-isolated: refusing unsafe ISO root '$ISO_ROOT'" >&2
  exit 3
fi
rm -rf "$ISO_ROOT"
mkdir -p "$ISO_ROOT/config" "$ISO_ROOT/data" "$ISO_ROOT/cache" "$ISO_ROOT/tmp"

# Never let the child reach the developer's session bus, compositor or portal.
unset DBUS_SESSION_BUS_ADDRESS WAYLAND_DISPLAY XDG_CURRENT_DESKTOP XDG_SESSION_TYPE DESKTOP_SESSION
export QT_QPA_PLATFORMTHEME=none
export QT_FORCE_STDERR_LOGGING=1
export FFCHAN_CONFIG_DIR="$ISO_ROOT/config"
export XDG_CONFIG_HOME="$ISO_ROOT/config"
export XDG_DATA_HOME="$ISO_ROOT/data"
export XDG_CACHE_HOME="$ISO_ROOT/cache"
export TMPDIR="$ISO_ROOT/tmp"
# By default the single-instance lock is disabled (smoke/parallel agents).
# --single-instance keeps it on for testing the lock/activation path; the
# private FFCHAN_CONFIG_DIR already keeps it away from the developer's copy.
if [[ "$SINGLE_INSTANCE" -eq 0 ]]; then
  export FFCHAN_ALLOW_MULTI_INSTANCE=1
else
  unset FFCHAN_ALLOW_MULTI_INSTANCE
fi
if [[ -f "$ROOT/tests/support/quiet-audio.env" ]]; then
  # shellcheck disable=SC1091
  source "$ROOT/tests/support/quiet-audio.env"
fi

XVFB_PID=""
cleanup() {
  if [[ -n "$XVFB_PID" ]]; then
    kill "$XVFB_PID" 2>/dev/null || true
    wait "$XVFB_PID" 2>/dev/null || true
  fi
  rm -rf "$ISO_ROOT"
}
trap cleanup EXIT

if [[ "$MODE" == "offscreen" ]]; then
  export QT_QPA_PLATFORM=offscreen
else
  if ! command -v Xvfb >/dev/null 2>&1; then
    echo "run-isolated: Xvfb is required for GUI mode (use --offscreen for smoke tests)" >&2
    exit 3
  fi
  DISP=""
  for n in $(seq 120 180); do
    if [[ ! -e "/tmp/.X11-unix/X$n" ]]; then
      DISP=":$n"
      break
    fi
  done
  if [[ -z "$DISP" ]]; then
    echo "run-isolated: no free X display in :120-:180" >&2
    exit 3
  fi
  mkdir -p /tmp/.X11-unix 2>/dev/null || true
  Xvfb "$DISP" -screen 0 1600x1000x24 -nolisten tcp >/dev/null 2>&1 &
  XVFB_PID=$!
  export DISPLAY="$DISP"
  export QT_QPA_PLATFORM=xcb
  for _ in $(seq 1 50); do
    if command -v xdpyinfo >/dev/null 2>&1 && xdpyinfo -display "$DISP" >/dev/null 2>&1; then
      break
    fi
    sleep 0.1
  done
fi

"$@"
