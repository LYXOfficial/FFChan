#!/usr/bin/env bash
# Print the deploy version in vYY.MM.DD.N form: date of HEAD + nth commit that
# day in the current branch history. Local/dev builds should keep v.dev.
set -euo pipefail

if ! git rev-parse --is-inside-work-tree >/dev/null 2>&1; then
  printf 'v.dev\n'
  exit 0
fi

tz="$(git show -s --format=%cd --date=format:%z HEAD)"
day="$(git show -s --format=%cd --date=format:%Y-%m-%d HEAD)"
stamp="$(git show -s --format=%cd --date=format:%y.%m.%d HEAD)"
n="$(git rev-list --count --since="${day} 00:00:00 ${tz}" --until="${day} 23:59:59 ${tz}" HEAD 2>/dev/null || true)"
case "$n" in
  ''|*[!0-9]*) n=1 ;;
esac
[ "$n" -ge 1 ] 2>/dev/null || n=1
printf 'v%s.%s\n' "$stamp" "$n"
