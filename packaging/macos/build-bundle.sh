#!/usr/bin/env bash
# Turn a freshly built FFChan.app into a self-contained bundle: Qt frameworks,
# plugins, QML modules, optionally a static FFmpeg, then code signing.
#
# Why a script instead of running macdeployqt by hand: the QML sources live
# inside qml.qrc, so macdeployqt cannot discover the Qt QML modules by scanning
# the binary. Without -qmldir pointing at qml/ the bundle ships no QtQuick /
# Controls modules and the app dies at startup with "module QtQuick is not
# installed".
#
# Usage:
#   packaging/macos/build-bundle.sh --app build-mac/src/FFChan.app [options]
#
#   --app <path>        built .app to deploy (required, modified in place)
#   --version <v...>    release version written into Info.plist (default: keep)
#   --ffmpeg-dir <dir>  bundle ffmpeg + ffprobe from <dir> into
#                       Contents/MacOS/ffmpeg -- the directory
#                       FfmpegPathResolver.cpp actually searches
#                       (applicationDirPath()/ffmpeg), not Contents/Resources
#   --allow-non-system-ffmpeg  bundle those binaries even when they still link
#                       Homebrew dylibs (only sane on a machine that has them)
#   --sign <identity>   codesign identity; "-" = ad-hoc (default), otherwise a
#                       "Developer ID Application: ..." name for release builds
#   --thin <arch>       strip every Mach-O down to one architecture (arm64 /
#                       x86_64). Qt's own frameworks are universal2, so without
#                       this a "single-arch" bundle is still ~160 MB.
#   --no-hardened       do not enable the hardened runtime when signing
#   --macdeployqt <p>   explicit macdeployqt (default: $MACDEPLOYQT, PATH,
#                       $QT_DIR/bin, ~/Qt/6.8.3/macOS/bin)
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
APP=""
VERSION=""
FFMPEG_DIR=""
SIGN_IDENTITY="-"
THIN_ARCH=""
HARDENED=1
MACDEPLOYQT="${MACDEPLOYQT:-}"
ALLOW_DYN_FFMPEG=0

die() { printf 'build-bundle: %s\n' "$*" >&2; exit 1; }

while [[ $# -gt 0 ]]; do
  case "$1" in
    --app) APP="${2:-}"; shift 2 ;;
    --version) VERSION="${2:-}"; shift 2 ;;
    --ffmpeg-dir) FFMPEG_DIR="${2:-}"; shift 2 ;;
    --sign) SIGN_IDENTITY="${2:-}"; shift 2 ;;
    --thin) THIN_ARCH="${2:-}"; shift 2 ;;
    --no-hardened) HARDENED=0; shift ;;
    --macdeployqt) MACDEPLOYQT="${2:-}"; shift 2 ;;
    --allow-non-system-ffmpeg) ALLOW_DYN_FFMPEG=1; shift ;;
    -h|--help) awk 'NR > 1 && /^#/ { sub(/^# ?/, ""); print; next } NR > 1 { exit }' "$0"; exit 0 ;;
    *) die "unknown argument '$1' (try --help)" ;;
  esac
done

[[ -n "$APP" ]] || die "--app is required"
[[ -d "$APP/Contents/MacOS" ]] || die "'$APP' is not an .app bundle"
APP="${APP%/}"

if [[ -z "$MACDEPLOYQT" ]]; then
  for candidate in "$(command -v macdeployqt 2>/dev/null || true)" \
                   "${QT_DIR:+$QT_DIR/bin/macdeployqt}" \
                   "$HOME/Qt/6.8.3/macOS/bin/macdeployqt"; do
    if [[ -n "$candidate" && -x "$candidate" ]]; then MACDEPLOYQT="$candidate"; break; fi
  done
fi
[[ -x "$MACDEPLOYQT" ]] || die "macdeployqt not found (pass --macdeployqt or set QT_DIR)"

# --- 1. Qt runtime ----------------------------------------------------------
# -always-overwrite keeps repeat runs idempotent. macdeployqt strips its own
# copies and rewrites install names, so shipping a build with symbols is fine.
echo "==> macdeployqt $APP"
"$MACDEPLOYQT" "$APP" -qmldir="$ROOT/qml" -always-overwrite -verbose=1

