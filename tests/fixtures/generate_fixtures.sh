#!/usr/bin/env bash
# Generate deterministic media/image/document fixtures used by FFChan's tests.
#
# Usage: generate_fixtures.sh <output-dir> [--force]
#        FFMPEG=/path/to/ffmpeg generate_fixtures.sh <output-dir>
#
# The script is idempotent: existing non-empty files are kept unless --force or
# FORCE=1 is given. Everything is generated locally with lavfi (no network).
set -euo pipefail

OUT="${1:-$(cd "$(dirname "$0")/../../build" && pwd)/test-fixtures}"
FORCE="${FORCE:-0}"
if [[ "${2:-}" == "--force" ]]; then FORCE=1; fi

FFMPEG="${FFMPEG:-ffmpeg}"
if ! command -v "$FFMPEG" >/dev/null 2>&1; then
  echo "ERROR: ffmpeg not found (set FFMPEG=/path/to/ffmpeg)" >&2
  exit 127
fi
mkdir -p "$OUT"

gen() {
  local name="$1"; shift
  if [[ -s "$OUT/$name" && "$FORCE" != 1 ]]; then
    echo "  keep  $name"
    return 0
  fi
  echo "  build $name"
  # shellcheck disable=SC2068
  "$FFMPEG" -y -hide_banner -loglevel error "$@" "$OUT/$name"
}

# Import two lavfi sources (video + sine audio) with short arguments.
gen_av() {
  local name="$1" vsrc="$2" acodec="$3" vcodec="$4"
  shift 4
  gen "$name" -f lavfi -i "$vsrc" \
    -f lavfi -i "sine=frequency=440:sample_rate=48000:duration=${DUR:-2}" \
    -c:v "$vcodec" "$@" -c:a "$acodec" -shortest
}

DUR=4
gen_av sample_h264.mp4 "testsrc2=size=640x360:rate=30:duration=4" aac libx264 \
  -preset ultrafast -pix_fmt yuv420p -b:a 128k

DUR=2
gen_av sample_h264_noaudio.mp4 "testsrc2=size=320x180:rate=30:duration=2" aac libx264 \
  -preset ultrafast -pix_fmt yuv420p
# strip audio in a second pass (keeps a genuine video-only MP4)
if [[ -s "$OUT/sample_h264_noaudio.mp4" ]] && { [[ "$FORCE" == 1 ]] || [[ ! -s "$OUT/.noaudio_done" ]]; }; then
  "$FFMPEG" -y -hide_banner -loglevel error -i "$OUT/sample_h264_noaudio.mp4" \
    -an -c:v copy "$OUT/.noaudio_tmp.mp4"
  mv "$OUT/.noaudio_tmp.mp4" "$OUT/sample_h264_noaudio.mp4"
  touch "$OUT/.noaudio_done"
fi

DUR=2
gen_av sample_hevc.mkv "testsrc2=size=320x240:rate=25:duration=2" aac libx265 \
  -preset ultrafast -x265-params log-level=error -pix_fmt yuv420p

gen sample_mpeg2.mpg -f lavfi -i "testsrc2=size=320x240:rate=25:duration=2" \
  -f lavfi -i "sine=frequency=330:duration=2" \
  -c:v mpeg2video -q:v 4 -c:a mp2 -shortest

gen sample_wmv.wmv -f lavfi -i "testsrc2=size=320x240:rate=25:duration=2" \
  -f lavfi -i "sine=frequency=330:duration=2" \
  -c:v wmv2 -b:v 400k -c:a wmav2 -shortest

gen sample_vp9.webm -f lavfi -i "testsrc2=size=320x240:rate=25:duration=2" \
  -f lavfi -i "sine=frequency=330:duration=2" \
  -c:v libvpx-vp9 -b:v 200k -deadline realtime -cpu-used 8 \
  -c:a libopus -shortest

gen sample_yuv444.mkv -f lavfi -i "testsrc2=size=320x240:rate=25:duration=2" \
  -c:v libx264 -preset ultrafast -pix_fmt yuv444p

gen sample_10bit.mkv -f lavfi -i "testsrc2=size=160x120:rate=25:duration=2" \
  -c:v libx265 -preset ultrafast -x265-params log-level=error -pix_fmt yuv420p10le

# Baseline H.264 used to forge a rotation display-matrix (smartphone portrait).
gen sample_base_rotate_src.mp4 -f lavfi -i "testsrc2=size=320x240:rate=25:duration=2" \
  -c:v libx264 -preset ultrafast -pix_fmt yuv420p
if [[ -s "$OUT/sample_base_rotate_src.mp4" ]] && { [[ "$FORCE" == 1 ]] || [[ ! -s "$OUT/sample_rotate.mp4" ]]; }; then
  "$FFMPEG" -y -hide_banner -loglevel error -display_rotation 90 \
    -i "$OUT/sample_base_rotate_src.mp4" -c copy "$OUT/.rotate_tmp.mp4"
  mv "$OUT/.rotate_tmp.mp4" "$OUT/sample_rotate.mp4"
fi

gen sample_audio.wav -f lavfi -i "sine=frequency=440:sample_rate=48000:duration=3" -ac 2
gen sample_audio.mp3 -f lavfi -i "sine=frequency=440:sample_rate=48000:duration=3" -ac 2 -b:a 192k
gen sample_audio.flac -f lavfi -i "sine=frequency=440:sample_rate=48000:duration=3" -ac 2

gen sample_image.png -f lavfi -i "testsrc2=size=640x480:rate=1" -frames:v 1
gen sample_image.jpg -f lavfi -i "testsrc2=size=640x480:rate=1" -frames:v 1 -q:v 3
gen sample_image.webp -f lavfi -i "testsrc2=size=640x480:rate=1" -frames:v 1 -c:v libwebp -quality 85
gen sample_image_large.png -f lavfi -i "testsrc2=size=1920x1080:rate=1" -frames:v 1
gen sample_image_alpha.png -f lavfi -i "color=c=red@0.5:s=128x96,format=rgba" -frames:v 1
gen sample_anim.gif -f lavfi -i "testsrc2=size=160x120:rate=10:duration=1" -loop 0
gen sample_anim.webp -f lavfi -i "testsrc2=size=160x120:rate=10:duration=1" -c:v libwebp -loop 0

# Documents (tiny, generated without external tools)
if [[ "$FORCE" == 1 || ! -s "$OUT/sample.md" ]]; then
  cat > "$OUT/sample.md" <<'EOF'
# FFChan Test Document

Hello **world**. This document exercises the native Markdown converter.

- item one
- item two
- 中文段落测试

| A | B |
|---|---|
| 1 | 2 |
EOF
fi
if [[ "$FORCE" == 1 || ! -s "$OUT/sample.html" ]]; then
  cat > "$OUT/sample.html" <<'EOF'
<!doctype html>
<html><head><meta charset="utf-8"><title>FFChan</title></head>
<body><h1>FFChan</h1><p>Hello <b>world</b>.</p><ul><li>a</li><li>b</li></ul></body></html>
EOF
fi
if [[ "$FORCE" == 1 || ! -s "$OUT/sample.csv" ]]; then
  printf 'name,value\nFFChan,1\nMedia,2\n' > "$OUT/sample.csv"
fi
if [[ "$FORCE" == 1 || ! -s "$OUT/sample.txt" ]]; then
  printf 'FFChan plain text fixture.\nSecond line.\n' > "$OUT/sample.txt"
fi

echo "Fixtures ready in: $OUT"
ls -1 "$OUT" | grep -v '^\.' | sed 's/^/  /'
