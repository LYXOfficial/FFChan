#!/usr/bin/env bash
# Build a self-contained Linux AppImage for FFChan.
#
# The AppDir bundles the Qt runtime (including the QML imports FFChan needs),
# the FFmpeg/FFprobe executables and the shared libraries they link against,
# so the resulting .AppImage runs on a clean distribution without Qt or FFmpeg.
#
# Usage:
#   packaging/linux/build-appimage.sh --binary build/src/FFChan \
#       --version v26.12.03.5 --name FFChan-nightly-linux-x64 --output dist
#
# Environment overrides:
#   FFCHAN_APPIMAGE_CACHE  tool cache (default: ~/.cache/ffchan-appimage)
#   APPIMAGE_COMPRESSION   squashfs compression (zstd only; default: zstd)
#   QMAKE                  qmake used by linuxdeploy-plugin-qt
#   FFMPEG_BIN/FFPROBE_BIN explicit FFmpeg binaries (default: from PATH)
#   NO_STRIP=1             keep symbols (we strip ourselves when possible)
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"

BINARY=""
VERSION="v.dev"
OUTPUT_DIR="$ROOT/dist"
NAME=""
COMPRESSION="${APPIMAGE_COMPRESSION:-zstd}"
SELF_TEST=0

die() { echo "build-appimage: $*" >&2; exit 1; }
note() { echo "build-appimage: $*"; }

usage() {
  sed -n '2,22p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'
}

while [[ $# -gt 0 ]]; do
  case "$1" in
    --binary) BINARY="${2:?}"; shift 2 ;;
    --version) VERSION="${2:?}"; shift 2 ;;
    --name) NAME="${2:?}"; shift 2 ;;
    --output) OUTPUT_DIR="${2:?}"; shift 2 ;;
    --compression) COMPRESSION="${2:?}"; shift 2 ;;
    --self-test) SELF_TEST=1; shift ;;
    -h|--help) usage; exit 0 ;;
    *) die "unknown argument: $1" ;;
  esac
done

[[ -n "$BINARY" && -x "$BINARY" ]] || die "--binary must point at an executable FFChan build"
if [[ "$COMPRESSION" != "zstd" ]]; then
  # The AppImage type-2 runtime only understands zlib/zstd squashfs images.
  die "unsupported compression '$COMPRESSION' (the AppImage runtime supports zstd only)"
fi
[[ -f "$ROOT/icon.png" ]] || die "missing $ROOT/icon.png"
[[ -f "$ROOT/packaging/ffchan.desktop" ]] || die "missing packaging/ffchan.desktop"

case "$(uname -m)" in
  x86_64|amd64)  APPIMAGE_ARCH="x86_64"; SUFFIX="x64" ;;
  aarch64|arm64) APPIMAGE_ARCH="aarch64"; SUFFIX="arm64" ;;
  *) die "unsupported architecture: $(uname -m)" ;;
esac
[[ -n "$NAME" ]] || NAME="FFChan-linux-$SUFFIX"

mkdir -p "$OUTPUT_DIR"
OUTPUT_DIR="$(cd "$OUTPUT_DIR" && pwd)"

CACHE_DIR="${FFCHAN_APPIMAGE_CACHE:-${XDG_CACHE_HOME:-$HOME/.cache}/ffchan-appimage}"
mkdir -p "$CACHE_DIR"

fetch_tool() {
  local file="$1" url="$2"
  if [[ ! -x "$CACHE_DIR/$file" ]]; then
    note "downloading $file"
    curl -fsSL --retry 3 --connect-timeout 20 -o "$CACHE_DIR/$file.part" "$url" \
      || die "failed to download $url"
    chmod +x "$CACHE_DIR/$file.part"
    mv "$CACHE_DIR/$file.part" "$CACHE_DIR/$file"
  fi
}

fetch_tool "linuxdeploy-$APPIMAGE_ARCH.AppImage" \
  "https://github.com/linuxdeploy/linuxdeploy/releases/download/continuous/linuxdeploy-$APPIMAGE_ARCH.AppImage"
fetch_tool "linuxdeploy-plugin-qt-$APPIMAGE_ARCH.AppImage" \
  "https://github.com/linuxdeploy/linuxdeploy-plugin-qt/releases/download/continuous/linuxdeploy-plugin-qt-$APPIMAGE_ARCH.AppImage"
fetch_tool "appimagetool-$APPIMAGE_ARCH.AppImage" \
  "https://github.com/AppImage/appimagetool/releases/download/continuous/appimagetool-$APPIMAGE_ARCH.AppImage"

