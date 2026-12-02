#!/usr/bin/env bash

# Keep all automated GUI audio silent (never touch the real speakers).
source "$(cd "$(dirname "$0")/.." && pwd)/support/quiet-audio.env"
# GUI screenshot harness for FFChan.
#
# Boots the real application inside a private Xvfb display owned by this
# script (never the user's DISPLAY), drives the five navigation entries plus
# the file pickers with xdotool and captures PNGs through ImageMagick
# `import`. The global session may export QT_QPA_PLATFORM=wayland, so both
# DISPLAY and QT_QPA_PLATFORM are overridden for the child process.
#
# Usage:
#   tests/e2e/gui_screenshots.sh
# Environment overrides:
#   FFCHAN_TEST_BUILD       build directory (default: <repo>/build-tests)
#   FFCHAN_GUI_BINARY       executable (default: <build>/src/FFChan)
#   FFCHAN_GUI_SHOTS        output directory (default: <repo>/.agents/screenshots)
#   FFCHAN_XVFB_DISPLAY     isolated display number (default: :97)
#   FFCHAN_XVFB_GEOM        Xvfb screen geometry (default: 1600x1000x24)
#   FFCHAN_GUI_QUICK_BACKEND  Qt Quick backend (default: software)
#
# The script refuses to run when the target display is already in use and
# always removes its Xvfb process, temporary config and app process on exit.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
BUILD="${FFCHAN_TEST_BUILD:-$ROOT/build-tests}"
APP="${FFCHAN_GUI_BINARY:-$BUILD/src/FFChan}"
OUT="${FFCHAN_GUI_SHOTS:-$ROOT/.agents/screenshots}"
FIXTURES="${FFCHAN_TEST_FIXTURES:-$BUILD/test-fixtures}"
DISP="${FFCHAN_XVFB_DISPLAY:-:97}"
GEOM="${FFCHAN_XVFB_GEOM:-1600x1000x24}"

die() { echo "gui_screenshots: $*" >&2; exit 1; }
note() { echo "gui_screenshots: $*"; }

[[ -x "$APP" ]] || die "missing GUI binary: $APP (build with tools/test/build_tests.sh --target FFChan)"
for tool in Xvfb xdotool import xdpyinfo; do
  command -v "$tool" >/dev/null 2>&1 || die "required tool not found: $tool"
done

if xdpyinfo -display "$DISP" >/dev/null 2>&1; then
  die "display $DISP is already in use; set FFCHAN_XVFB_DISPLAY=:98 or another free number"
fi
CFG_SRC="$ROOT/ffchan_config.yaml"
[[ -f "$CFG_SRC" ]] || CFG_SRC="$ROOT/config.yaml"
[[ -f "$CFG_SRC" ]] || die "missing $ROOT/ffchan_config.yaml (needed to boot MainWindow instead of Wizard)"

TMP="$(mktemp -d "${TMPDIR:-/tmp}/ffchan-gui-shots.XXXXXX")"
mkdir -p "$OUT" "$TMP/work" "$TMP/config" "$TMP/runtime" "$TMP/logs"
chmod 700 "$TMP/runtime"
cp "$CFG_SRC" "$TMP/work/ffchan_config.yaml"

XVFB_PID=""
APP_PID=""
WIN=""
SHOT_COUNT=0

cleanup() {
  set +e
  if [[ -n "$APP_PID" ]] && kill -0 "$APP_PID" 2>/dev/null; then
    kill "$APP_PID" 2>/dev/null
    for _ in $(seq 1 30); do kill -0 "$APP_PID" 2>/dev/null || break; sleep 0.1; done
    kill -9 "$APP_PID" 2>/dev/null
    wait "$APP_PID" 2>/dev/null
  fi
  if [[ -n "$XVFB_PID" ]] && kill -0 "$XVFB_PID" 2>/dev/null; then
    kill "$XVFB_PID" 2>/dev/null
    wait "$XVFB_PID" 2>/dev/null
  fi
  if [[ "${FFCHAN_GUI_KEEP_TMP:-0}" == "1" ]]; then
    echo "gui_screenshots: kept temp dir $TMP" >&2
  else
    rm -rf "$TMP"
  fi
}
trap cleanup EXIT INT TERM

Xvfb "$DISP" -screen 0 "$GEOM" -nolisten tcp >"$TMP/logs/xvfb.log" 2>&1 &
XVFB_PID=$!
for _ in $(seq 1 100); do
  xdpyinfo -display "$DISP" >/dev/null 2>&1 && break
  kill -0 "$XVFB_PID" 2>/dev/null || { cat "$TMP/logs/xvfb.log" >&2; die "Xvfb exited"; }
  sleep 0.1
