#!/usr/bin/env bash
# Round-6 isolated GUI session helpers (Linux, Xvfb + OpenGL).
#
# Every bash tool call runs in a fresh shell, so the session state is persisted
# to $R6_BASE/<stream>/session.env and reloaded with `gui_attach <stream>`.
#
# Quick start:
#   source /media/Coding/FFChan/.agents/r6-tools/gui_lib.sh
#   gui_start imgstream :111      # start Xvfb + app, write session.env
#   ...                            # (next bash call)
#   source .../gui_lib.sh && gui_attach imgstream
#   gui_shot 01-empty
#   gui_click 90 169
#   gui_pick_file 508 431 /path/to/file.png
#   gui_stop
#
# Coordinates are window-relative and match `import -window` screenshots of the
# main window 1:1. The Qt Widgets QFileDialog is driven by keyboard (Alt+N →
# filename edit) so it does not depend on rendered pixel geometry.

R6_ROOT="${R6_ROOT:-/media/Coding/FFChan}"
R6_BASE="${R6_BASE:-/media/Coding/.ffchan-tmp/r6}"
R6_BIN="${R6_BIN:-$R6_ROOT/build/src/FFChan}"

gui_note() { printf '[gui] %s\n' "$*" >&2; }

_gui_newest_window() {
  xdotool search --onlyvisible --pid "$GUI_PID" 2>/dev/null | sort -n | tail -1
}

_gui_main_window() {
  local candidate w
  for candidate in $(xdotool search --onlyvisible --pid "$GUI_PID" 2>/dev/null | sort -n); do
    w="$(xdotool getwindowgeometry --shell "$candidate" 2>/dev/null | sed -n 's/^WIDTH=//p')"
    if [[ -n "$w" ]] && (( w > 200 )); then
      echo "$candidate"
      return 0
    fi
  done
  return 1
}

gui_attach() {
  local stream="$1" f
  GUI_STREAM="$stream"
  f="$R6_BASE/$stream/session.env"
  if [[ -f "$f" ]]; then
    # shellcheck disable=SC1090
    source "$f"
  else
    gui_note "WARN: no session.env for $stream"
  fi
  GUI_DISP="${GUI_DISP:-:111}"
  GUI_DIR="${GUI_DIR:-$R6_BASE/$stream}"
  GUI_SHOTS="${GUI_SHOTS:-$R6_ROOT/.agents/screenshots/r6/$stream}"
  export DISPLAY="$GUI_DISP"
  export QT_QPA_PLATFORM=xcb
  export QT_QPA_PLATFORMTHEME=none
  export XDG_RUNTIME_DIR="$GUI_DIR/runtime"
  export XDG_CONFIG_HOME="$GUI_DIR/config"
  export FFCHAN_CONFIG_DIR="$GUI_DIR/work"
  mkdir -p "$GUI_SHOTS"
  if [[ -n "${GUI_PID:-}" ]] && ! kill -0 "$GUI_PID" 2>/dev/null; then
    gui_note "WARN: app pid $GUI_PID is not running"
  fi
}

_gui_save() {
  local f="$GUI_DIR/session.env"
  {
    printf 'GUI_STREAM=%q\n' "$GUI_STREAM"
    printf 'GUI_DISP=%q\n' "$GUI_DISP"
    printf 'GUI_DIR=%q\n' "$GUI_DIR"
    printf 'GUI_SHOTS=%q\n' "$GUI_SHOTS"
    printf 'GUI_PID=%q\n' "${GUI_PID:-}"
    printf 'GUI_WIN=%q\n' "${GUI_WIN:-}"
    printf 'GUI_XVFB_PID=%q\n' "${GUI_XVFB_PID:-}"
  } >"$f"
}