# macdeployqt only copies the platform plugin it considers native (cocoa), so a
# deployed bundle cannot run with QT_QPA_PLATFORM=offscreen any more -- and that
# is exactly how packaging/macos/smoke-launch.sh (and CI) starts it headless.
# The plugin resolves @rpath/QtGui through the main executable's rpath, which
# macdeployqt already rewrote to @executable_path/../Frameworks, so a plain copy
# is enough; the codesign pass below seals it.
qt_prefix="$(cd "$(dirname "$MACDEPLOYQT")/.." && pwd)"
offscreen_src="$qt_prefix/plugins/platforms/libqoffscreen.dylib"
if [[ -f "$offscreen_src" && ! -f "$APP/Contents/PlugIns/platforms/libqoffscreen.dylib" ]]; then
  cp "$offscreen_src" "$APP/Contents/PlugIns/platforms/libqoffscreen.dylib"
  chmod u+w "$APP/Contents/PlugIns/platforms/libqoffscreen.dylib"
  echo "==> added the offscreen platform plugin (headless smoke runs)"
fi

# --- 1b. Drop Qt components FFChan never loads ------------------------------
# macdeployqt copies what *linking* a module makes reachable, not what the app
# imports, so a Controls2 app ships all seven style implementations plus the SQL
# stack its QML never touches -- tens of megabytes of dead code.
#
# What has to stay, because the macOS style is built on top of it:
#   QtQuick.Controls -> .macOS -> .Fusion -> .Basic -> Templates/impl
# Everything dropped below is reachable only by importing that style module
# explicitly, and `grep -rn "QtQuick.Controls\.\(Material\|Universal\|...\)" qml/`
# finds nothing. NativeStyle is kept: it is small and macOS-style adjacent.
QML_DIR="$APP/Contents/Resources/qml/QtQuick"
FW_DIR="$APP/Contents/Frameworks"
PLUG_DIR="$APP/Contents/PlugIns"

rm -rf "$PLUG_DIR/quick3d" "$PLUG_DIR/qmltooling" "$PLUG_DIR/designer" \
       "$PLUG_DIR/quick/libquicktoolingplugin.dylib" \
       "$QML_DIR/QtQuick3D" "$QML_DIR/QtWebEngine"

for style in Material Universal Imagine FluentWinUI3 iOS; do
  lower="$(printf '%s' "$style" | tr '[:upper:]' '[:lower:]')"
  rm -rf "$QML_DIR/Controls/$style" \
         "$FW_DIR/QtQuickControls2$style.framework" \
         "$FW_DIR/QtQuickControls2${style}StyleImpl.framework" \
         "$PLUG_DIR/quick/libqtquickcontrols2${lower}styleplugin.dylib"
done

# QML LocalStorage is the only consumer of QtSql in this app (state lives in
# ffchan_config.yaml), and the sqlite driver exists only for LocalStorage.
# Dropping all three also silences the odbc/psql/mimer "no file at ..." noise
# macdeployqt prints when those client libraries are absent.
rm -rf "$QML_DIR/tooling" \
       "$FW_DIR/QtSql.framework" "$FW_DIR/QtQmlLocalStorage.framework" \
       "$QML_DIR/LocalStorage" \
       "$PLUG_DIR/quick/libqmllocalstorageplugin.dylib" \
       "$PLUG_DIR/sqldrivers" 2>/dev/null || true

# Qt's QML module directories link their plugin dylib by relative path, so
# deleting a plugin above leaves a dangling symlink. codesign then refuses the
# whole bundle with a bare "No such file or directory", which is easy to
# misread as a missing app. Sweep whatever is still dead before signing.
while IFS= read -r -d '' link; do
  [[ -e "$link" ]] || rm -f "$link"
done < <(find "$APP/Contents" -type l -print0)

# --- 2. Info.plist ----------------------------------------------------------
if [[ -n "$VERSION" ]]; then
  version_number="${VERSION#v}"
  plist="$APP/Contents/Info.plist"
  # CFBundleVersion must be dotted integers; release tags are vYY.MM.DD.N and
  # qualify. Anything else (v.dev) keeps the CMake project version.
  if [[ "$version_number" =~ ^[0-9]+(\.[0-9]+)*$ ]]; then
    /usr/libexec/PlistBuddy -c "Set :CFBundleShortVersionString $version_number" "$plist" \
      || /usr/libexec/PlistBuddy -c "Add :CFBundleShortVersionString string $version_number" "$plist"
    /usr/libexec/PlistBuddy -c "Set :CFBundleVersion $version_number" "$plist" \
      || /usr/libexec/PlistBuddy -c "Add :CFBundleVersion string $version_number" "$plist"
  else
    echo "    version '$VERSION' is not numeric; keeping the Info.plist version"
  fi
fi

