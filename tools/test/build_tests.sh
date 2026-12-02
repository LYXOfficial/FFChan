#!/usr/bin/env bash
# Configure + build the test tree with a cross-process lock.
# Multiple agents/terminals can call this safely; ninja itself must not run
# concurrently in the same build directory.
#
# Usage: tools/test/build_tests.sh [ninja targets...]
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
BUILD="${FFCHAN_TEST_BUILD:-$ROOT/build-tests}"
LOCK="${TMPDIR:-/tmp}/ffchan-build-tests.lock"

exec 9>"$LOCK"
flock 9

if [[ ! -f "$BUILD/CMakeCache.txt" ]]; then
  cmake -B "$BUILD" -G Ninja \
    -DCMAKE_BUILD_TYPE=Debug \
    -DFFCHAN_BUILD_TESTS=ON \
    -DFFCHAN_ENABLE_LTO=OFF \
    -DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
    -DCMAKE_CXX_COMPILER_LAUNCHER=ccache \
    -DFETCHCONTENT_UPDATES_DISCONNECTED=ON \
    ${FFCHAN_QTAWESOME_SRC:+-DFETCHCONTENT_SOURCE_DIR_QTAWESOME="$FFCHAN_QTAWESOME_SRC"}
fi

# Allow both `build_tests.sh --target foo` and the shorter `build_tests.sh foo`.
if [[ $# -gt 0 && "${1}" != -* ]]; then
  cmake --build "$BUILD" --parallel "${JOBS:-12}" --target "$@"
else
  cmake --build "$BUILD" --parallel "${JOBS:-12}" "$@"
fi
