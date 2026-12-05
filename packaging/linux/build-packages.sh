#!/usr/bin/env bash
# Build Linux distribution packages (deb / rpm / pacman) for FFChan.
#
# These are *native* distribution packages: they link the distribution Qt 6 and
# expect the distribution FFmpeg instead of bundling a runtime. Build them
# inside the target distribution (see .github/workflows/packages.yml) so the
# binary never raises the glibc/Qt floor above what that distribution ships.
#
# Usage:
#   packaging/linux/build-packages.sh \
#       --build-dir build \
#       --version v26.12.05.1 \
#       --format all \
#       --output dist
#
# Options:
#   --build-dir DIR   Configured CMake build tree to install from (default: build)
#   --version VER     Package version (default: tools/version.sh output)
#   --format FMT      deb | rpm | archlinux | all | auto (default: auto)
#   --output DIR      Directory for the generated packages (default: dist)
#   --arch ARCH       amd64 | arm64 (default: host architecture)
#   --nfpm PATH       Use this nfpm binary instead of PATH/auto-download
#   --no-verify       Skip post-build metadata/version checks
#   -h, --help        Show this help
#
# Environment overrides:
#   NFPM_VERSION        nfpm version to download (default: 2.49.0)
#   NFPM_CACHE          nfpm download cache (default: ~/.cache/ffchan-nfpm)
#   NFPM_BIN            nfpm binary to use (same as --nfpm)
#   NFPM_SKIP_CHECKSUM  set to 1 to skip the release checksum verification
#
# The package payload comes from `cmake --install`, so the CMake install rules
# (CMakeLists.txt / src/CMakeLists.txt) are the single source of truth for the
# installed file set. Keep packaging/linux/nfpm.yaml in sync if files move.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"

BUILD_DIR="$ROOT/build"
VERSION=""
FORMAT="auto"
OUTPUT_DIR="$ROOT/dist"
TARGET_ARCH=""
NFPM_BIN_ARG=""
VERIFY=1
STAGE=""

NFPM_VERSION="${NFPM_VERSION:-2.49.0}"
NFPM_CACHE="${NFPM_CACHE:-${XDG_CACHE_HOME:-$HOME/.cache}/ffchan-nfpm}"

die() { echo "build-packages: $*" >&2; exit 1; }
note() { echo "build-packages: $*" >&2; }

usage() {
  sed -n '2,30p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'
}

cleanup() {
  if [[ -n "$STAGE" && -d "$STAGE" ]]; then
    rm -rf "$STAGE"
  fi
}
trap cleanup EXIT

while [[ $# -gt 0 ]]; do
  case "$1" in
    --build-dir) BUILD_DIR="${2:?}"; shift 2 ;;
    --version) VERSION="${2:?}"; shift 2 ;;
    --format) FORMAT="${2:?}"; shift 2 ;;
    --output) OUTPUT_DIR="${2:?}"; shift 2 ;;
    --arch) TARGET_ARCH="${2:?}"; shift 2 ;;
    --nfpm) NFPM_BIN_ARG="${2:?}"; shift 2 ;;
    --no-verify) VERIFY=0; shift ;;
    -h | --help) usage; exit 0 ;;
    *) die "unknown argument: $1 (try --help)" ;;
  esac
done

case "$FORMAT" in
  deb | rpm | archlinux | all | auto) ;;
  *) die "unsupported --format '$FORMAT' (deb, rpm, archlinux, all or auto)" ;;
esac

# Local users normally want the package format of the distribution they are
# running; CI always passes an explicit --format.
detect_format() {
  local id="" like=""
  if [[ -r /etc/os-release ]]; then
    id="$(set +u; . /etc/os-release 2>/dev/null; printf '%s' "${ID:-}")"
    like="$(set +u; . /etc/os-release 2>/dev/null; printf '%s' "${ID_LIKE:-}")"
  fi
  case "$id $like" in
    *debian* | *ubuntu*) printf 'deb\n' ;;
    *fedora* | *rhel* | *centos*) printf 'rpm\n' ;;
    *arch*) printf 'archlinux\n' ;;
    *) printf 'all\n' ;;
  esac
}
if [[ "$FORMAT" == "auto" ]]; then
  FORMAT="$(detect_format)"
  note "auto-detected package format: $FORMAT"
fi

host_arch() {
  case "$(uname -m)" in
    x86_64 | amd64) printf 'amd64\n' ;;
    aarch64 | arm64) printf 'arm64\n' ;;
    *) die "unsupported host architecture: $(uname -m)" ;;
  esac
}

# RPM and pacman call the architectures x86_64 / aarch64.
native_arch() {
  case "$1" in
    amd64) printf 'x86_64\n' ;;
    arm64) printf 'aarch64\n' ;;
    *) die "unsupported package architecture: $1" ;;
  esac
}

[[ -n "$TARGET_ARCH" ]] || TARGET_ARCH="$(host_arch)"
native_arch "$TARGET_ARCH" >/dev/null

[[ -n "$VERSION" ]] || VERSION="$(bash "$ROOT/tools/version.sh")"

