#!/usr/bin/env bash
# Move pre-YAML FFChan settings leftovers out of the user config directory.
#
# Old builds used QSettings, which wrote a redundant FFChan.ini / FFChan.conf
# outside the portable data directory (and early probe/test runs wrote *.conf
# under Qt's "Unknown Organization" fallback). Current builds store settings
# only in ffchan_config.yaml via the in-memory SettingsStore, so these files are
# dead weight. This script moves them into a timestamped backup folder instead
# of deleting them, so nothing is lost.
#
# Usage: tools/clean-config-artifacts.sh [--dry-run]
set -euo pipefail

dry_run=0
if [[ "${1:-}" == "--dry-run" ]]; then
  dry_run=1
fi

config_root="${XDG_CONFIG_HOME:-$HOME/.config}"
backup_root="$config_root/FFChan/legacy-backup-$(date +%Y%m%d-%H%M%S)"
moved=0

move_one() {
  local src="$1"
  [[ -e "$src" ]] || return 0
  if [[ "$dry_run" == "1" ]]; then
    echo "would move: $src"
  else
    mkdir -p "$backup_root"
    mv -- "$src" "$backup_root/"
    echo "moved: $src"
  fi
  moved=$((moved + 1))
}

# 1. Stale QSettings copies next to the FFChan config directory.
for f in "$config_root"/FFChan/*.ini "$config_root"/FFChan/*.conf; do
  [[ -e "$f" ]] || continue
  move_one "$f"
done

# 2. Early probe/test runs that used Qt's "Unknown Organization" fallback.
if [[ -d "$config_root/Unknown Organization" ]]; then
  for f in "$config_root/Unknown Organization"/ffchan*.conf \
           "$config_root/Unknown Organization"/tst_*.conf; do
    [[ -e "$f" ]] || continue
    move_one "$f"
  done
fi

if [[ "$dry_run" == "1" ]]; then
  echo "dry-run: $moved file(s) would be moved"
else
  echo "done: $moved file(s) moved to ${backup_root}"
fi