# gui_start <stream> <display> [geometry]
gui_start() {
  local stream="$1" disp="$2" geom="${3:-1600x1000x24}"
  GUI_STREAM="$stream"
  GUI_DISP="$disp"
  GUI_DIR="$R6_BASE/$stream"
  GUI_SHOTS="$R6_ROOT/.agents/screenshots/r6/$stream"
  mkdir -p "$GUI_DIR/config" "$GUI_DIR/runtime" "$GUI_DIR/work" "$GUI_SHOTS" "$GUI_DIR/logs"
  chmod 700 "$GUI_DIR/runtime"
  [[ -f "$R6_ROOT/ffchan_config.yaml" ]] && cp -f "$R6_ROOT/ffchan_config.yaml" "$GUI_DIR/work/" 2>/dev/null

  if xdpyinfo -display "$disp" >/dev/null 2>&1; then
    gui_note "ERROR: display $disp already in use"
    return 1
  fi
  Xvfb "$disp" -screen 0 "$geom" -nolisten tcp >"$GUI_DIR/logs/xvfb.log" 2>&1 &
  GUI_XVFB_PID=$!
  local i
  for i in $(seq 1 100); do
    xdpyinfo -display "$disp" >/dev/null 2>&1 && break
    sleep 0.1
  done
  xdpyinfo -display "$disp" >/dev/null 2>&1 || { gui_note "ERROR: Xvfb failed"; return 1; }

  # shellcheck disable=SC1091
  source "$R6_ROOT/tests/support/quiet-audio.env"
  export DISPLAY="$disp"
  export QT_QPA_PLATFORM=xcb
  export QT_QPA_PLATFORMTHEME=none
  export QT_FORCE_STDERR_LOGGING=1
  export XDG_RUNTIME_DIR="$GUI_DIR/runtime"
  export XDG_CONFIG_HOME="$GUI_DIR/config"
  export FFCHAN_CONFIG_DIR="$GUI_DIR/work"
  export TMPDIR="${TMPDIR:-/media/Coding/.ffchan-tmp}"
  unset WAYLAND_DISPLAY DBUS_SESSION_BUS_ADDRESS XDG_CURRENT_DESKTOP QT_QPA_PLATFORM_PLUGIN_PATH
  unset QT_QUICK_BACKEND

  ( cd "$GUI_DIR/work" && exec "$R6_BIN" >>"$GUI_DIR/logs/app.log" 2>&1 ) &
  GUI_PID=$!
  local tries
  GUI_WIN=""
  for tries in $(seq 1 200); do
    GUI_WIN="$(_gui_main_window)" && break
    kill -0 "$GUI_PID" 2>/dev/null || { gui_note "ERROR: app exited early"; tail -20 "$GUI_DIR/logs/app.log" >&2; return 1; }
    sleep 0.1
  done
  [[ -n "$GUI_WIN" ]] || { gui_note "ERROR: no window"; return 1; }
  xdotool windowfocus "$GUI_WIN" 2>/dev/null || true
  sleep 2
  _gui_save
  gui_note "started $stream pid=$GUI_PID win=$GUI_WIN display=$disp"
}

gui_stop() {
  local mode="${1:-normal}"
  [[ -z "${GUI_PID:-}" ]] && gui_attach "${GUI_STREAM:?}" 2>/dev/null
  if [[ -n "${GUI_PID:-}" ]] && kill -0 "$GUI_PID" 2>/dev/null; then
    if [[ "$mode" == "kill" ]]; then
      kill -9 "$GUI_PID" 2>/dev/null
    else
      kill "$GUI_PID" 2>/dev/null
      local i
      for i in $(seq 1 40); do kill -0 "$GUI_PID" 2>/dev/null || break; sleep 0.1; done
      kill -9 "$GUI_PID" 2>/dev/null
    fi
    wait "$GUI_PID" 2>/dev/null
  fi
  if [[ -n "${GUI_XVFB_PID:-}" ]] && kill -0 "$GUI_XVFB_PID" 2>/dev/null; then
    kill "$GUI_XVFB_PID" 2>/dev/null
    wait "$GUI_XVFB_PID" 2>/dev/null
  fi
  _gui_save 2>/dev/null
  gui_note "stopped ${GUI_STREAM:-?}"
}

gui_shot() {
  local name="$1" win="${2:-$GUI_WIN}"
  local out="$GUI_SHOTS/$name.png"
  import -display "$GUI_DISP" -window "$win" "$out"
  printf '%s\n' "$out"
}

gui_click() {
  local x="$1" y="$2" delay="${3:-0.6}"
  xdotool mousemove --window "$GUI_WIN" "$x" "$y" click 1
  sleep "$delay"
}

gui_click_shot() {
  local x="$1" y="$2" name="$3" delay="${4:-0.8}"
  gui_click "$x" "$y" "$delay"
  gui_shot "$name"
}

gui_key() {
  xdotool key --window "$GUI_WIN" "$@"
  sleep 0.3
}

gui_type() {
  xdotool type --window "$GUI_WIN" --delay 4 "$1"
  sleep 0.3
}

gui_focus() { xdotool windowfocus "$1" 2>/dev/null || true; }