# Debian versions must start with a digit, RPM versions cannot contain '-', and
# pacman pkgver cannot contain '-' either (it is the pkgrel separator). Local
# builds use "v.dev", which every packager rejects, so map anything that does
# not start with a digit to 0.0.0.<rest>.
sanitize_version() {
  local v="$1"
  v="${v#v}"
  v="${v//-/.}"
  v="$(printf '%s' "$v" | sed -E 's/[^0-9A-Za-z.+~]+/./g; s/^\.+//; s/\.+$//')"
  [[ -n "$v" ]] || die "package version is empty"
  if [[ ! "$v" =~ ^[0-9] ]]; then
    v="0.0.0.$v"
  fi
  printf '%s\n' "$v"
}
PKG_VERSION="$(sanitize_version "$VERSION")"

if [[ ! -d "$BUILD_DIR" ]]; then
  die "build directory not found: $BUILD_DIR (configure and build first)"
fi
BUILD_DIR="$(cd "$BUILD_DIR" && pwd)"
[[ -x "$BUILD_DIR/src/FFChan" ]] || die "no FFChan binary in $BUILD_DIR (build it first)"

mkdir -p "$OUTPUT_DIR"
OUTPUT_DIR="$(cd "$OUTPUT_DIR" && pwd)"

command -v cmake >/dev/null 2>&1 || die "cmake is required"
if ((VERIFY)); then
  command -v sha256sum >/dev/null 2>&1 || die "sha256sum is required (use --no-verify to skip)"
fi

nfpm_asset_arch() {
  case "$1" in
    amd64) printf 'x86_64\n' ;;
    arm64) printf 'arm64\n' ;;
    *) die "unsupported architecture for the nfpm download: $1" ;;
  esac
}

download_nfpm() {
  local asset_arch archive url checksums expected
  asset_arch="$(nfpm_asset_arch "$TARGET_ARCH")"
  archive="$NFPM_CACHE/nfpm_${NFPM_VERSION}_Linux_${asset_arch}.tar.gz"
  url="https://github.com/goreleaser/nfpm/releases/download/v${NFPM_VERSION}/$(basename "$archive")"
  mkdir -p "$NFPM_CACHE"

  if [[ ! -x "$NFPM_CACHE/nfpm" || ! -f "$archive" ]]; then
    note "downloading nfpm ${NFPM_VERSION} (${asset_arch})"
    curl -fsSL --retry 3 --connect-timeout 20 -o "$archive.part" "$url" \
      || die "failed to download $url"
    mv "$archive.part" "$archive"
  fi

  if [[ "${NFPM_SKIP_CHECKSUM:-0}" != "1" ]]; then
    checksums="$NFPM_CACHE/checksums-${NFPM_VERSION}.txt"
    if [[ ! -f "$checksums" ]]; then
      curl -fsSL --retry 3 --connect-timeout 20 -o "$checksums.part" \
        "https://github.com/goreleaser/nfpm/releases/download/v${NFPM_VERSION}/checksums.txt" \
        || die "failed to download the nfpm checksums.txt"
      mv "$checksums.part" "$checksums"
    fi
    expected="$(awk -v f="$(basename "$archive")" '$2 == f { print $1; exit }' "$checksums")"
    [[ -n "$expected" ]] || die "no checksum for $(basename "$archive") in nfpm checksums.txt"
    printf '%s  %s\n' "$expected" "$archive" | sha256sum -c - >/dev/null \
      || die "nfpm archive checksum mismatch"
  fi

  if [[ ! -x "$NFPM_CACHE/nfpm" ]]; then
    tar -xzf "$archive" -C "$NFPM_CACHE" nfpm || die "failed to extract nfpm"
    chmod +x "$NFPM_CACHE/nfpm"
  fi
  printf '%s\n' "$NFPM_CACHE/nfpm"
}

NFPM=""
if [[ -n "$NFPM_BIN_ARG" ]]; then
  [[ -x "$NFPM_BIN_ARG" ]] || die "--nfpm must point at an executable file"
  NFPM="$NFPM_BIN_ARG"
elif [[ -n "${NFPM_BIN:-}" && -x "${NFPM_BIN:-}" ]]; then
  NFPM="$NFPM_BIN"
elif command -v nfpm >/dev/null 2>&1; then
  NFPM="$(command -v nfpm)"
else
  NFPM="$(download_nfpm)"
fi
"$NFPM" --version >/dev/null 2>&1 || die "nfpm does not run: $NFPM"

note "staging install tree from $BUILD_DIR"
STAGE="$(mktemp -d "${TMPDIR:-/tmp}/ffchan-pkg.XXXXXX")"
DESTDIR="$STAGE" cmake --install "$BUILD_DIR" --prefix /usr >/dev/null
for f in \
  usr/bin/FFChan \
  usr/share/applications/ffchan.desktop \
  usr/share/icons/hicolor/128x128/apps/ffchan.png \
  usr/share/doc/ffchan/LICENSE.md; do
  [[ -e "$STAGE/$f" ]] || die "cmake --install did not stage $f; re-run the CMake configure step (install rules were added in this revision)"