# --- 3. FFmpeg (optional) ---------------------------------------------------
if [[ -n "$FFMPEG_DIR" ]]; then
  ff_dest="$APP/Contents/MacOS/ffmpeg"
  mkdir -p "$ff_dest"
  for tool in ffmpeg ffprobe; do
    src="$FFMPEG_DIR/$tool"
    [[ -x "$src" ]] || die "missing executable '$src'"
    cp -f "$src" "$ff_dest/$tool"
    chmod +x "$ff_dest/$tool"
    # Homebrew builds are dynamically linked against /opt/homebrew or /usr/local
    # dylibs. Copying only the binary yields a bundle that works on the build
    # machine and fails everywhere else, so refuse unless told otherwise.
    foreign="$(otool -L "$ff_dest/$tool" | tail -n +2 | awk '{print $1}' \
               | grep -E '^(/opt/homebrew|/usr/local|@rpath|\./)' || true)"
    if [[ -n "$foreign" && "$ALLOW_DYN_FFMPEG" -eq 0 ]]; then
      die "'$tool' is not self-contained (links $(echo "$foreign" | tr '\n' ' ')); use a static build or pass --allow-non-system-ffmpeg"
    fi
    echo "==> bundled $tool ($(lipo -archs "$ff_dest/$tool"))"
  done
fi

# --- 3b. Thin to one architecture (optional) --------------------------------
# The official Qt macOS kit ships universal2 frameworks, so a bundle built from
# a single-arch build still carries both slices until this runs. Thinning is what
# makes separate arm64 / x86_64 downloads meaningfully smaller; it invalidates
# the signatures macdeployqt applied, which is why it happens before signing.
if [[ -n "$THIN_ARCH" ]]; then
  case "$THIN_ARCH" in
    arm64|x86_64) ;;
    *) die "--thin must be arm64 or x86_64 (got '$THIN_ARCH')" ;;
  esac
  echo "==> thinning every Mach-O to $THIN_ARCH"
  thinned=0
  missing=0
  while IFS= read -r -d '' item; do
    file -b "$item" | grep -q 'Mach-O' || continue
    archs="$(lipo -archs "$item" 2>/dev/null || true)"
    if [[ "$archs" == "$THIN_ARCH" ]]; then
      continue
    fi
    case " $archs " in
      *" $THIN_ARCH "*)
        tmp="$item.thin"
        lipo -thin "$THIN_ARCH" "$item" -output "$tmp" || die "lipo -thin failed on $item"
        mv "$tmp" "$item"
        thinned=$((thinned + 1))
        ;;
      *)
        echo "    warning: $(basename "$item") has no $THIN_ARCH slice ($archs)" >&2
        missing=$((missing + 1))
        ;;
    esac
  done < <(find "$APP/Contents/MacOS" "$APP/Contents/Frameworks" "$APP/Contents/PlugIns" \
             "$APP/Contents/Helpers" -type f -print0 2>/dev/null)
  [[ "$missing" -eq 0 ]] || die "$missing binaries have no $THIN_ARCH slice"
  echo "    thinned $thinned binaries"
fi

# --- 4. Codesign ------------------------------------------------------------
# Inside out: nested Mach-O first, the .app wrapper last. --deep is avoided on
# purpose; Apple treats it as unsupported for notarization.
sign_opts=(--force)
if [[ "$SIGN_IDENTITY" == "-" ]]; then
  echo "==> ad-hoc signing (no Developer ID; Gatekeeper still warns on download)"
else
  sign_opts+=(--timestamp)
  if [[ "$HARDENED" -eq 1 ]]; then sign_opts+=(--options runtime); fi
  echo "==> signing with '$SIGN_IDENTITY'"
fi

while IFS= read -r -d '' item; do
  codesign "${sign_opts[@]}" --sign "$SIGN_IDENTITY" "$item" >/dev/null 2>&1 \
    || die "codesign failed on $item"
done < <(find "$APP/Contents/Frameworks" "$APP/Contents/PlugIns" "$APP/Contents/MacOS" \
           -type f -perm -u+x -print0 2>/dev/null)
codesign "${sign_opts[@]}" --sign "$SIGN_IDENTITY" "$APP" || die "codesign failed on the bundle"

codesign --verify --strict "$APP" >/dev/null || die "codesign --verify rejected the bundle"

echo "==> $APP"
printf '    version : %s\n' "${VERSION:-(Info.plist)}"
printf '    archs   : %s\n' "$(lipo -archs "$APP/Contents/MacOS/FFChan")"
printf '    size    : %s\n' "$(du -sh "$APP" | awk '{print $1}')"
