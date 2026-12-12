#!/usr/bin/env bash
# Package a deployed FFChan.app into a distributable .dmg.
#
# Usage:
#   packaging/macos/build-dmg.sh --app build-mac/src/FFChan.app [options]
#
#   --app <path>       .app to package (required)
#   --version <v...>   version for the file name and Info.plist
#                      (default: tools/version.sh)
#   --out <dir>        output directory (default: dist)
#   --no-bundle        skip build-bundle.sh (the .app is already deployed)
#   --sign <identity>  Developer ID to sign the .dmg itself
#   --thin <arch>      forward to build-bundle.sh: keep only arm64 / x86_64
#   --ffmpeg-dir <d>   forward to build-bundle.sh
#
# The file name's architecture label is read from the finished binary, so a
# universal .app still produces one universal .dmg.
#
# Notarization runs only when all three are set (and the app is signed with a
# real Developer ID, not ad-hoc):
#   FFCHAN_NOTARY_APPLE_ID, FFCHAN_NOTARY_TEAM_ID, FFCHAN_NOTARY_PASSWORD
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
APP=""
VERSION=""
OUT_DIR="$ROOT/dist"
RUN_BUNDLE=1
SIGN_IDENTITY=""
THIN_ARCH=""
FFMPEG_DIR=""

die() { printf 'build-dmg: %s\n' "$*" >&2; exit 1; }

while [[ $# -gt 0 ]]; do
  case "$1" in
    --app) APP="${2:-}"; shift 2 ;;
    --version) VERSION="${2:-}"; shift 2 ;;
    --out) OUT_DIR="${2:-}"; shift 2 ;;
    --no-bundle) RUN_BUNDLE=0; shift ;;
    --sign) SIGN_IDENTITY="${2:-}"; shift 2 ;;
    --thin) THIN_ARCH="${2:-}"; shift 2 ;;
    --ffmpeg-dir) FFMPEG_DIR="${2:-}"; shift 2 ;;
    -h|--help) awk 'NR > 1 && /^#/ { sub(/^# ?/, ""); print; next } NR > 1 { exit }' "$0"; exit 0 ;;
    *) die "unknown argument '$1' (try --help)" ;;
  esac
done

[[ -n "$APP" ]] || die "--app is required"
[[ -d "$APP" ]] || die "'$APP' does not exist"
APP="${APP%/}"

if [[ -z "$VERSION" ]]; then
  VERSION="$(cd "$ROOT" && ./tools/version.sh)"
fi

if [[ "$RUN_BUNDLE" -eq 1 ]]; then
  bundle_args=(--app "$APP")
  [[ -n "$VERSION" ]] && bundle_args+=(--version "$VERSION")
  [[ -n "$FFMPEG_DIR" ]] && bundle_args+=(--ffmpeg-dir "$FFMPEG_DIR")
  [[ -n "$THIN_ARCH" ]] && bundle_args+=(--thin "$THIN_ARCH")
  "$ROOT/packaging/macos/build-bundle.sh" "${bundle_args[@]}"
fi

archs="$(lipo -archs "$APP/Contents/MacOS/FFChan")"
case "$archs" in
  "x86_64 arm64"|"arm64 x86_64") arch_label="universal" ;;
  *) arch_label="$(echo "$archs" | tr ' ' '-')" ;;
esac
version_tag="${VERSION#v}"
[[ -n "$version_tag" ]] || version_tag="dev"

mkdir -p "$OUT_DIR"
final="$OUT_DIR/FFChan-macOS-$arch_label-$version_tag.dmg"
stage="$(mktemp -d "${TMPDIR:-/tmp}/ffchan-dmg.XXXXXX")"
trap 'rm -rf "$stage"' EXIT

echo "==> staging $stage"
ditto "$APP" "$stage/$(basename "$APP")"
ln -s /Applications "$stage/Applications"

# Unsigned bundles are blocked by Gatekeeper after download; say so where the
# user will actually see it, next to the icon, instead of only in the release notes.
cat > "$stage/README.txt" <<'README'
FFChan (macOS)

1. 把 FFChan.app 拖到右边的 Applications 文件夹（不要双击运行）。
   Drag FFChan.app onto the Applications folder next to this file.

2. 第一次启动：在「应用程序」里右键 FFChan → 打开 → 打开。
   First launch: right-click FFChan in Applications, choose Open, then Open again.
   （本包含未签名的社区构建；系统只会对第一次拦一下。）
   (Community build without a notarized Developer ID; macOS asks once.)

3. 需要转码 / 预览视频时自行安装 FFmpeg：
   brew install ffmpeg
   或在设置页指定已有的 ffmpeg 路径。

命令行去掉隔离标记（可选）：
   xattr -dr com.apple.quarantine /Applications/FFChan.app
README

echo "==> hdiutil create $final"
rm -f "$final"
hdiutil create -quiet -volname "FFChan $version_tag" -srcfolder "$stage" \
  -fs HFS+ -format UDZO -imagekey zlib-level=9 -ov "$final"
hdiutil verify "$final" >/dev/null || die "hdiutil verify failed"

if [[ -n "$SIGN_IDENTITY" ]]; then
  echo "==> signing the disk image with '$SIGN_IDENTITY'"
  codesign --force --sign "$SIGN_IDENTITY" --timestamp "$final"
fi

if [[ -n "${FFCHAN_NOTARY_APPLE_ID:-}" && -n "${FFCHAN_NOTARY_TEAM_ID:-}" \
      && -n "${FFCHAN_NOTARY_PASSWORD:-}" ]]; then
  echo "==> notarizing (this waits for Apple)"
  xcrun notarytool submit "$final" \
    --apple-id "$FFCHAN_NOTARY_APPLE_ID" \
    --team-id "$FFCHAN_NOTARY_TEAM_ID" \
    --password "$FFCHAN_NOTARY_PASSWORD" \
    --wait
  xcrun stapler staple "$final"
else
  echo "==> skipping notarization (FFCHAN_NOTARY_* not set)"
fi

echo "==> $final"
printf '    archs : %s\n' "$archs"
printf '    size  : %s\n' "$(du -sh "$final" | awk '{print $1}')"
printf '    sha256: %s\n' "$(shasum -a 256 "$final" | awk '{print $1}')"
