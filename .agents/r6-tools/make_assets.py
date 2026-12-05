#!/usr/bin/env python3
"""Generate deterministic Round-6 manual-test assets.

Everything is written outside the repository (default
/media/Coding/.ffchan-tmp/r6/assets) so the working tree stays pristine.
"""
import os
import sys
import subprocess
import math

from PIL import Image, ImageDraw, ImageFont

OUT = sys.argv[1] if len(sys.argv) > 1 else "/media/Coding/.ffchan-tmp/r6/assets"
os.makedirs(OUT, exist_ok=True)


def font(size):
    for path in (
        "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
        "/usr/share/fonts/opentype/noto/NotoSansCJK-Bold.ttc",
    ):
        if os.path.exists(path):
            try:
                return ImageFont.truetype(path, size)
            except Exception:
                pass
    return ImageFont.load_default()


def marker_image(w, h):
    """Upright orientation/chirality test chart."""
    im = Image.new("RGB", (w, h), "white")
    d = ImageDraw.Draw(im)
    # Corner markers: red TL, green TR, blue BL, yellow BR.
    s = max(40, min(w, h) // 12)
    d.rectangle([0, 0, s, s], fill=(220, 30, 30))
    d.rectangle([w - s, 0, w - 1, s], fill=(30, 170, 60))
    d.rectangle([0, h - s, s, h - 1], fill=(30, 60, 220))
    d.rectangle([w - s, h - s, w - 1, h - 1], fill=(230, 210, 20))
    # Thick crosshair through the middle, asymmetric arms so direction is visible.
    t = max(8, min(w, h) // 40)
    d.rectangle([w // 5, h // 2 - t // 2, w * 4 // 5, h // 2 + t // 2], fill=(20, 20, 20))
    d.rectangle([w // 2 - t // 2, h // 5, w // 2 + t // 2, h * 4 // 5], fill=(20, 20, 20))
    # Centre disc.
    r = max(12, min(w, h) // 14)
    d.ellipse([w // 2 - r, h // 2 - r, w // 2 + r, h // 2 + r], fill=(200, 40, 160))
    # Labels.
    f = font(max(24, min(w, h) // 9))
    d.text((w // 2, max(4, h // 30)), "TOP", fill=(0, 0, 0), anchor="mt", font=f)
    d.text((w // 2, h - max(4, h // 30)), "BOTTOM", fill=(0, 0, 0), anchor="mb", font=f)
    f2 = font(max(18, min(w, h) // 16))
    d.text((w // 2, h // 2 + r + 10), "CENTER", fill=(0, 0, 0), anchor="mt", font=f2)
    # A short asymmetric tick at 1/4 width on the horizontal arm.
    d.rectangle([w // 4 - 4, h // 2 - 40, w // 4 + 4, h // 2], fill=(0, 140, 200))
    return im


def write_marker(name, w, h):
    im = marker_image(w, h)
    p = os.path.join(OUT, name)
    im.save(p)
    print("wrote", p, im.size)


def write_alpha(name, w, h):
    im = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    # Opaque red circle, semi-transparent blue square, hard diagonal edge.
    d.ellipse([w * 0.10, h * 0.10, w * 0.55, h * 0.75], fill=(220, 30, 30, 255))
    d.rectangle([w * 0.50, h * 0.30, w * 0.90, h * 0.90], fill=(30, 60, 220, 128))
    d.polygon([(w * 0.05, h * 0.90), (w * 0.45, h * 0.90), (w * 0.05, h * 0.55)],
              fill=(20, 180, 90, 255))
    p = os.path.join(OUT, name)
    im.save(p)
    print("wrote", p, im.size)


def write_aa_source(name, w, h):
    """High-frequency diagonals + circle on transparent bg for AA comparisons."""
    im = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    d.rectangle([0, 0, w - 1, h - 1], fill=(250, 250, 250, 255))
    step = 9
    for i in range(-h, w + h, step):
        d.line([(i, 0), (i + h, h)], fill=(10, 10, 10, 255), width=2)
    d.ellipse([w * 0.15, h * 0.2, w * 0.55, h * 0.8], outline=(230, 30, 30, 255), width=6)
    d.line([(w * 0.6, h * 0.1), (w * 0.95, h * 0.9)], fill=(30, 60, 220, 255), width=5)
    p = os.path.join(OUT, name)
    im.save(p)
    print("wrote", p, im.size)


def write_frames_gif(name, n=4, size=(480, 360)):
    frames = []
    colors = [(220, 40, 40), (40, 180, 60), (40, 60, 220), (230, 200, 30)]
    for i in range(n):
        im = Image.new("RGB", size, colors[i % len(colors)])
        d = ImageDraw.Draw(im)
        f = font(size[1] // 3)
        d.text((size[0] // 2, size[1] // 2), str(i + 1), fill="white",
               anchor="mm", font=f)
        d.rectangle([10, 10, 70, 70], fill="black")
        d.text((40, 40), str(i + 1), fill="white", anchor="mm", font=font(28))
        # Transparent hole for palette/alpha coverage.
        if i % 2 == 1:
            im = im.convert("RGBA")
            px = im.load()
            for y in range(size[1] // 2 - 30, size[1] // 2 + 30):
                for x in range(size[0] // 2 - 30, size[0] // 2 + 30):
                    px[x, y] = (0, 0, 0, 0)
        frames.append(im)
    p = os.path.join(OUT, name)
    frames[0].save(p, save_all=True, append_images=frames[1:], duration=500, loop=0,
                   disposal=2)
    print("wrote", p, "frames", len(frames))


def write_huge(name, w, h):
    """Asymmetric quadrant chart, written as PNG without a full RGB copy blowup."""
    im = Image.new("RGB", (w, h), (255, 255, 255))
    d = ImageDraw.Draw(im)
    d.rectangle([0, 0, w // 2, h // 2], fill=(210, 40, 40))
    d.rectangle([w // 2, 0, w, h // 2], fill=(40, 170, 60))
    d.rectangle([0, h // 2, w // 2, h], fill=(40, 70, 210))
    d.rectangle([w // 2, h // 2, w, h], fill=(220, 200, 30))
    t = max(20, min(w, h) // 60)
    d.rectangle([w // 4, h // 2 - t // 2, w * 3 // 4, h // 2 + t // 2], fill=(0, 0, 0))
    d.rectangle([w // 2 - t // 2, h // 4, w // 2 + t // 2, h * 3 // 4], fill=(0, 0, 0))
    d.text((w // 2, h // 2), "HUGE %dx%d" % (w, h), fill=(0, 0, 0), anchor="mm",
           font=font(max(24, min(w, h) // 20)))
    p = os.path.join(OUT, name)
    im.save(p)
    print("wrote", p, im.size)


def write_absurd(name, w, h):
    im = Image.new("P", (w, h), 0)
    pal = [0, 0, 0] + [200, 30, 30] + [0] * 762
    im.putpalette(pal)
    p = os.path.join(OUT, name)
    im.save(p)
    print("wrote", p, im.size)


def write_exif_rot(name, w, h):
    im = marker_image(w, h)
    exif = Image.Exif()
    exif[0x0112] = 6  # rotate 90 CW for display
    p = os.path.join(OUT, name)
    im.save(p, quality=92, exif=exif)
    print("wrote", p, "exif-orientation=6")


def run(cmd):
    print("+", " ".join(cmd))
    subprocess.run(cmd, check=True, stdout=subprocess.DEVNULL, stderr=subprocess.STDOUT)


def ffmpeg_clip(name, seconds=8, size="1280x720", extra=(), audio=True):
    p = os.path.join(OUT, name)
    cmd = ["ffmpeg", "-y", "-v", "error",
           "-f", "lavfi", "-i", "testsrc2=size=%s:rate=30:duration=%d" % (size, seconds)]
    if audio:
        cmd += ["-f", "lavfi", "-i", "sine=frequency=440:sample_rate=48000:duration=%d" % seconds]
        cmd += ["-c:a", "aac", "-b:a", "96k"]
    cmd += ["-c:v", "libx264", "-pix_fmt", "yuv420p", "-preset", "veryfast"]
    cmd += list(extra)
    cmd += [p]
    run(cmd)
    print("wrote", p)


def write_text(path, text):
    with open(path, "w", encoding="utf-8") as f:
        f.write(text)
    print("wrote", path)


def main():
    write_marker("land_1600x1000.png", 1600, 1000)
    write_marker("port_1000x1600.png", 1000, 1600)
    write_marker("square_1200x1200.png", 1200, 1200)
    write_marker("pano_2000x500.png", 2000, 500)
    write_alpha("alpha_1200x900.png", 1200, 900)
    write_aa_source("aa_source_1600x1000.png", 1600, 1000)
    write_frames_gif("anim_4f.gif", 4)
    write_frames_gif("anim_3f.webp", 3, (400, 300))
    write_exif_rot("exif_rot6_800x1200.jpg", 800, 1200)
    write_huge("huge_15000x10000.png", 15000, 10000)
    write_absurd("absurd_21000x19500.png", 21000, 19500)

    ffmpeg_clip("clip_a.mp4", 10)
    ffmpeg_clip("clip_b.mp4", 8, "960x540")
    ffmpeg_clip("clip_c.mp4", 6, "640x360")

    # Subtitle fixtures.
    write_text(os.path.join(OUT, "zh.srt"),
               "1\n00:00:00,500 --> 00:00:02,500\n第一句中文字幕\n\n"
               "2\n00:00:02,500 --> 00:00:04,500\n第二句：字幕测试\n\n"
               "3\n00:00:04,500 --> 00:00:07,500\n第三句 English mixed\n")
    write_text(os.path.join(OUT, "en.srt"),
               "1\n00:00:00,500 --> 00:00:02,500\nFirst subtitle line\n\n"
               "2\n00:00:02,500 --> 00:00:04,500\nSecond line EN\n\n"
               "3\n00:00:04,500 --> 00:00:07,500\nThird line EN\n")
    write_text(os.path.join(OUT, "zh.ass"),
               "[Script Info]\nScriptType: v4.00+\nPlayResX: 1280\nPlayResY: 720\n\n"
               "[V4+ Styles]\nFormat: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, "
               "OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, "
               "Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding\n"
               "Style: Default,Noto Sans CJK SC,36,&H00FFFFFF,&H000000FF,&H00000000,&H64000000,"
               "0,0,0,0,100,100,0,0,1,2,0,2,20,20,30,1\n\n"
               "[Events]\nFormat: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n"
               "Dialogue: 0,0:00:00.50,0:00:02.50,Default,,0,0,0,,ASS 第一句\n"
               "Dialogue: 0,0:00:02.50,0:00:04.50,Default,,0,0,0,,ASS 第二句\n"
               "Dialogue: 0,0:00:04.50,0:00:07.50,Default,,0,0,0,,ASS {\i1}italic{\\i0} 第三句\n")

    # Video with one embedded Chinese subtitle track.
    p = os.path.join(OUT, "embedded_zh.mkv")
    run(["ffmpeg", "-y", "-v", "error", "-i", os.path.join(OUT, "clip_a.mp4"),
         "-i", os.path.join(OUT, "zh.srt"),
         "-map", "0:v", "-map", "0:a?", "-map", "1:0",
         "-c:v", "copy", "-c:a", "copy", "-c:s", "srt",
         "-metadata:s:s:0", "language=zho",
         "-metadata:s:s:0", "title=中文内置轨", p])
    print("wrote", p)

    # Dual embedded subtitle tracks (zho + eng) in MKV.
    p2 = os.path.join(OUT, "embedded_dual.mkv")
    run(["ffmpeg", "-y", "-v", "error", "-i", os.path.join(OUT, "clip_a.mp4"),
         "-i", os.path.join(OUT, "zh.srt"), "-i", os.path.join(OUT, "en.srt"),
         "-map", "0:v", "-map", "0:a?", "-map", "1:0", "-map", "2:0",
         "-c:v", "copy", "-c:a", "copy", "-c:s", "srt",
         "-metadata:s:s:0", "language=zho", "-metadata:s:s:0", "title=中文轨",
         "-metadata:s:s:1", "language=eng", "-metadata:s:s:1", "title=English",
         "-disposition:s:0", "default", p2])
    print("wrote", p2)

    # Media-only (no audio) clip for audio path checks.
    ffmpeg_clip("clip_noaudio.mp4", 5, "640x360", audio=False)

    # Documents.
    write_text(os.path.join(OUT, "doc_sample.md"),
               "# 巡检测试文档\n\n这是第一段中文，包含 English mixed 文本。\n\n"
               "- 列表项 A\n- 列表项 B\n\n```\ncode block\n```\n\n"
               "| 列1 | 列2 |\n|---|---|\n| 值1 | 值2 |\n")
    write_text(os.path.join(OUT, "doc_sample.html"),
               "<html><head><title>巡检</title></head><body><h1>巡检标题</h1>"
               "<p>正文 paragraph with CJK 中文。</p></body></html>")
    write_text(os.path.join(OUT, "doc_sample.txt"), "纯文本行1\n第二行 English\n第三行\n")
    write_text(os.path.join(OUT, "demo.py"),
               "#!/usr/bin/env python3\n# 中文注释：计算阶乘\n"
               "def factorial(n):\n    \"\"\"返回 n 的阶乘 (factorial)\"\"\"\n"
               "    if n <= 1:\n        return 1\n    return n * factorial(n - 1)\n\n"
               "if __name__ == '__main__':\n    print(factorial(5))  # 输出 120\n")
    write_text(os.path.join(OUT, "demo.py"),
               open(os.path.join(OUT, "demo.py"), encoding="utf-8").read())
    write_text(os.path.join(OUT, "mixed.cpp"),
               "#include <string>\n// 中文注释 mixed comment\n"
               "int main() {\n  std::string s = \"中文与 English 混排\";\n"
               "  return s.size() > 0 ? 0 : 1;\n}\n")
    write_text(os.path.join(OUT, "long_code.py"),
               "\n".join("def func_%03d():  # 第 %d 行中文注释\n    return %d\n" % (i, i, i)
                        for i in range(1, 260)))

    # DOCX via pandoc, PDF via LibreOffice, scanned/encrypted PDFs.
    docx = os.path.join(OUT, "doc_sample.docx")
    run(["pandoc", os.path.join(OUT, "doc_sample.md"), "-o", docx])
    print("wrote", docx)
    run(["libreoffice", "--headless", "--norestore",
         "--convert-to", "pdf", "--outdir", OUT, docx])
    print("wrote", os.path.join(OUT, "doc_sample.pdf"))

    # Scanned PDF: one full-page image, no text layer.
    scan = marker_image(1240, 1754)
    scan.save(os.path.join(OUT, "scanned_page.png"))
    scan.convert("RGB").save(os.path.join(OUT, "scanned.pdf"), "PDF", resolution=150.0)
    print("wrote", os.path.join(OUT, "scanned.pdf"))

    # Encrypted PDF (owner/user passwords).
    run(["qpdf", "--encrypt", "user", "owner", "256", "--", 
         os.path.join(OUT, "doc_sample.pdf"), os.path.join(OUT, "encrypted.pdf")])
    print("wrote", os.path.join(OUT, "encrypted.pdf"))

    make_ofd()


def make_ofd():
    import zipfile
    ofd = os.path.join(OUT, "sample.ofd")

    def content(text):
        return (
            '<?xml version="1.0" encoding="UTF-8"?>\n'
            '<ofd:Page xmlns:ofd="http://www.ofdspec.org/2016">\n'
            '  <ofd:Content>\n'
            '    <ofd:Layer ID="10">\n'
            '      <ofd:TextObject ID="20" Boundary="10 10 600 80" Font="1" Size="12">\n'
            '        <ofd:TextCode X="10" Y="60">%s</ofd:TextCode>\n'
            '      </ofd:TextObject>\n'
            '    </ofd:Layer>\n'
            '  </ofd:Content>\n'
            '</ofd:Page>\n' % text)
    files = {
        "OFD.xml": ('<?xml version="1.0" encoding="UTF-8"?>\n'
                    '<ofd:OFD xmlns:ofd="http://www.ofdspec.org/2016" DocType="OFD" Version="1.0">\n'
                    '  <ofd:DocBody><ofd:DocRoot>Doc_0/Document.xml</ofd:DocRoot></ofd:DocBody>\n'
                    '</ofd:OFD>\n'),
        "Doc_0/Document.xml": ('<?xml version="1.0" encoding="UTF-8"?>\n'
                               '<ofd:Document xmlns:ofd="http://www.ofdspec.org/2016">\n'
                               '  <ofd:CommonData><ofd:MaxUnitID>100</ofd:MaxUnitID></ofd:CommonData>\n'
                               '  <ofd:Pages><ofd:Page ID="1" BaseLoc="Pages/Page_0/Content.xml"/></ofd:Pages>\n'
                               '</ofd:Document>\n'),
        "Doc_0/Pages/Page_0/Content.xml": content("第一页中文文本 OFD 巡检"),
    }
    with zipfile.ZipFile(ofd, "w", zipfile.ZIP_DEFLATED) as z:
        for k, v in files.items():
            z.writestr(k, v)
    print("wrote", ofd)

    # Encrypted OFD: presence of encryptions.xml must be rejected.
    enc = os.path.join(OUT, "encrypted.ofd")
    with zipfile.ZipFile(enc, "w", zipfile.ZIP_DEFLATED) as z:
        for k, v in files.items():
            z.writestr(k, v)
        z.writestr("encryptions.xml", "<ofd:EncryptInfo/>")
    print("wrote", enc)

    # Glyph-only OFD: TextCode contains no Unicode characters.
    glyph = os.path.join(OUT, "glyph_only.ofd")
    with zipfile.ZipFile(glyph, "w", zipfile.ZIP_DEFLATED) as z:
        for k, v in files.items():
            if k.endswith("Content.xml"):
                v = content("&#x45;")
            z.writestr(k, v)
    print("wrote", glyph)


if __name__ == "__main__":
    main()