# linuxdeploy resolves plugins by their canonical name from PATH.
if [[ ! -x "$CACHE_DIR/linuxdeploy-plugin-qt" ]]; then
  cp "$CACHE_DIR/linuxdeploy-plugin-qt-$APPIMAGE_ARCH.AppImage" "$CACHE_DIR/linuxdeploy-plugin-qt"
  chmod +x "$CACHE_DIR/linuxdeploy-plugin-qt"
fi
if [[ ! -x "$CACHE_DIR/linuxdeploy" ]]; then
  cp "$CACHE_DIR/linuxdeploy-$APPIMAGE_ARCH.AppImage" "$CACHE_DIR/linuxdeploy"
  chmod +x "$CACHE_DIR/linuxdeploy"
fi

FFMPEG_BIN="${FFMPEG_BIN:-$(command -v ffmpeg || true)}"
FFPROBE_BIN="${FFPROBE_BIN:-$(command -v ffprobe || true)}"
[[ -x "$FFMPEG_BIN" ]] || die "ffmpeg not found (install ffmpeg or set FFMPEG_BIN)"
[[ -x "$FFPROBE_BIN" ]] || die "ffprobe not found (install ffmpeg or set FFPROBE_BIN)"

if [[ -z "${QMAKE:-}" ]]; then
  if [[ -n "${QT_ROOT_DIR:-}" && -x "$QT_ROOT_DIR/bin/qmake" ]]; then
    QMAKE="$QT_ROOT_DIR/bin/qmake"
  elif command -v qmake6 >/dev/null 2>&1; then
    QMAKE="$(command -v qmake6)"
  elif command -v qmake >/dev/null 2>&1 && qmake -query QT_VERSION 2>/dev/null | grep -q '^6\.'; then
    QMAKE="$(command -v qmake)"
  else
    die "no Qt 6 qmake found (set QMAKE or QT_ROOT_DIR)"
  fi
fi
QT_VERSION="$("$QMAKE" -query QT_VERSION)"
note "Qt $QT_VERSION ($QMAKE)"

WORK_DIR="$OUTPUT_DIR/.appimage-$SUFFIX"
APPDIR="$WORK_DIR/FFChan"
rm -rf "$WORK_DIR"
mkdir -p "$APPDIR/usr/bin" "$APPDIR/usr/lib" \
         "$APPDIR/usr/share/applications" \
         "$APPDIR/usr/share/icons/hicolor/128x128/apps" \
         "$APPDIR/usr/share/doc/ffchan"

install -m 0755 "$BINARY" "$APPDIR/usr/bin/FFChan"
install -m 0755 "$FFMPEG_BIN" "$APPDIR/usr/bin/ffmpeg"
install -m 0755 "$FFPROBE_BIN" "$APPDIR/usr/bin/ffprobe"
install -m 0644 "$ROOT/icon.png" "$APPDIR/usr/share/icons/hicolor/128x128/apps/ffchan.png"
install -m 0644 "$ROOT/packaging/ffchan.desktop" "$APPDIR/usr/share/applications/ffchan.desktop"
[[ -f "$ROOT/LICENSE.md" ]] && install -m 0644 "$ROOT/LICENSE.md" "$APPDIR/usr/share/doc/ffchan/LICENSE.md"
install -m 0644 "$ROOT/packaging/FFMPEG_BUNDLE.md" "$APPDIR/usr/share/doc/ffchan/FFMPEG-BUNDLE.md"
if [[ -f /usr/share/doc/ffmpeg/copyright ]]; then
  install -m 0644 /usr/share/doc/ffmpeg/copyright "$APPDIR/usr/share/doc/ffchan/FFMPEG-COPYRIGHT"
fi

# Qt resolves plugins/QML imports relative to this file.
cat > "$APPDIR/usr/bin/qt.conf" <<'EOF'
[Paths]
Prefix = ..
Plugins = plugins
Qml2Imports = qml
EOF

export PATH="$CACHE_DIR:$PATH"
export APPIMAGE_EXTRACT_AND_RUN=1
export NO_STRIP=1           # system strip below handles modern `.relr.dyn` sections
export QMAKE
export QML_SOURCES_PATHS="$ROOT/qml"
export LINUXDEPLOY_PLUGIN_QT="$CACHE_DIR/linuxdeploy-plugin-qt"