done
xdpyinfo -display "$DISP" >/dev/null 2>&1 || die "Xvfb did not become ready on $DISP"
note "private Xvfb up on $DISP ($GEOM)"

# Hard isolation from the user's desktop session. Even with DISPLAY pointing at
# our private Xvfb, a leaked session bus lets QFileDialog reach the user's
# xdg-desktop-portal and pop a picker on their real desktop (main.cpp sets
# QT_QPA_PLATFORMTHEME=xdgdesktopportal on Linux). Drop the bus and force the
# Qt built-in file dialog, which renders inside the Xvfb display.
export DISPLAY="$DISP"
export QT_QPA_PLATFORM=xcb
export QT_QUICK_BACKEND="${FFCHAN_GUI_QUICK_BACKEND:-software}"
export QT_FORCE_STDERR_LOGGING=1
export QT_QPA_PLATFORMTHEME=none
export XDG_RUNTIME_DIR="$TMP/runtime"
export XDG_CONFIG_HOME="$TMP/config"
export FFCHAN_CONFIG_DIR="$TMP/work"
unset WAYLAND_DISPLAY
unset DBUS_SESSION_BUS_ADDRESS
unset XDG_CURRENT_DESKTOP
unset QT_QPA_PLATFORM_PLUGIN_PATH

cd "$TMP/work"
"$APP" >"$TMP/logs/app.log" 2>&1 &
APP_PID=$!
note "launched $APP (pid $APP_PID)"

for _ in $(seq 1 200); do
  # There is no window manager on Xvfb, so pick the first mapped window that
  # is actually large enough to be the ApplicationWindow (Qt also creates a
  # 1x1 selection-owner helper window with the same title).
  for candidate in $(xdotool search --onlyvisible --pid "$APP_PID" 2>/dev/null || true); do
    geom="$(xdotool getwindowgeometry --shell "$candidate" 2>/dev/null || true)"
    w="$(printf '%s\n' "$geom" | sed -n 's/^WIDTH=//p')"
    if [[ -n "$w" ]] && (( w > 200 )); then
      WIN="$candidate"
      break
    fi
  done
  [[ -n "$WIN" ]] && break
  kill -0 "$APP_PID" 2>/dev/null || { cat "$TMP/logs/app.log" >&2; die "application exited before showing a window"; }
  sleep 0.1
done
[[ -n "$WIN" ]] || { cat "$TMP/logs/app.log" >&2; die "no visible application window was found"; }
xdotool windowfocus "$WIN" 2>/dev/null || true
sleep 2
note "window $WIN is up"

WIN_W="$(xdotool getwindowgeometry --shell "$WIN" | sed -n 's/^WIDTH=//p')"
WIN_H="$(xdotool getwindowgeometry --shell "$WIN" | sed -n 's/^HEIGHT=//p')"
note "window geometry: ${WIN_W}x${WIN_H}"

shot() {
  local name="$1"
  import -display "$DISP" -window "$WIN" "$OUT/$name.png"
  SHOT_COUNT=$((SHOT_COUNT + 1))
  printf '  %-38s %s\n' "$name.png" "$OUT/$name.png"
}

# click x y [post-click delay]
click() {
  xdotool mousemove --window "$WIN" "$1" "$2" click 1
  sleep "${3:-0.7}"
}

# Window list (top-level + dialogs) owned by the application, for dialog diffing.
app_windows() {
  xdotool search --onlyvisible --pid "$APP_PID" 2>/dev/null | sort -n || true
}

