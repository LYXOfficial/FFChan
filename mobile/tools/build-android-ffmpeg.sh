#!/usr/bin/env bash
# Build standalone FFmpeg/FFprobe binaries for the Android preview.
#
# The mobile video path reuses the desktop FFmpegService command builders. At
# this stage Android executes a bundled ffmpeg executable; iOS/OHOS will need
# an in-process backend behind the same service boundary.
#
# Inputs (env):
#   ANDROID_NDK_ROOT  NDK r30 installation (default: ~/Android/Sdk/ndk/30.0.16248370)
#   ABI               arm64-v8a or x86_64
#   WORK_DIR          scratch/build tree (default: .agents/_work/ffmpeg)
#   OUT_DIR           output dir (default: dist/ffmpeg/android)
#   JOBS              parallel build jobs (default: 4)
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
ABI="${ABI:-arm64-v8a}"
NDK="${ANDROID_NDK_ROOT:-$HOME/Android/Sdk/ndk/30.0.16248370}"
WORK_DIR="${WORK_DIR:-$ROOT/.agents/_work/ffmpeg}"
OUT_DIR="${OUT_DIR:-$ROOT/dist/ffmpeg/android}"
JOBS="${JOBS:-4}"

case "$ABI" in
  arm64-v8a) ARCH=aarch64; HOST=aarch64-linux-android; X264_HOST=aarch64-linux-android ;;
  x86_64)    ARCH=x86_64;  HOST=x86_64-linux-android;  X264_HOST=x86_64-linux-android ;;
  *) echo "unsupported ABI: $ABI" >&2; exit 2 ;;
esac

TOOLCHAIN="$NDK/toolchains/llvm/prebuilt/linux-x86_64"
[ -d "$TOOLCHAIN" ] || { echo "NDK toolchain not found: $TOOLCHAIN" >&2; exit 2; }
API="${ANDROID_API:-28}"
CC="$TOOLCHAIN/bin/${HOST}${API}-clang"
CXX="$TOOLCHAIN/bin/${HOST}${API}-clang++"

mkdir -p "$WORK_DIR" "$OUT_DIR/$ABI"
if [ ! -d "$WORK_DIR/x264-src" ]; then
  echo "Fetching x264..."
  curl -fsSL -o "$WORK_DIR/x264.tar.bz2" "https://code.videolan.org/videolan/x264/-/archive/master/x264-master.tar.bz2"
  tar -xjf "$WORK_DIR/x264.tar.bz2" -C "$WORK_DIR"
  rm -rf "$WORK_DIR/x264-src"
  mv "$WORK_DIR/x264-master" "$WORK_DIR/x264-src"
fi
if [ ! -d "$WORK_DIR/ffmpeg-src" ]; then
  echo "Fetching FFmpeg..."
  FFMPEG_VERSION="${FFMPEG_VERSION:-8.1.4}"
  curl -fsSL -o "$WORK_DIR/ffmpeg.tar.xz" "https://ffmpeg.org/releases/ffmpeg-${FFMPEG_VERSION}.tar.xz"
  tar -xJf "$WORK_DIR/ffmpeg.tar.xz" -C "$WORK_DIR"
  rm -rf "$WORK_DIR/ffmpeg-src"
  mv "$WORK_DIR/ffmpeg-${FFMPEG_VERSION}" "$WORK_DIR/ffmpeg-src"
fi
if [ ! -d "$WORK_DIR/libwebp-src" ]; then
  echo "Fetching libwebp..."
  WEBP_VERSION="${WEBP_VERSION:-1.5.0}"
  curl -fsSL -o "$WORK_DIR/libwebp.tar.gz" "https://storage.googleapis.com/downloads.webmproject.org/releases/webp/libwebp-${WEBP_VERSION}.tar.gz"
  tar -xzf "$WORK_DIR/libwebp.tar.gz" -C "$WORK_DIR"
  rm -rf "$WORK_DIR/libwebp-src"
  mv "$WORK_DIR/libwebp-${WEBP_VERSION}" "$WORK_DIR/libwebp-src"
fi