# FFChan uses Qt's FFmpeg multimedia backend (the default since Qt 6.5). Qt also
# ships a GStreamer backend plugin, but it is built against the *host* GStreamer
# stack: whenever gstreamer-plugins-bad is not installed (e.g. the ubuntu-24.04-arm
# CI runner), linuxdeploy aborts with
#   ERROR: Could not find dependency: libgstplay-1.0.so.0
# and on hosts that do have it we would bundle tens of MB of GStreamer libraries
# that only that unused backend can load. Blacklist the plugin so only the FFmpeg
# backend is deployed. linuxdeploy reads the list in both the main process and the
# Qt plugin, and the Qt plugin deployer skips blacklisted plugin files before
# tracing their dependencies.
# VA-API drivers are host-specific and libva looks for them under the host's
# driver path. Bundling libva (as linuxdeploy does for the bundled ffmpeg) makes
# every VA-API init fail inside the AppImage with "unknown libva error", so the
# wizard reports no hardware encoder even though the host ffmpeg works. Keep
# host libva/libva-drm/libva-x11 and only bundle FFmpeg itself.
export LINUXDEPLOY_EXCLUDED_LIBRARIES="libgstreamermediaplugin.so;libva.so.2;libva-drm.so.2;libva-x11.so.2${LINUXDEPLOY_EXCLUDED_LIBRARIES:+;$LINUXDEPLOY_EXCLUDED_LIBRARIES}"

note "deploying Qt runtime + FFmpeg into $APPDIR"
"$CACHE_DIR/linuxdeploy" --appdir "$APPDIR" \
  --desktop-file "$APPDIR/usr/share/applications/ffchan.desktop" \
  --icon-file "$APPDIR/usr/share/icons/hicolor/128x128/apps/ffchan.png" \
  --executable "$APPDIR/usr/bin/FFChan" \
  --executable "$APPDIR/usr/bin/ffmpeg" \
  --executable "$APPDIR/usr/bin/ffprobe" \
  --plugin qt

# ---------------------------------------------------------------------------
# Trim the deployment down to what FFChan actually imports. FFChan forces the
# Basic Controls style, so the other style QML trees and unused modules are
# dead weight (tens of MB).
# ---------------------------------------------------------------------------
copy_extra_platform_plugins() {
  local qt_plugins
  qt_plugins="$("$QMAKE" -query QT_INSTALL_PLUGINS)"
  # Offscreen is required for headless smoke tests (CI) and harmless otherwise.
  if [[ -f "$qt_plugins/platforms/libqoffscreen.so" ]]; then
    cp "$qt_plugins/platforms/libqoffscreen.so" "$APPDIR/usr/plugins/platforms/"
  fi
}

