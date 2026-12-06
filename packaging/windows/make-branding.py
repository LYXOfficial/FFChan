#!/usr/bin/env python3
"""Regenerate the NSIS branding bitmaps from the application icon and palette.

The installer wears the same visual identity as the app, kept deliberately
quiet: the #F6F7FB canvas, #1A1D26 ink, a small mark + wordmark and a 2 px
teal -> pink accent line (no cards or large colour blocks).  The generated
BMPs are committed so building the installer never needs Pillow; run this
script only when the icon or the palette changes.

Requires: pillow (pip install pillow), plus a Latin bold font file.

Usage:
  python3 packaging/windows/make-branding.py
"""

from __future__ import annotations

import os
from pathlib import Path

from PIL import Image, ImageDraw, ImageFilter, ImageFont

ROOT = Path(__file__).resolve().parents[2]
OUT = Path(__file__).resolve().parent / "assets"
ICON = ROOT / "icon.png"

CANVAS = (246, 247, 251)   # #F6F7FB  app canvas
SURFACE = (255, 255, 255)  # #FFFFFF  card surface
INK = (26, 29, 38)         # #1A1D26  primary text
BORDER = (222, 226, 236)   # #DEE2EC  card border
MUTED = (96, 104, 123)     # #60687B  muted text
TEAL = (124, 201, 205)     # icon hair teal
PINK = (245, 177, 195)     # app fallback accent

SCALE = 4  # supersampling factor for crisp edges after downscale


def load_font(size: int) -> ImageFont.FreeTypeFont:
    candidates = [
        "/usr/share/fonts/TTF/DejaVuSans-Bold.ttf",
        "/usr/share/fonts/dejavu/DejaVuSans-Bold.ttf",
        "/usr/share/fonts/noto/NotoSans-Bold.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
        "C:/Windows/Fonts/segoeuib.ttf",
    ]
    for candidate in candidates:
        if os.path.exists(candidate):
            return ImageFont.truetype(candidate, size)
    raise SystemExit("no bold Latin font found; install DejaVu Sans")


def rounded(draw: ImageDraw.ImageDraw, box, radius: int, fill=None, outline=None, width: int = 1):
    draw.rounded_rectangle(box, radius=radius, fill=fill, outline=outline, width=width)


def gradient(size: tuple[int, int]) -> Image.Image:
    width, height = size
    image = Image.new("RGB", size)
    pixels = image.load()
    for x in range(width):
        t = x / max(1, width - 1)
        color = tuple(round(a + (b - a) * t) for a, b in zip(TEAL, PINK))
        for y in range(height):
            pixels[x, y] = color
    return image


def paste_icon(canvas: Image.Image, size: int, center_x: int, top: int):
    icon = Image.open(ICON).convert("RGBA")
    icon = icon.resize((size * SCALE, size * SCALE), Image.LANCZOS)
    left = (center_x - size // 2) * SCALE
    canvas.alpha_composite(icon, (left, top * SCALE))


def welcome_bitmap() -> Image.Image:
    """Quiet brand rail: no card, no heavy gradient, just mark + wordmark."""
    width, height = 164, 314
    image = Image.new("RGBA", (width * SCALE, height * SCALE), CANVAS + (255,))
    draw = ImageDraw.Draw(image)

    # Barely-there colour wash, so the page still feels like the app canvas.
    wash = Image.new("RGBA", image.size, (0, 0, 0, 0))
    wdraw = ImageDraw.Draw(wash)
    wdraw.ellipse(
        (int(-70 * SCALE), int(198 * SCALE), int(76 * SCALE), int(344 * SCALE)),
        fill=TEAL + (26,),
    )
    wdraw.ellipse(
        (int(104 * SCALE), int(-42 * SCALE), int(226 * SCALE), int(80 * SCALE)),
        fill=PINK + (22,),
    )
    wash = wash.filter(ImageFilter.GaussianBlur(22 * SCALE))
    image.alpha_composite(wash)

    paste_icon(image, 64, width // 2, 88)

    # Wordmark, then a 36 px accent hairline instead of the old card + dots.
    font = load_font(19 * SCALE)
    text = "FFChan"
    tdraw = ImageDraw.Draw(image)
    left, top, right, bottom = tdraw.textbbox((0, 0), text, font=font)
    tdraw.text(
        ((width * SCALE - (right - left)) // 2 - left, int(170 * SCALE) - top),
        text,
        font=font,
        fill=INK + (255,),
    )
    line = gradient((36 * SCALE, 2 * SCALE)).convert("RGBA")
    image.alpha_composite(line, (int((width - 36) / 2 * SCALE), int(202 * SCALE)))

    return image.resize((width, height), Image.LANCZOS).convert("RGB")


def header_bitmap() -> Image.Image:
    """Right-aligned wordmark on the white header strip; no repeated icon."""
    width, height = 150, 57
    image = Image.new("RGBA", (width * SCALE, height * SCALE), SURFACE + (255,))
    draw = ImageDraw.Draw(image)

    font = load_font(13 * SCALE)
    text = "FFChan"
    left, top, right, bottom = draw.textbbox((0, 0), text, font=font)
    text_width = right - left
    x = width - 10 - text_width // SCALE
    draw.text((x * SCALE, (height - (bottom - top) // SCALE) // 2 * SCALE - top), text, font=font, fill=INK + (255,))

    underline = gradient((text_width, 2 * SCALE)).convert("RGBA")
    image.alpha_composite(underline, (x * SCALE, 36 * SCALE))

    return image.resize((width, height), Image.LANCZOS).convert("RGB")


def shell_logos() -> dict[str, Image.Image]:
    """Square transparent icons packed inside FFChanShell.msix."""
    icon = Image.open(ICON).convert("RGBA")
    return {
        "shell-store-logo.png": icon.resize((50, 50), Image.LANCZOS),
        "shell-square-44.png": icon.resize((44, 44), Image.LANCZOS),
        "shell-square-150.png": icon.resize((150, 150), Image.LANCZOS),
    }


def main() -> None:
    OUT.mkdir(parents=True, exist_ok=True)
    welcome = welcome_bitmap()
    header = header_bitmap()
    welcome.save(OUT / "welcome.bmp", format="BMP")
    header.save(OUT / "header.bmp", format="BMP")
    # PNG previews for review (not used by NSIS).
    welcome.save(OUT / "welcome-preview.png")
    header.save(OUT / "header-preview.png")
    for filename, logo in shell_logos().items():
        logo.save(OUT / filename, format="PNG")
    print(f"wrote {OUT / 'welcome.bmp'} ({welcome.size[0]}x{welcome.size[1]})")
    print(f"wrote {OUT / 'header.bmp'} ({header.size[0]}x{header.size[1]})")
    print(f"wrote shell logos under {OUT}")


if __name__ == "__main__":
    main()
