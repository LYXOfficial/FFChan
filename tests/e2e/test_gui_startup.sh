#!/usr/bin/env bash
# End-to-end startup test: launch the real FFChan binary on an isolated Xvfb
# display, confirm it stays alive and the QML engine loaded without errors.
#
# CTest provides FFCHAN_BINARY and FFCHAN_SOURCE_DIR.
set -euo pipefail

# Keep all automated GUI audio silent (never touch the real speakers).
source "$(cd "$(dirname "$0")/.." && pwd)/support/quiet-audio.env"

BIN="${FFCHAN_BINARY:?FFCHAN_BINARY is required}"
SRC="${FFCHAN_SOURCE_DIR:?FFCHAN_SOURCE_DIR is required}"

TMP="$(mktemp -d)"
LOG="$TMP/ffchan.log"
cleanup() {
  if [[ -n "${APP_PID:-}" ]] && kill -0 "$APP_PID" 2>/dev/null; then
    kill "$APP_PID" 2>/dev/null || true
    wait "$APP_PID" 2>/dev/null || true
  fi
  rm -rf "$TMP"
}
trap cleanup EXIT

# Isolated config/cwd; never touch the developer's real desktop or portal.
CFG_SRC="$SRC/ffchan_config.yaml"
[[ -f "$CFG_SRC" ]] || CFG_SRC="$SRC/config.yaml"
if [[ -f "$CFG_SRC" ]]; then cp "$CFG_SRC" "$TMP/ffchan_config.yaml"; fi
cd "$TMP"

set +e
env -u DBUS_SESSION_BUS_ADDRESS -u WAYLAND_DISPLAY -u XDG_CURRENT_DESKTOP \
  QT_QPA_PLATFORM=xcb QT_FORCE_STDERR_LOGGING=1 FFCHAN_CONFIG_DIR="$TMP" \
  xvfb-run -a -s "-screen 0 1280x800x24" "$BIN" >"$LOG" 2>&1 &
APP_PID=$!
set -e

# Give the QML engine + FFmpeg/VA-API probing time to finish.
for _ in $(seq 1 30); do
  sleep 0.3
  if ! kill -0 "$APP_PID" 2>/dev/null; then
    echo "FAIL: FFChan exited during startup" >&2
    cat "$LOG" >&2
    exit 1
  fi
  if grep -q "QQmlApplicationEngine failed to load component" "$LOG"; then
    echo "FAIL: QML engine failed to load" >&2
    cat "$LOG" >&2
    exit 1
  fi
  if grep -q "ASSERT\|Segmentation fault\|Aborted" "$LOG"; then
    echo "FAIL: crash markers in log" >&2
    cat "$LOG" >&2
    exit 1
  fi
done

# Still alive after ~9s: a real window was created.
if ! kill -0 "$APP_PID" 2>/dev/null; then
  echo "FAIL: FFChan exited unexpectedly" >&2
  cat "$LOG" >&2
  exit 1
fi

echo "PASS: FFChan started under Xvfb and stayed alive"
# Keep the tail for CTest logs; warnings are informational, known issues are listed
# in .agents/ISSUES.md (no media is loaded here, so the Shortcut warning is not expected).
grep -E "QML|ShaderEffect" "$LOG" || true