done

# The verification helpers capture the tool output first instead of piping it
# into `grep -q`: with `set -o pipefail`, grep exiting early can make the
# producer die from SIGPIPE and fail the pipeline even though the match worked.
verify_deb() {
  local pkg="$1" name version deps contents
  if ! command -v dpkg-deb >/dev/null 2>&1; then
    note "dpkg-deb not available; skipping deb metadata checks"
    return 0
  fi
  name="$(dpkg-deb --field "$pkg" Package)"
  version="$(dpkg-deb --field "$pkg" Version)"
  deps="$(dpkg-deb --field "$pkg" Depends)"
  contents="$(dpkg-deb --contents "$pkg")"
  [[ "$name" == "ffchan" ]] || die "unexpected deb package name: $name"
  [[ "$version" == "$PKG_VERSION-1" ]] || die "unexpected deb version: $version"
  grep -q 'libqt6core6t64' <<<"$deps" \
    || die "deb Depends lost the Qt dependency list"
  grep -q './usr/bin/FFChan$' <<<"$contents" \
    || die "deb payload is missing /usr/bin/FFChan"
}

verify_rpm() {
  local pkg="$1" meta files requires
  if ! command -v rpm >/dev/null 2>&1; then
    note "rpm not available; skipping rpm metadata checks"
    return 0
  fi
  meta="$(rpm -qp --qf '%{NAME}-%{VERSION}-%{RELEASE}' "$pkg" 2>/dev/null)"
  files="$(rpm -qpl "$pkg" 2>/dev/null)"
  requires="$(rpm -qpR "$pkg" 2>/dev/null)"
  [[ "$meta" == "ffchan-$PKG_VERSION-1" ]] || die "unexpected rpm name/version: $meta"
  grep -qx '/usr/bin/FFChan' <<<"$files" \
    || die "rpm payload is missing /usr/bin/FFChan"
  grep -qx 'qt6-qtbase' <<<"$requires" \
    || die "rpm Requires lost the Qt dependency list"
}

verify_archlinux() {
  local pkg="$1" pkginfo files
  if ! command -v bsdtar >/dev/null 2>&1; then
    note "bsdtar not available; skipping pacman metadata checks"
    return 0
  fi
  pkginfo="$(bsdtar -xOf "$pkg" .PKGINFO)"
  files="$(bsdtar -tf "$pkg")"
  grep -qx 'pkgname = ffchan' <<<"$pkginfo" \
    || die "unexpected pacman package name"
  grep -qx "pkgver = $PKG_VERSION-1" <<<"$pkginfo" \
    || die "unexpected pacman pkgver"
  grep -qx 'depend = qt6-base' <<<"$pkginfo" \
    || die "pacman depends lost the Qt dependency list"
  grep -qx 'usr/bin/FFChan' <<<"$files" \
    || die "pacman payload is missing usr/bin/FFChan"
}

package_name() {
  local fmt="$1"
  case "$fmt" in
    deb) printf 'ffchan_%s-1_%s.deb\n' "$PKG_VERSION" "$TARGET_ARCH" ;;
    rpm) printf 'ffchan-%s-1.%s.rpm\n' "$PKG_VERSION" "$(native_arch "$TARGET_ARCH")" ;;
    archlinux) printf 'ffchan-%s-1-%s.pkg.tar.zst\n' "$PKG_VERSION" "$(native_arch "$TARGET_ARCH")" ;;
    *) die "unknown format: $fmt" ;;
  esac
}

build_one() {
  local fmt="$1" name target
  name="$(package_name "$fmt")"
  target="$OUTPUT_DIR/$name"
  rm -f "$target" "$target.sha256"

  PKG_ARCH="$TARGET_ARCH" PKG_VERSION="$PKG_VERSION" PKG_STAGE="$STAGE" \
    "$NFPM" package -f "$ROOT/packaging/linux/nfpm.yaml" -p "$fmt" -t "$target" >/dev/null
  [[ -f "$target" ]] || die "nfpm did not produce $target"

  if ((VERIFY)); then
    case "$fmt" in
      deb) verify_deb "$target" ;;
      rpm) verify_rpm "$target" ;;
      archlinux) verify_archlinux "$target" ;;
    esac
    ( cd "$OUTPUT_DIR" && sha256sum "$name" >"$name.sha256" )
  fi

  note "created $name ($(du -h "$target" | cut -f1))"
  if ((VERIFY)); then
    note "sha256 $(cut -d' ' -f1 "$OUTPUT_DIR/$name.sha256")"
  fi
}

# `all` builds every format from one build tree. It is only correct when the
# binary was built on a distribution that all three package definitions target
# (i.e. not something you want to publish), so CI passes one --format per job.
case "$FORMAT" in
  all)
    build_one deb
    build_one rpm
    build_one archlinux
    ;;
  *)
    build_one "$FORMAT"
    ;;
esac

note "packages are in $OUTPUT_DIR"
