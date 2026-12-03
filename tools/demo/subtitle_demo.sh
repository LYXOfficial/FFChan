#!/usr/bin/env bash
# Generate deterministic subtitle demo media for manual review.
#
# Produces (in the output directory):
#   video.mp4            dark test clip with a quiet tone
#   zh.srt / en.srt      Simplified Chinese + English cues
#   single_zh.mp4        single-track burn-in (default style)
#   bilingual.mp4        zh main (bottom) + en sub (above, yellow bold)
#   special_style.mp4    zh top-aligned red/boxed + en bottom green
#   soft_multitrack.mkv  two soft tracks with language/title/default metadata
#   frames_*.png         one frame per export at t=5s
#   compare.png          single / bilingual / special side by side at t=5s
#
# Style mapping matches FFmpegService's force_style: #RRGGBB -> &H00BBGGRR.
# Usage: tools/demo/subtitle_demo.sh [output-dir]
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OUT="${1:-$ROOT/dist/subtitle-demo}"
FFMPEG="${FFMPEG:-ffmpeg}"
FPROBE="${FPROBE:-ffprobe}"
CJK_FONT="${CJK_FONT:-Sarasa Mono CL}"
LATIN_FONT="${LATIN_FONT:-DejaVu Sans}"

mkdir -p "$OUT"
cd "$OUT"

echo "==> video.mp4"
"$FFMPEG" -hide_banner -loglevel error -y \
  -f lavfi -i "gradients=s=640x360:d=10:c0=0x0b1220:c1=0x1b2a41:x0=0:y0=0:x1=640:y1=360:speed=0.05" \
  -f lavfi -i "sine=frequency=320:duration=10" \
  -c:v libx264 -preset veryfast -crf 22 -pix_fmt yuv420p \
  -c:a aac -b:a 96k -shortest video.mp4

cat > zh.srt <<'EOF'
1
00:00:01,000 --> 00:00:03,500
欢迎使用 FFChan 字幕预览

2
00:00:04,000 --> 00:00:06,500
第二条：主字幕在画面下方

3
00:00:07,000 --> 00:00:09,500
第三条：双语与样式演示
EOF

cat > en.srt <<'EOF'
1
00:00:01,000 --> 00:00:03,500
Welcome to the FFChan subtitle preview

2
00:00:04,000 --> 00:00:06,500
Second cue: the main track sits at the bottom

3
00:00:07,000 --> 00:00:09,500
Third cue: bilingual and style demo
EOF

# 1) single track, default style (white, 30pt, black outline, bottom, margin 30)
ZH_MAIN="FontName=${CJK_FONT},FontSize=30,PrimaryColour=&H00FFFFFF,OutlineColour=&H00000000,Outline=1.5,Shadow=0,MarginL=20,MarginR=20,MarginV=30,Alignment=2"
# 2) english secondary: same white as the main cue but smaller (18pt), stacked above it
EN_SUB="FontName=${LATIN_FONT},FontSize=18,PrimaryColour=&H00FFFFFF,OutlineColour=&H00000000,Outline=1.2,Shadow=0,MarginL=10,MarginR=10,MarginV=50,Alignment=2"
# 3) special: zh top centre 42pt red (#FF3030 -> &H003030FF) with yellow outline,
#    shadow, translucent box (BorderStyle=4 + BackColour &H80000000); en bottom green
ZH_SPECIAL="FontName=${CJK_FONT},FontSize=42,PrimaryColour=&H003030FF,OutlineColour=&H0000D7FF,Outline=3,Shadow=2,BackColour=&H80000000,BorderStyle=4,MarginL=40,MarginR=40,MarginV=18,Alignment=8"
EN_GREEN="FontName=${LATIN_FONT},FontSize=20,PrimaryColour=&H0040FF40,OutlineColour=&H00000000,Outline=1.2,Shadow=0,MarginL=20,MarginR=20,MarginV=24,Alignment=2"

# 0) the app's default style exactly: 24pt white, 1.5 black outline, no shadow/box,
#    margins 10/20, bottom centre, font auto-selected by language (Noto Sans CJK SC).
DEFAULT_STYLE="FontSize=24,PrimaryColour=&H00FFFFFF,OutlineColour=&H00000000,Outline=1.5,Shadow=0,MarginL=10,MarginR=10,MarginV=20,Alignment=2"

echo "==> default_style.mp4"
"$FFMPEG" -hide_banner -loglevel error -y -i video.mp4 \
  -vf "subtitles=zh.srt:force_style='${DEFAULT_STYLE}'" \
  -c:v libx264 -preset veryfast -crf 20 -c:a copy default_style.mp4

echo "==> single_zh.mp4"
"$FFMPEG" -hide_banner -loglevel error -y -i video.mp4 \
  -vf "subtitles=zh.srt:force_style='${ZH_MAIN}'" \
  -c:v libx264 -preset veryfast -crf 20 -c:a copy single_zh.mp4

echo "==> bilingual.mp4"
"$FFMPEG" -hide_banner -loglevel error -y -i video.mp4 \
  -vf "subtitles=zh.srt:force_style='${DEFAULT_STYLE}',subtitles=en.srt:force_style='${EN_SUB}'" \
  -c:v libx264 -preset veryfast -crf 20 -c:a copy bilingual.mp4

echo "==> special_style.mp4"
"$FFMPEG" -hide_banner -loglevel error -y -i video.mp4 \
  -vf "subtitles=zh.srt:force_style='${ZH_SPECIAL}',subtitles=en.srt:force_style='${EN_GREEN}'" \
  -c:v libx264 -preset veryfast -crf 20 -c:a copy special_style.mp4

echo "==> soft_multitrack.mkv"
"$FFMPEG" -hide_banner -loglevel error -y -i video.mp4 -i zh.srt -i en.srt \
  -map 0:v -map 0:a -map 1 -map 2 -c:v copy -c:a copy -c:s srt \
  -metadata:s:s:0 language=chi -metadata:s:s:0 title="简体中文" -disposition:s:0 default \
  -metadata:s:s:1 language=eng -metadata:s:s:1 title="English" -disposition:s:1 0 \
  soft_multitrack.mkv

echo "==> frames + comparison"
for name in default_style single_zh bilingual special_style; do
  "$FFMPEG" -hide_banner -loglevel error -y -ss 5 -i "${name}.mp4" -frames:v 1 \
    -vf "scale=640:360" "frames_${name}.png"
done
"$FFMPEG" -hide_banner -loglevel error -y \
  -i frames_default_style.png -i frames_single_zh.png -i frames_bilingual.png -i frames_special_style.png \
  -filter_complex "[0:v]drawtext=text='default':x=12:y=12:fontsize=20:fontcolor=white:box=1:boxcolor=black@0.6[a];\
[1:v]drawtext=text='single 30pt':x=12:y=12:fontsize=20:fontcolor=white:box=1:boxcolor=black@0.6[b];\
[2:v]drawtext=text='bilingual':x=12:y=12:fontsize=20:fontcolor=white:box=1:boxcolor=black@0.6[c];\
[3:v]drawtext=text='special style':x=12:y=12:fontsize=20:fontcolor=white:box=1:boxcolor=black@0.6[d];\
[a][b][c][d]hstack=inputs=4" compare.png

echo
echo "==> soft_multitrack.mkv streams"
"$FPROBE" -v error -select_streams s -show_entries stream=index,codec_name:stream_tags=language,title:stream_disposition=default,forced -of compact soft_multitrack.mkv
echo
echo "Outputs in: $OUT"
ls -la "$OUT"