prune_appdir() {
  local qml="$APPDIR/usr/qml"
  local plugins="$APPDIR/usr/plugins"
  local styles=(Fusion Imagine Material Universal FluentWinUI3 Windows macOS iOS)
  if [[ -d "$qml" ]]; then
    for style in "${styles[@]}"; do
      rm -rf "$qml/QtQuick/Controls/$style"
    done
    rm -rf "$qml/QtQuick/VirtualKeyboard" "$qml/QtQuick/Timeline" \
           "$qml/QtQuick/VectorImage" "$qml/QtQuick/Particles" \
           "$qml/QtQuick/LocalStorage" "$qml/QtQuick/Pdf" \
           "$qml/QtQuick/Dialogs" "$qml/QtQuick/tooling" \
           "$qml/QtQuick/Shapes/DesignHelpers" \
           "$qml/QtQuick/Controls/designer" \
           "$qml/QtQuick/NativeStyle"
  fi
  # Input-method / style plugins drag in KDE/Fcitx5 stacks; FFChan uses the
  # compositor's IM through xcb/wayland, not a bundled IM plugin.
  rm -rf "$plugins/platforminputcontexts" "$plugins/styles" "$plugins/generic"
  # Defensive cleanup: an older cached linuxdeploy that ignores
  # LINUXDEPLOY_EXCLUDED_LIBRARIES would still deploy the GStreamer backend.
  # FFChan only needs the FFmpeg backend, and its .so depends on a host GStreamer
  # stack that the AppImage does not ship.
  rm -f "$plugins"/multimedia/libgstreamermediaplugin.so
  rm -f "$APPDIR"/usr/lib/libQt6MultimediaGstTools.so* "$APPDIR"/usr/lib/libgst*.so*
  # Defensive cleanup for cached linuxdeploy versions that ignore the exclude
  # list: bundled libva cannot find the host's GPU drivers (see above).
  rm -f "$APPDIR"/usr/lib/libva.so* "$APPDIR"/usr/lib/libva-drm.so* "$APPDIR"/usr/lib/libva-x11.so*
  # KDE imageformat extras are not part of the Qt imageformats set.
  rm -f "$plugins"/imageformats/kimg_*.so
  rm -f "$APPDIR"/usr/lib/libQt6VirtualKeyboard*.so*
  rm -rf "$APPDIR/usr/translations"
  rm -f "$APPDIR"/usr/qml/QtQuick/*.qmltypes "$APPDIR"/usr/qml/QtQml/*.qmltypes 2>/dev/null || true
}

# AppRun: set the runtime env, then hand over to the binary.
write_apprun() {
  # linuxdeploy installs AppRun as a symlink to usr/bin/FFChan; replace it with
  # an environment-setting launcher (writing through the symlink would clobber
  # the executable).
  rm -f "$APPDIR/AppRun"
  cat > "$APPDIR/AppRun" <<'EOF'
#!/bin/sh
HERE="$(dirname "$(readlink -f "$0")")"
export PATH="$HERE/usr/bin:${PATH:-/usr/bin:/bin}"
export LD_LIBRARY_PATH="$HERE/usr/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export QT_PLUGIN_PATH="$HERE/usr/plugins"
export QML2_IMPORT_PATH="$HERE/usr/qml"
# Only the FFmpeg multimedia backend is bundled (see the deployment section),
# so never let an older Qt fall back to its (absent) GStreamer backend.
export QT_MEDIA_BACKEND=ffmpeg
exec "$HERE/usr/bin/FFChan" "$@"
EOF
  chmod 0755 "$APPDIR/AppRun"
}

copy_extra_platform_plugins
prune_appdir
write_apprun
chmod -R a+rX "$APPDIR"

# Best-effort strip with the host toolchain (works with .relr.dyn sections).
if command -v strip >/dev/null 2>&1; then
  find "$APPDIR/usr" -type f \( -name '*.so' -o -name '*.so.*' -o -path '*/usr/bin/FFChan' \) -print0 2>/dev/null \
    | xargs -0 -r -P"$(nproc)" -n 1 sh -c 'strip --strip-unneeded "$1" 2>/dev/null || true' _ || true
fi

# Smoke-test the bundled FFmpeg inside the staging tree.
if ! LD_LIBRARY_PATH="$APPDIR/usr/lib" "$APPDIR/usr/bin/ffmpeg" -version >/dev/null 2>&1; then
  if ! "$APPDIR/usr/bin/ffmpeg" -version >/dev/null 2>&1; then
    die "bundled ffmpeg does not run"
  fi
fi

# ---------------------------------------------------------------------------
# Package
# ---------------------------------------------------------------------------
APPIMAGE_PATH="$OUTPUT_DIR/$NAME.AppImage"
note "packaging $APPIMAGE_PATH ($COMPRESSION)"
rm -f "$APPIMAGE_PATH"
ARCH="$APPIMAGE_ARCH" OUTPUT="$APPIMAGE_PATH" \
  "$CACHE_DIR/appimagetool-$APPIMAGE_ARCH.AppImage" \
  --comp "$COMPRESSION" \
  --mksquashfs-opt -Xcompression-level --mksquashfs-opt 22 \
  --no-appstream "$APPDIR" "$APPIMAGE_PATH" >/dev/null
chmod 0755 "$APPIMAGE_PATH"

APPDIR_SIZE="$(du -sh "$APPDIR" | cut -f1)"
APPIMAGE_SIZE="$(du -h "$APPIMAGE_PATH" | cut -f1)"
note "AppDir: $APPDIR_SIZE, AppImage: $APPIMAGE_SIZE"

# ---------------------------------------------------------------------------
# Self-test: run the AppImage headless and prove that it reads/writes its
# config next to the .AppImage file (portable config resolution).
# ---------------------------------------------------------------------------
if [[ "$SELF_TEST" == "1" ]]; then
  note "self-testing $APPIMAGE_PATH (offscreen, portable config)"
  test_dir="$(mktemp -d "${TMPDIR:-/tmp}/ffchan-appimage-test.XXXXXX")"
  log="$test_dir/app.log"
  clean_config() { rm -f "$OUTPUT_DIR/ffchan_config.yaml" "$OUTPUT_DIR/ffchan_history.json"; }
  clean_config
  set +e
  ( cd "$test_dir" && APPIMAGE_EXTRACT_AND_RUN=1 QT_QPA_PLATFORM=offscreen \
      timeout 12s "$APPIMAGE_PATH" >"$log" 2>&1 )
  rc=$?
  set -e
  if [[ $rc -ne 124 ]]; then
    echo "--- self-test log ---" >&2
    tail -40 "$log" >&2 || true
    rm -rf "$test_dir"
    die "AppImage did not stay alive (exit $rc)"
  fi
  if [[ ! -f "$OUTPUT_DIR/ffchan_config.yaml" ]]; then
    echo "--- self-test log ---" >&2
    tail -40 "$log" >&2 || true
    rm -rf "$test_dir"
    die "AppImage did not create ffchan_config.yaml next to itself"
  fi
  clean_config
  rm -rf "$test_dir"
  note "self-test passed"
fi

rm -rf "$WORK_DIR"
echo "$APPIMAGE_PATH"
