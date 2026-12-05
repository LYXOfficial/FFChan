#!/usr/bin/env bash
#
# tests/win/shell_handler_test.sh
#
# Builds FFChanShell.dll, a stub FFChan.exe and the Win32 test host with the
# MinGW-w64 cross compiler, then runs the host inside a PRIVATE Wine prefix.
#
# Only used on the Linux development host; it never touches the user's real
# Wine prefix or the repository's build* directories.
#
# Usage: bash tests/win/shell_handler_test.sh
#
# Environment:
#   CXX  MinGW-w64 C++ compiler to use (default: x86_64-w64-mingw32-g++)

set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
TMP_ROOT="/media/Coding/.ffchan-tmp"
WORK_DIR="$TMP_ROOT/win-test"
WINEPREFIX_DIR="$TMP_ROOT/wineprefix"
CXX="${CXX:-x86_64-w64-mingw32-g++}"

CLSID="{7C3F9A52-41D8-4E6B-B2A7-5F0E8C1D9B34}"
TITLES_KEY="HKCU\\Software\\Classes\\CLSID\\${CLSID}\\Titles"
LOCALIZED_TITLE="Localized Open"

if ! command -v "$CXX" >/dev/null 2>&1; then
  echo "SKIP: $CXX is not installed; cannot build the Windows shell-handler test"
  exit 0
fi
if ! command -v wine >/dev/null 2>&1; then
  echo "SKIP: wine is not installed; cannot run the Windows shell-handler test"
  exit 0
fi

export WINEPREFIX="$WINEPREFIX_DIR"
export WINEDEBUG="-all"
export WINEDLLOVERRIDES="mscoree,mshtml="

WINE_READY=0
cleanup() {
  local status=$?
  set +e
  if [ "$WINE_READY" -eq 1 ]; then
    # Remove the localized title again so the prefix is left as we found it.
    wine reg delete "$TITLES_KEY" /f >/dev/null 2>&1
    if command -v wineserver >/dev/null 2>&1; then
      wineserver -k >/dev/null 2>&1
    fi
  fi
  rm -rf "$WORK_DIR"
  exit "$status"
}
trap cleanup EXIT

echo "=============================================================="
echo " FFChanShell.dll Wine contract test"
echo "=============================================================="
echo "  repo         : $REPO_ROOT"
echo "  work dir     : $WORK_DIR"
echo "  wine prefix  : $WINEPREFIX_DIR"
echo "  compiler     : $CXX"
echo

mkdir -p "$TMP_ROOT" "$WORK_DIR"

# ---------------------------------------------------------------------------
# Build everything (single compile jobs, static runtimes: no DLL dependencies)
# ---------------------------------------------------------------------------
echo "== [1/5] building FFChanShell.dll =="
"$CXX" -std=c++17 -O2 -Wall -Wextra -fno-exceptions -fno-rtti -s -shared \
  -o "$WORK_DIR/FFChanShell.dll" \
  "$REPO_ROOT/src/shell/FFChanShell.cpp" \
  -lole32 -lshell32 -ladvapi32 -static -static-libgcc -static-libstdc++

echo "== [2/5] building stub FFChan.exe =="
"$CXX" -std=c++17 -O2 -Wall -Wextra -fno-exceptions -fno-rtti -s \
  -o "$WORK_DIR/FFChan.exe" \
  "$REPO_ROOT/tests/win/StubFFChan.cpp" \
  -static -static-libgcc -static-libstdc++

echo "== [3/5] building ShellHandlerHost.exe =="
"$CXX" -std=c++17 -O2 -Wall -Wextra -fno-exceptions -fno-rtti -s \
  -o "$WORK_DIR/ShellHandlerHost.exe" \
  "$REPO_ROOT/tests/win/ShellHandlerHost.cpp" \
  -I "$REPO_ROOT/src/shell" \
  -lole32 -lshell32 -ladvapi32 -luser32 -luuid \
  -static -static-libgcc -static-libstdc++

# ---------------------------------------------------------------------------
# Private Wine prefix
# ---------------------------------------------------------------------------
echo "== [4/5] preparing a private Wine prefix =="
if [ ! -d "$WINEPREFIX_DIR" ]; then
  if command -v wineboot >/dev/null 2>&1; then
    # First run creates the prefix; warnings about a missing display are fine.
    wineboot -u >/dev/null 2>&1 || true
  fi
fi
WINE_READY=1
# Make sure no localized title lingers from an interrupted earlier run.
wine reg delete "$TITLES_KEY" /f >/dev/null 2>&1 || true

# ---------------------------------------------------------------------------
# Full contract suite (no Titles registry value -> English fallback titles)
# ---------------------------------------------------------------------------
run_host() {
  local label="$1"
  shift
  local log="$WORK_DIR/$label.log"
  local status=0
  FFCHAN_TEST_OUT="shellhost-out.txt" wine "$WORK_DIR/ShellHandlerHost.exe" "$@" \
    >"$log" 2>&1 || status=$?
  cat "$log"
  return "$status"
}

echo "== [5/5] running the contract suite =="
echo
echo "-- phase 1: DLL / single-command / invoke contract (English fallback title) --"
full_status=0
run_host full || full_status=$?

echo
echo "-- phase 2: localized title via wine reg add --"
if wine reg add "$TITLES_KEY" /v open /t REG_SZ /d "$LOCALIZED_TITLE" /f >/dev/null 2>&1; then
  echo "  added open = \"$LOCALIZED_TITLE\""
else
  echo "FAIL: wine reg add could not write the localized title" >&2
  exit 1
fi
localized_status=0
run_host localized --localized || localized_status=$?

# ---------------------------------------------------------------------------
# Summary
# ---------------------------------------------------------------------------
pass_lines=$(cat "$WORK_DIR"/full.log "$WORK_DIR"/localized.log 2>/dev/null | grep -c '^PASS ' || true)
fail_lines=$(cat "$WORK_DIR"/full.log "$WORK_DIR"/localized.log 2>/dev/null | grep -c '^FAIL ' || true)
pass_lines=${pass_lines:-0}
fail_lines=${fail_lines:-0}

echo
echo "=============================================================="
echo " SUMMARY"
echo "=============================================================="
echo "  PASS lines : $pass_lines"
echo "  FAIL lines : $fail_lines"
if [ "$full_status" -eq 0 ]; then
  echo "  full contract suite  : PASS"
else
  echo "  full contract suite  : FAIL (exit $full_status) -- see the FAIL lines above"
fi
if [ "$localized_status" -eq 0 ]; then
  echo "  localized title test : PASS"
else
  echo "  localized title test : FAIL (exit $localized_status)"
fi
if [ "$full_status" -eq 0 ] && [ "$localized_status" -eq 0 ]; then
  echo "RESULT: ALL TESTS PASSED"
  exit 0
fi
echo "RESULT: TESTS FAILED"
exit 1
