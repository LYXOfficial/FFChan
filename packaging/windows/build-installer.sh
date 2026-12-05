#!/usr/bin/env bash
# Build the FFChan Windows installer (NSIS) from a deployed portable payload.
#
# Works with a native makensis (Linux packages) or with the official NSIS
# portable build under Wine (auto-downloaded once when neither is available).
#
#   packaging/windows/build-installer.sh \
#     --dist dist/FFChan-Windows-x64 --version v26.12.05.1 --arch x64
#
# The payload must come from packaging/windows/package.ps1 (FFChan.exe +
# windeployqt output, optionally ffmpeg/); this script only adds the wizard.
set -euo pipefail

script_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd -P)
nsis_version=3.11

die() { echo "installer: $*" >&2; exit 1; }
info() { echo "installer: $*"; }

usage() {
  cat <<'EOF'
Usage: build-installer.sh --dist <payload> [options]

  --dist <dir>        deployed portable payload (required)
  --version <v...>    release version, e.g. v26.12.05.1 (default: v.dev)
  --arch <arch>       x64 or arm64 (default: x64)
  --out <dir>         output directory (default: current directory)
  --makensis <path>   explicit makensis (native binary or Windows .exe via Wine)
  --no-ffmpeg         do not expose the optional bundled FFmpeg component
  -h, --help          this help
EOF
}

dist=""
version="v.dev"
arch="x64"
out_dir="$PWD"
makensis=""
no_ffmpeg=0

while (($#)); do
  case "$1" in
    --dist) dist=${2:?--dist needs a value}; shift 2 ;;
    --version) version=${2:?--version needs a value}; shift 2 ;;
    --arch) arch=${2:?--arch needs a value}; shift 2 ;;
    --out) out_dir=${2:?--out needs a value}; shift 2 ;;
    --makensis) makensis=${2:?--makensis needs a value}; shift 2 ;;
    --no-ffmpeg) no_ffmpeg=1; shift ;;
    -h|--help) usage; exit 0 ;;
    *) usage >&2; die "unknown option: $1" ;;
  esac
done

[[ -n "$dist" ]] || { usage >&2; die "--dist is required"; }
case "$arch" in x64|arm64) ;; *) die "--arch must be x64 or arm64" ;; esac

# ---------------------------------------------------------------------------
# Payload validation
# ---------------------------------------------------------------------------
[[ -d "$dist" ]] || die "payload directory not found: $dist"
dist=$(cd -- "$dist" && pwd -P)

for relative in FFChan.exe Qt6Core.dll platforms/qwindows.dll qml/QtQuick/qmldir; do
  [[ -e "$dist/$relative" ]] || die "payload is missing $relative (run packaging/windows/package.ps1 first)"
done

# A portable run leaves user settings next to the executable; never ship them.
for stale in ffchan_config.yaml ffchan_history.json; do
  [[ -e "$dist/$stale" ]] && die "refusing to package $stale; remove it from $dist first"
done

ffmpeg_present=0
if [[ $no_ffmpeg -eq 0 ]]; then
  if [[ -f "$dist/ffmpeg/ffmpeg.exe" ]]; then
    ffmpeg_present=1
  else
    info "no ffmpeg/ffmpeg.exe in the payload; the FFmpeg component will be hidden"
  fi
fi

# ---------------------------------------------------------------------------
# Version strings (NSIS needs four numeric components)
# ---------------------------------------------------------------------------
version_display=${version#v}
[[ -n "$version_display" ]] || version_display=dev

if [[ "$version_display" =~ ^([0-9]+)\.([0-9]+)\.([0-9]+)\.([0-9]+) ]]; then
  quad="$((10#${BASH_REMATCH[1]})).$((10#${BASH_REMATCH[2]})).$((10#${BASH_REMATCH[3]})).$((10#${BASH_REMATCH[4]}))"
elif [[ "$version_display" =~ ^([0-9]+)\.([0-9]+)\.([0-9]+) ]]; then
  quad="$((10#${BASH_REMATCH[1]})).$((10#${BASH_REMATCH[2]})).$((10#${BASH_REMATCH[3]})).0"
elif [[ "$version_display" =~ ^([0-9]+)$ ]]; then
  quad="$((10#${BASH_REMATCH[1]})).0.0.0"
else
  quad="0.0.0.0"
fi

# ---------------------------------------------------------------------------
# Locate makensis (or provision the portable compiler)
# ---------------------------------------------------------------------------
use_wine=0
if [[ -n "$makensis" ]]; then
  if [[ ! -e "$makensis" ]]; then
    resolved=$(command -v "$makensis" 2>/dev/null || true)
    [[ -n "$resolved" ]] || die "--makensis not found: $makensis"
    makensis=$resolved
  fi
  case "$makensis" in
    *.exe|*.EXE) use_wine=1 ;;
    *) [[ -x "$makensis" ]] || die "--makensis is not executable: $makensis" ;;
  esac
elif command -v makensis >/dev/null 2>&1; then
  makensis=$(command -v makensis)
elif command -v wine >/dev/null 2>&1; then
  cache="${XDG_CACHE_HOME:-$HOME/.cache}/ffchan-nsis"
  exe="$cache/nsis-$nsis_version/makensis.exe"
  if [[ ! -f "$exe" ]]; then
    info "downloading NSIS $nsis_version (portable, once)"
    mkdir -p "$cache"
    curl -fL --retry 2 -o "$cache/nsis.zip" \
      "https://downloads.sourceforge.net/project/nsis/NSIS%203/$nsis_version/nsis-$nsis_version.zip"
    unzip -q -o "$cache/nsis.zip" -d "$cache"
  fi
  [[ -f "$exe" ]] || die "could not provision makensis; install nsis or pass --makensis"
  makensis=$exe
  use_wine=1
else
  die "makensis not found and wine is unavailable; install nsis or pass --makensis"
fi
info "makensis: $makensis"

# ---------------------------------------------------------------------------
# Compile
# ---------------------------------------------------------------------------
mkdir -p "$out_dir"
out_dir=$(cd -- "$out_dir" && pwd -P)
out_file="$out_dir/FFChan-$version-windows-$arch-setup.exe"
script="$script_dir/installer.nsi"

if [[ $use_wine -eq 1 ]]; then
  command -v winepath >/dev/null 2>&1 || die "winepath not found (needed to pass paths to makensis.exe)"
  dist_arg=$(winepath -w "$dist")
  out_arg=$(winepath -w "$out_file")
  script_arg=$(winepath -w "$script")
else
  dist_arg=$dist
  out_arg=$out_file
  script_arg=$script
fi

info "compiling $out_file"
args=(
  -INPUTCHARSET UTF8
  "-DAPP_VERSION=$version"
  "-DAPP_VERSION_DISPLAY=$version_display"
  "-DAPP_VERSION_QUAD=$quad"
  "-DAPP_ARCH=$arch"
  "-DDIST_DIR=$dist_arg"
  "-DOUT_FILE=$out_arg"
  "-DFFMPEG_PRESENT=$ffmpeg_present"
  "$script_arg"
)

if [[ $use_wine -eq 1 ]]; then
  WINEDEBUG=-all wine "$makensis" "${args[@]}"
else
  "$makensis" "${args[@]}"
fi

[[ -f "$out_file" ]] || die "makensis reported success but $out_file is missing"
info "wrote $out_file ($(du -h "$out_file" | cut -f1))"
info "sha256 $(sha256sum "$out_file" | cut -d' ' -f1)"