WEBP_PREFIX="$WORK_DIR/webp-$ABI"
if [ ! -f "$WEBP_PREFIX/lib/libwebp.a" ] || [ ! -f "$WEBP_PREFIX/lib/libwebpmux.a" ]; then
  echo "Building libwebp for $ABI..."
  cmake -S "$WORK_DIR/libwebp-src" -B "$WORK_DIR/webp-build-$ABI" -G Ninja \
    -DCMAKE_TOOLCHAIN_FILE="$NDK/build/cmake/android.toolchain.cmake" \
    -DANDROID_ABI="$ABI" -DANDROID_PLATFORM="android-$API" \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$WEBP_PREFIX" \
    -DBUILD_SHARED_LIBS=OFF -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
    -DWEBP_BUILD_ANIM_UTILS=OFF -DWEBP_BUILD_CWEBP=OFF -DWEBP_BUILD_DWEBP=OFF \
    -DWEBP_BUILD_GIF2WEBP=OFF -DWEBP_BUILD_IMG2WEBP=OFF -DWEBP_BUILD_VWEBP=OFF \
    -DWEBP_BUILD_WEBPINFO=OFF -DWEBP_BUILD_WEBPMUX=OFF -DWEBP_BUILD_EXTRAS=OFF
  cmake --build "$WORK_DIR/webp-build-$ABI" -j"$JOBS"
  cmake --install "$WORK_DIR/webp-build-$ABI"
  # libwebp 1.5's CMake-generated .pc files omit -lm from Libs.private even
  # though the static archives reference libm; add it for FFmpeg's static link.
  sed -i 's/^Libs.private:.*/& -lm/' "$WEBP_PREFIX"/lib/pkgconfig/*.pc
fi

X264_PREFIX="$WORK_DIR/x264-$ABI"
if [ ! -f "$X264_PREFIX/lib/libx264.a" ]; then
  echo "Building x264 for $ABI..."
  pushd "$WORK_DIR/x264-src" >/dev/null
  make distclean >/dev/null 2>&1 || true
  CC="$CC" CXX="$CXX" ./configure --prefix="$X264_PREFIX" --host="$X264_HOST" \
    --cross-prefix="$TOOLCHAIN/bin/llvm-" --sysroot="$TOOLCHAIN/sysroot" \
    --enable-static --enable-pic --disable-cli --disable-opencl \
    --extra-cflags="-O2 -Wno-error=implicit-function-declaration"
  make -j"$JOBS"
  make install
  popd >/dev/null
fi

echo "Building FFmpeg for $ABI..."
pushd "$WORK_DIR/ffmpeg-src" >/dev/null
make distclean >/dev/null 2>&1 || true
PKG_CONFIG_PATH="$X264_PREFIX/lib/pkgconfig:$WEBP_PREFIX/lib/pkgconfig" ./configure \
  --prefix="$WORK_DIR/ffmpeg-$ABI-install" \
  --target-os=android --arch="$ARCH" --enable-cross-compile \
  --cc="$CC" --cxx="$CXX" \
  --ar="$TOOLCHAIN/bin/llvm-ar" --ranlib="$TOOLCHAIN/bin/llvm-ranlib" \
  --strip="$TOOLCHAIN/bin/llvm-strip" --nm="$TOOLCHAIN/bin/llvm-nm" \
  --sysroot="$TOOLCHAIN/sysroot" \
  --extra-cflags="-I$X264_PREFIX/include -I$WEBP_PREFIX/include -O2" \
  --extra-ldflags="-L$X264_PREFIX/lib -L$WEBP_PREFIX/lib -Wl,-z,max-page-size=16384" \
  --pkg-config-flags="--static" \
  --enable-gpl --enable-libx264 --enable-libwebp --enable-zlib --enable-small \
  --disable-shared --enable-static --enable-pic \
  --disable-debug --disable-doc --disable-ffplay --disable-sdl2 \
  --disable-network --disable-avdevice --disable-autodetect \
  --disable-vulkan --disable-vaapi --disable-vdpau --disable-d3d11va --disable-dxva2 \
  --disable-nvenc --disable-cuvid --disable-mediacodec --disable-mediacodec --disable-jni
PKG_CONFIG_PATH="$X264_PREFIX/lib/pkgconfig:$WEBP_PREFIX/lib/pkgconfig" make -j"$JOBS"
mkdir -p "$OUT_DIR/$ABI"
install -m 0755 ffmpeg "$OUT_DIR/$ABI/libffmpeg.so"
install -m 0755 ffprobe "$OUT_DIR/$ABI/libffprobe.so"
"$TOOLCHAIN/bin/llvm-strip" --strip-all "$OUT_DIR/$ABI/libffmpeg.so" "$OUT_DIR/$ABI/libffprobe.so" || true
popd >/dev/null
echo "Built $ABI: $OUT_DIR/$ABI/libffmpeg.so and libffprobe.so"
