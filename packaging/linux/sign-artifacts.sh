#!/usr/bin/env bash
# Sign the release artifacts produced by packaging/linux/build-packages.sh, or
# generate and sign the release SHA256SUMS.txt.
#
# Default mode signs the package files in DIR:
#   *.deb          -> <file>.asc          (armored detached signature)
#   *.rpm          -> embedded signature  (rpmsign, from the rpm-sign package)
#   *.pkg.tar.zst  -> <file>.sig          (binary detached signature, pacman)
#   SHA256SUMS.txt -> SHA256SUMS.txt.asc  (when present)
# and exports the public key as ffchan-signing-key.asc.
#
# --checksums mode generates SHA256SUMS.txt for every regular file in DIR
# (except the checksum list and its signature), signs it, and exports the public
# key. The release/publish jobs use this; the package files themselves are
# already signed by the per-format build jobs.
#
# When FFCHAN_GPG_PRIVATE_KEY is empty, signing is skipped (exit 0) so forks,
# pull requests and local runs keep working; --checksums still writes an
# unsigned SHA256SUMS.txt in that case.
#
# Usage:
#   packaging/linux/sign-artifacts.sh [--checksums] [DIR]
#
# Environment:
#   FFCHAN_GPG_PRIVATE_KEY  ASCII-armored private key (CI secret)
#   FFCHAN_GPG_PASSPHRASE   optional key passphrase
#   FFCHAN_GPG_KEY_ID       optional key id (auto-detected from the keyring)
#   FFCHAN_GPG_HOMEDIR      optional keyring directory (default: temporary)
set -euo pipefail

DIR=""
MODE="packages"

while [[ $# -gt 0 ]]; do
  case "$1" in
    --checksums) MODE="checksums"; shift ;;
    -h | --help)
      sed -n '2,30p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'
      exit 0
      ;;
    -*)
      echo "sign-artifacts: unknown argument: $1" >&2
      exit 2
      ;;
    *)
      [[ -z "$DIR" ]] || { echo "sign-artifacts: only one directory is accepted" >&2; exit 2; }
      DIR="$1"
      shift
      ;;
  esac
done

DIR="${DIR:-dist}"
[[ -d "$DIR" ]] || { echo "sign-artifacts: directory not found: $DIR" >&2; exit 1; }
DIR="$(cd "$DIR" && pwd)"

note() { echo "sign-artifacts: $*" >&2; }
die() { echo "sign-artifacts: $*" >&2; exit 1; }

# SHA256SUMS.txt covers every release asset (Windows installers, Linux packages,
# signatures, public key, ...), excluding the checksum list itself and its
# signature. Bare file names keep `sha256sum -c` working from the download dir.
generate_checksums() {
  note "generating SHA256SUMS.txt in $DIR"
  (
    cd "$DIR"
    find . -maxdepth 1 -type f \
      ! -name 'SHA256SUMS.txt' \
      ! -name 'SHA256SUMS.txt.asc' \
      -printf '%f\0' \
      | LC_ALL=C sort -z \
      | xargs -0 -r sha256sum > SHA256SUMS.txt
  )
  [[ -s "$DIR/SHA256SUMS.txt" ]] || die "SHA256SUMS.txt is empty"
}

PRIVATE_KEY="${FFCHAN_GPG_PRIVATE_KEY:-}"
if [[ -z "$PRIVATE_KEY" ]]; then
  note "FFCHAN_GPG_PRIVATE_KEY is not set; skipping GPG signing"
  if [[ "$MODE" == "checksums" ]]; then
    generate_checksums
  fi
  exit 0
fi

command -v gpg >/dev/null 2>&1 || die "gpg is required for signing"
command -v sha256sum >/dev/null 2>&1 || die "sha256sum is required"

WORK_DIR="$(mktemp -d "${TMPDIR:-/tmp}/ffchan-sign.XXXXXX")"
cleanup() { rm -rf "$WORK_DIR"; }
trap cleanup EXIT

GNUPGHOME="${FFCHAN_GPG_HOMEDIR:-$WORK_DIR/gnupg}"
mkdir -p "$GNUPGHOME"
chmod 700 "$GNUPGHOME"
export GNUPGHOME

# Always drive gpg through loopback pinentry: CI has no TTY, and a missing
# passphrase must fail fast instead of opening a desktop pinentry dialog.
PASSPHRASE="${FFCHAN_GPG_PASSPHRASE:-}"
PASSFILE=""
GPG_PASS_ARGS=(--pinentry-mode loopback)
if [[ -n "$PASSPHRASE" ]]; then
  PASSFILE="$WORK_DIR/passphrase"
  printf '%s' "$PASSPHRASE" >"$PASSFILE"
  chmod 600 "$PASSFILE"
  GPG_PASS_ARGS+=(--passphrase-file "$PASSFILE")
