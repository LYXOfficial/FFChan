#!/usr/bin/env bash
# Capture the real FFChan settings page on a private Xvfb display.
#
# Usage: capture.sh <label> [window-height] [light|dark]
#   label          output file prefix
#   window-height  tall window so the whole scrollable page fits in one PNG
#   mode           theme mode written into the throw-away config
#
# Output: tools/settings-ui/samples/<label>-<mode>.png
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
LABEL="${1:?label required}"
HEIGHT="${2:-2400}"
MODE="${3:-light}"
LANGOVERRIDE="${FFCHAN_CAPTURE_LANG:-}"
WINDOW_W="${FFCHAN_CAPTURE_WIDTH:-1180}"
OUT="$ROOT/tools/settings-ui/samples"
DISP="${FFCHAN_GUI_DISPLAY:-:97}"
GEOM="1600x$((HEIGHT + 200))x24"
APP="${FFCHAN_GUI_BINARY:-$ROOT/build/src/FFChan}"

[[ -x "$APP" ]] || { echo "missing binary: $APP" >&2; exit 1; }
for tool in Xvfb xdotool import xdpyinfo; do
  command -v "$tool" >/dev/null || { echo "missing tool: $tool" >&2; exit 1; }
done
if xdpyinfo -display "$DISP" >/dev/null 2>&1; then
  echo "display $DISP busy; set FFCHAN_GUI_DISPLAY" >&2; exit 1
fi

mkdir -p "$OUT"
TMP="$(mktemp -d "${TMPDIR:-/media/Coding/.ffchan-tmp}/ffchan-settings-ui.XXXXXX")"
mkdir -p "$TMP/work" "$TMP/config" "$TMP/runtime" "$TMP/logs"
chmod 700 "$TMP/runtime"
cp "$ROOT/ffchan_config.yaml" "$TMP/work/ffchan_config.yaml"
python3 - "$TMP/work/ffchan_config.yaml" "$MODE" <<'PY'
import sys
path, mode = sys.argv[1], sys.argv[2]
lines = open(path).read().splitlines()
out, in_theme = [], False
for line in lines:
    if line.startswith("theme:"):
        in_theme, out = True, out + [line]
        continue
    if in_theme and line.startswith("  "):
        if line.strip().startswith("mode:"):
            out.append(f"  mode: {mode}")
            continue
        out.append(line)
        continue
    in_theme = False
    out.append(line)
open(path, "w").write("\n".join(out) + "\n")
PY

if [[ -n "$LANGOVERRIDE" ]]; then
  sed -i "s/^language: .*/language: $LANGOVERRIDE/" "$TMP/work/ffchan_config.yaml"
fi

XVFB_PID=""; APP_PID=""
cleanup() {
  set +e
  [[ -n "$APP_PID" ]] && kill "$APP_PID" 2>/dev/null
  sleep 0.3
  [[ -n "$APP_PID" ]] && kill -9 "$APP_PID" 2>/dev/null
  [[ -n "$XVFB_PID" ]] && kill "$XVFB_PID" 2>/dev/null
  rm -rf "$TMP"
}
trap cleanup EXIT

Xvfb "$DISP" -screen 0 "$GEOM" -nolisten tcp >"$TMP/logs/xvfb.log" 2>&1 &
XVFB_PID=$!
for _ in $(seq 1 100); do xdpyinfo -display "$DISP" >/dev/null 2>&1 && break; sleep 0.1; done

export DISPLAY="$DISP" QT_QPA_PLATFORM=xcb QT_QUICK_BACKEND=software
export QT_FORCE_STDERR_LOGGING=1 QT_QPA_PLATFORMTHEME=none
export XDG_RUNTIME_DIR="$TMP/runtime" XDG_CONFIG_HOME="$TMP/config" FFCHAN_CONFIG_DIR="$TMP/work"
unset WAYLAND_DISPLAY DBUS_SESSION_BUS_ADDRESS XDG_CURRENT_DESKTOP QT_QPA_PLATFORM_PLUGIN_PATH

cd "$TMP/work"
"$APP" >"$TMP/logs/app.log" 2>&1 &
APP_PID=$!

WIN=""
for _ in $(seq 1 200); do
  for candidate in $(xdotool search --onlyvisible --pid "$APP_PID" 2>/dev/null || true); do
    geom="$(xdotool getwindowgeometry --shell "$candidate" 2>/dev/null || true)"
    w="$(printf '%s\n' "$geom" | sed -n 's/^WIDTH=//p')"
    if [[ -n "$w" ]] && (( w > 200 )); then WIN="$candidate"; break; fi
  done
  [[ -n "$WIN" ]] && break
  sleep 0.1
done
[[ -n "$WIN" ]] || { echo "no window" >&2; cat "$TMP/logs/app.log" >&2; exit 1; }

xdotool windowfocus "$WIN" 2>/dev/null || true
xdotool windowsize "$WIN" "$WINDOW_W" "$HEIGHT"
sleep 1.2

# Sidebar: 6th nav entry is Settings (y = 310 at the default layout).
xdotool mousemove --window "$WIN" 90 310 click 1
sleep 1.6

NAME="$LABEL-$MODE"
if [[ -n "$LANGOVERRIDE" ]]; then NAME="$LABEL-$LANGOVERRIDE-$MODE"; fi
import -display "$DISP" -window "$WIN" "$OUT/$NAME.png"
echo "$OUT/$NAME.png"

if grep -qiE "QML .*(error|warning)|TypeError|is not defined" "$TMP/logs/app.log"; then
  echo "--- QML warnings ---" >&2
  grep -iE "QML .*(error|warning)|TypeError|is not defined" "$TMP/logs/app.log" >&2 || true
fi