# pick_file <browse-x> <browse-y> <absolute-file>
# Opens the Qt file dialog through the page's Browse button, clicks the
# "File name" line edit (its position is derived from the dialog geometry so
# this works for every filter), types the absolute path and accepts.
pick_file() {
  local bx="$1" by="$2" file="$3"
  local before after dlg geom w h fx fy
  before="$(app_windows)"
  click "$bx" "$by" 2.0
  after="$(app_windows)"
  dlg="$(comm -13 <(printf '%s\n' "$before") <(printf '%s\n' "$after") | tail -1 || true)"
  if [[ -z "$dlg" ]]; then
    note "WARN: no file dialog appeared after clicking ($bx,$by)"
    return 1
  fi
  note "file dialog window $dlg -> $file"
  xdotool windowfocus "$dlg" 2>/dev/null || true
  sleep 0.4

  geom="$(xdotool getwindowgeometry --shell "$dlg" 2>/dev/null || true)"
  w="$(printf '%s\n' "$geom" | sed -n 's/^WIDTH=//p')"
  h="$(printf '%s\n' "$geom" | sed -n 's/^HEIGHT=//p')"
  [[ -n "$w" && -n "$h" ]] || { note "WARN: cannot read dialog geometry"; return 1; }
  # Qt's QFileDialog: file-name edit sits on the bottom row, left of "Open".
  fx=$(( w * 45 / 100 ))
  fy=$(( h - 73 ))

  xdotool mousemove --window "$dlg" "$fx" "$fy" click 1
  sleep 0.3
  # Use XTEST (no --window) for the keys: Qt's QFileDialog ignores synthetic
  # XSendEvent Return presses, so the dialog would never accept the file.
  xdotool key ctrl+a
  sleep 0.15
  xdotool type --delay 4 "$file"
  sleep 0.4
  xdotool key Return
  sleep 2.5

  if xdotool search --onlyvisible --pid "$APP_PID" 2>/dev/null | grep -qx "$dlg"; then
    # Some file types open with the Open button focused instead of the edit;
    # give the dialog one more explicit acceptance attempt, then escape.
    note "WARN: file dialog still open for $file; clicking Open button"
    xdotool key Return
    sleep 1.5
    if xdotool search --onlyvisible --pid "$APP_PID" 2>/dev/null | grep -qx "$dlg"; then
      note "WARN: file dialog did not accept $file; pressing Escape"
      xdotool key Escape 2>/dev/null || true
      sleep 0.6
      return 1
    fi
  fi
  return 0
}

note "capturing navigation pages"
shot gui-00-home
click 90 128; shot gui-01-convert-empty
click 90 169; shot gui-02-pictures-empty
click 90 209; shot gui-03-documents-empty
click 90 250; shot gui-04-settings
click 90 86

note "opening media through ConvertPage Browse"
click 90 128
pick_file 514 434 "$FIXTURES/sample_h264.mp4" || true
sleep 2
shot gui-05-convert-media

note "opening image through PicturesPage Browse"
click 90 169
pick_file 508 431 "$FIXTURES/sample_image.png" || true
sleep 1.5
shot gui-06-pictures-image

note "opening markdown through DocumentsPage Browse"
click 90 209
pick_file 508 431 "$FIXTURES/sample.md" || true
sleep 1.5
shot gui-07-documents-markdown

note "switching theme via SettingsPage cards"
click 90 250
click 885 150 1.0; shot gui-08-settings-dark
click 637 150 1.0; shot gui-09-settings-light

note "switching language through SettingsPage combo"
click 900 310 0.8
# Move to the previous entry in the locale list (en <-> zh_CN) and accept.
xdotool key Up Return
sleep 0.8
shot gui-10-settings-language

note "queue flyout through the floating top-right button"
click 1100 32 1.2
shot gui-11-queue-flyout
# Clicking outside the popup: with parent=Overlay.overlay the
# CloseOnPressOutsideParent policy does not fire, so this records the state.
click 600 500 1.0
shot gui-12-queue-after-outside-click
click 1100 32 0.8
shot gui-13-queue-flyout-closed

note "checking minimum supported window size (960x620)"
xdotool windowsize "$WIN" 960 620
sleep 1.2
click 90 250 1.0; shot gui-14-min-settings
click 90 128 1.0; shot gui-15-min-convert
click 90 169 1.0; shot gui-16-min-pictures
click 90 209 1.0; shot gui-17-min-documents
xdotool windowsize "$WIN" 1180 730
sleep 0.8

# Verify the app is still alive (a crash would change the exit code/log).
if ! kill -0 "$APP_PID" 2>/dev/null; then
  note "ERROR: application died during the interaction run"
  tail -n 80 "$TMP/logs/app.log" >&2 || true
  exit 1
fi

note "captured $SHOT_COUNT screenshots into $OUT"

# Summarise runtime diagnostics without leaking them into the screenshots dir.
if grep -qiE 'qml|binding|TypeError|is not defined' "$TMP/logs/app.log"; then
  note "QML-related log lines observed:"
  grep -inE 'qml|binding|TypeError|is not defined' "$TMP/logs/app.log" | head -n 40 || true
fi
note "application log tail:"
tail -n 20 "$TMP/logs/app.log" || true
note "OK"