fi

printf '%s\n' "$PRIVATE_KEY" \
  | gpg --batch --homedir "$GNUPGHOME" --import >/dev/null 2>&1 \
  || die "failed to import FFCHAN_GPG_PRIVATE_KEY"

KEY_ID="${FFCHAN_GPG_KEY_ID:-}"
if [[ -z "$KEY_ID" ]]; then
  KEY_ID="$(gpg --batch --homedir "$GNUPGHOME" --list-secret-keys --with-colons 2>/dev/null \
    | awk -F: '$1 == "sec" { print $5; exit }')"
fi
[[ -n "$KEY_ID" ]] || die "no secret key found in the imported keyring"
note "signing with key $KEY_ID"

export_public_key() {
  local out="$DIR/ffchan-signing-key.asc"
  gpg --batch --homedir "$GNUPGHOME" --armor --export "$KEY_ID" >"$out" \
    || die "failed to export the public key"
  [[ -s "$out" ]] || die "exported public key is empty"
  note "public key: $(basename "$out")"
}

refresh_sha256() {
  local file="$1" name
  name="$(basename "$file")"
  ( cd "$DIR" && sha256sum "$name" >"$name.sha256" )
}

sign_detached() {
  local file="$1" output="$2" armor="$3"
  local armor_args=()
  [[ "$armor" == "armor" ]] && armor_args=(--armor)
  gpg --batch --yes --homedir "$GNUPGHOME" "${GPG_PASS_ARGS[@]}" "${armor_args[@]}" \
    --local-user "$KEY_ID" --detach-sign --output "$output" "$file" \
    || die "failed to sign $(basename "$file")"
  gpg --batch --homedir "$GNUPGHOME" --verify "$output" "$file" >/dev/null 2>&1 \
    || die "signature verification failed for $(basename "$file")"
  note "signed $(basename "$file") -> $(basename "$output")"
}

sign_rpm() {
  local file="$1" extra="--batch --pinentry-mode loopback"
  command -v rpmsign >/dev/null 2>&1 \
    || die "rpmsign not found; install the rpm-sign package to sign .rpm files"
  if [[ -n "$PASSFILE" ]]; then
    extra+=" --passphrase-file $PASSFILE"
  fi
  rpmsign --addsign \
    --define "_gpg_name $KEY_ID" \
    --define "_gpg_path $GNUPGHOME" \
    --define "_gpg_sign_cmd_extra_args $extra" \
    "$file" >/dev/null 2>&1 \
    || die "failed to sign $(basename "$file")"

  # Verify against a throwaway rpm keyring so the build host's rpm database is
  # never touched. rpmkeys exists wherever rpmsign does.
  if command -v rpmkeys >/dev/null 2>&1; then
    local keysdb="$WORK_DIR/rpmkeys"
    mkdir -p "$keysdb"
    rpmkeys --dbpath "$keysdb" --import "$DIR/ffchan-signing-key.asc" >/dev/null 2>&1 || true
    rpmkeys --dbpath "$keysdb" --checksig "$file" >/dev/null 2>&1 \
      || die "rpm signature verification failed for $(basename "$file")"
  fi
  note "signed $(basename "$file") (embedded)"
}

sign_checksums() {
  [[ -f "$DIR/SHA256SUMS.txt" ]] || return 0
  sign_detached "$DIR/SHA256SUMS.txt" "$DIR/SHA256SUMS.txt.asc" armor
}

export_public_key

if [[ "$MODE" == "checksums" ]]; then
  generate_checksums
  sign_checksums
  exit 0
fi

signed_any=0
for f in "$DIR"/*.deb; do
  [[ -e "$f" ]] || continue
  sign_detached "$f" "$f.asc" armor
  refresh_sha256 "$f"
  signed_any=1
done
for f in "$DIR"/*.rpm; do
  [[ -e "$f" ]] || continue
  sign_rpm "$f"
  refresh_sha256 "$f"
  signed_any=1
done
for f in "$DIR"/*.pkg.tar.zst; do
  [[ -e "$f" ]] || continue
  sign_detached "$f" "$f.sig" binary
  refresh_sha256 "$f"
  signed_any=1
done
sign_checksums
if ((signed_any == 0)); then
  note "no .deb / .rpm / .pkg.tar.zst files found in $DIR"
fi