gui_dialogs() {
  local w
  for w in $(xdotool search --onlyvisible --pid "$GUI_PID" 2>/dev/null | sort -n); do
    [[ "$w" == "$GUI_WIN" ]] && continue
    echo "$w"
  done
}

gui_wait_dialog() {
  local timeout="${1:-8}" i dlg=""
  for i in $(seq 1 "$((timeout * 10))"); do
    dlg="$(gui_dialogs | tail -1)"
    [[ -n "$dlg" ]] && { echo "$dlg"; return 0; }
    sleep 0.1
  done
  return 1
}

# gui_dialog_focus_name: focus the QFileDialog filename edit via its mnemonic.
# Qt's dialog labels the edit "文件名称(&N)" (zh) / "File &name:" (en); Alt+N
# works for both shipped locales. Returns non-zero if the dialog vanished.
_gui_focus_filename_edit() {
  local dlg="$1"
  xdotool key --window "$dlg" alt+n 2>/dev/null || return 1
  sleep 0.3
  return 0
}

# gui_pick_file <browse_x> <browse_y> <abs_path> [pre_delay]
gui_pick_file() {
  local bx="$1" by="$2" file="$3" pre="${4:-1.5}" dlg before after
  before="$(gui_dialogs)"
  gui_click "$bx" "$by" "$pre"
  after="$(gui_dialogs)"
  dlg="$(comm -13 <(printf '%s\n' "$before") <(printf '%s\n' "$after") | tail -1 || true)"
  [[ -z "$dlg" ]] && dlg="$(gui_dialogs | tail -1)"
  if [[ -z "$dlg" ]]; then
    gui_note "ERROR: no file dialog after ($bx,$by)"
    return 1
  fi
  gui_focus "$dlg"
  sleep 0.4
  # Keyboard-only: Alt+N focuses the file-name edit in both locales, then the
  # absolute path can be typed and accepted with Return.
  _gui_focus_filename_edit "$dlg" || { gui_note "ERROR: dialog gone"; return 1; }
  xdotool key --window "$dlg" ctrl+a 2>/dev/null || true
  sleep 0.15
  xdotool type --window "$dlg" --delay 2 "$file" 2>/dev/null || { gui_note "ERROR: typing"; return 1; }
  sleep 0.4
  xdotool key --window "$dlg" Return 2>/dev/null || true
  sleep 2.2
  if xdotool search --onlyvisible --pid "$GUI_PID" 2>/dev/null | grep -qx "$dlg"; then
    xdotool key --window "$dlg" Return 2>/dev/null || true
    sleep 1.4
    if xdotool search --onlyvisible --pid "$GUI_PID" 2>/dev/null | grep -qx "$dlg"; then
      gui_note "ERROR: dialog did not accept $file"
      xdotool key --window "$dlg" Escape 2>/dev/null || true
      sleep 0.5
      return 1
    fi
  fi
  gui_note "picked $file"
  return 0
}

# gui_dialog_click <dlg> <x> <y> [delay] -- pixel click inside a Qt widget
# dialog using its own geometry (validated against screenshots).
gui_dialog_click() {
  local dlg="$1" x="$2" y="$3" delay="${4:-0.5}"
  xdotool mousemove --window "$dlg" "$x" "$y" click 1
  sleep "$delay"
}

gui_resize() { xdotool windowsize "$GUI_WIN" "$1" "$2"; sleep 1.2; }

gui_seed_assets() {
  mkdir -p "$GUI_DIR/work/assets"
  cp -f "$R6_BASE/assets/"* "$GUI_DIR/work/assets/" 2>/dev/null
  gui_note "assets seeded: $(ls "$GUI_DIR/work/assets" | wc -l) files in $GUI_DIR/work/assets"
}

# gui_wait_file <path> [timeout_s]
gui_wait_file() {
  local f="$1" timeout="${2:-60}" i last=-1 size=-1
  for i in $(seq 1 "$((timeout * 5))"); do
    if [[ -f "$f" ]]; then
      size="$(stat -c %s "$f" 2>/dev/null || echo 0)"
      if [[ "$size" == "$last" && "$size" -gt 0 ]]; then
        echo "$f ($size bytes)"
        return 0
      fi
      last="$size"
    fi
    sleep 0.2
  done
  [[ -f "$f" ]] && { echo "$f (timeout, $size bytes)"; return 0; }
  gui_note "ERROR: file never appeared: $f"
  return 1
}
