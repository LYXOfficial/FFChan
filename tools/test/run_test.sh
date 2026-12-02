#!/usr/bin/env bash
# Run one or more CTest tests by name regex.
# Usage: tools/test/run_test.sh tst_ffmpeg_service
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
BUILD="${FFCHAN_TEST_BUILD:-$ROOT/build-tests}"
cd "$ROOT"
ctest --test-dir "$BUILD" --output-on-failure -R "${1:?test name regex required}" "${@:2}"
