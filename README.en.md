<div align="center">

<img src="./icon.png" width="128" alt="FFChan" />

# FFChan

Successor to Alckan — a cross-platform local media, image, code-screenshot, text-encoding, and document utility built with C++23 / Qt 6 / Qt Quick.

Special thanks to Gemini 4 Neon & Hydrogen / DeepSeek V4.1 Flash 1017.

[中文](./README.md) | English

</div>

> **Mobile fork**: Android preview 0.2.0 can be sideloaded with Text Codec, pictures, and basic media processing. Code screenshots, documents, iOS, and OHOS are not ported yet. Build, installation, and current scope are in [MOBILE.md](./MOBILE.md) (Chinese).

> **100% local processing**: All files are processed on your own machine with no cloud uploads. Task outputs are written atomically via temporary files with overwrite confirmation enabled by default to protect source files.
>
> Core workspaces, background queue, and multi-platform installers/packages are ready and documented in the manuals. Some cross-platform desktop integrations (such as non-KDE Linux desktops) and Windows hardware-acceleration combinations are still being tested across real hardware — feedback and PRs are welcome.

## Features

- **Audio & Video**: Common and niche container/codec transcoding, hardware acceleration probed against your GPU (VA-API / AMF / NVENC / QSV / VideoToolbox), range trimming and target-size bitrate estimation, live GPU preview for color/filters/rotation/interactive crop, soft/hard subtitles with dual-subtitle burn-in preview, real-time audio mixing audition (5-band EQ, reverb, compressor, limiter, loudnorm), independent video/audio reverse & speed, frame extraction, and palette-tuned GIF export. Exotic formats automatically build a compatible preview proxy in the background.
- **Image Studio**: 14 static and professional output formats, multi-frame GIF/WebP frame picker and animated/static export, scaling algorithms, free-angle crop/rotation/rounded corners, region matting (smart background removal / edge wand / global chroma key + manual refinement brushes), filters & color adjustments, side-by-side compare, multi-size ICO export, and a safe conversion-only mode for ultra-large images above 144 MP.
- **Code Screenshots**: Browser-free native rendering with syntax highlighting for 28 languages, 10 color themes, 3 frame styles, CJK fallback font support, word wrap, and multi-page splitting for long files, with lightbox preview, clipboard copy, or PNG / JPG / WebP export.
- **Documents**: Zero-dependency built-in engine for common office formats, text/Markdown/data conversions, and image export, plus native OFD text extraction, rendering, and PDF/image export. Scanned image-only PDFs are detected up front with an OCR hint; local Office / WPS / LibreOffice / Pandoc can also be used as high-fidelity backends.
- **Text Codec**: Convert between hex (optional byte spacing) / 0x / decimal / octal / binary / C and Unicode escapes / URL / form / `%uXXXX` / HTML entities / Quoted-Printable / UTF-16·32 code units, with manual format selection and whitespace-tolerant parsing; convert charsets between UTF-8 (with optional BOM) / UTF-16 / UTF-32 / GB18030 / GBK / GB2312 / Big5 / Shift_JIS / EUC-KR / Windows-1252 / ISO-8859-1; encode and decode the Base16 / 32 / 36 / 45 / 58 / 62 / 64 / 85 / 91 family (URL-safe, Crockford, Bitcoin / Ripple / Flickr alphabets); compute MD4 / MD5 / SHA / SHA3 / BLAKE2 / CRC32 / CRC32C / Adler-32 digests and keyed HMAC; open or drop text and binary files directly, and save text results in the selected output charset.
- **Queue & Desktop Integration**: Concurrent video/audio queue with progress/ETA, taskbar progress, pause/resume/cancel, and command logs; plus a 6-step first-run wizard, global drag-and-drop, system tray / macOS menu-bar status item, always-on-top floating drop widget, native Windows (including Windows 11 top-level menu) and Linux context menus, "Open With" registration on every platform, macOS Dock-icon drops, and `--tray` / `--action` CLI shortcuts.

## Documentation

The user manuals are currently written in Chinese:

| Document | Contents |
|---|---|
| [MANUAL.md](./MANUAL.md) | Walkthrough of every page, option, tray residency, and CLI |
| [CODECS.md](./CODECS.md) | Containers, codecs, hardware acceleration, subtitles, HLS |
| [DOCUMENTS.md](./DOCUMENTS.md) | Office formats, conversion engines, PDF / OFD, large-document safeguards |
| [CONFIG.md](./CONFIG.md) | Where the config lives, manual editing, recovery |
| [BUILDING.md](./BUILDING.md) | Building and packaging from source on Linux / Windows (macOS: best-effort per-architecture dmg) |
| [MOBILE.md](./MOBILE.md) | Android preview scope, adaptive layout, build, and sideload (Chinese) |
| [Developer docs](./docs/README.md) | Architecture, module notes and CI conventions for contributors and coding agents |

## Downloads & Building

- **Automated Releases (Windows / Linux / macOS)**: When new commits pass the nightly quality gate, a versioned release is published automatically:
  - **Windows (x64 / ARM64)**: NSIS installer `FFChan-<version>-windows-<arch>-setup.exe` (bundles FFmpeg optionally and handles the Win11 context-menu certificate automatically), plus portable archives `<version>-windows-<arch>_with_ffmpeg.zip` (complete, recommended) and `<version>-windows-<arch>.zip` (slim, no FFmpeg).
  - **Linux (x64 / ARM64)**: `.AppImage` (bundles full Qt runtime + FFmpeg, ready to run) and a minimal `.tar.gz` (relies on system Qt/FFmpeg).
  - **macOS (community, best effort)**: nightly builds and `.github/workflows/macos.yml` (on `v*` tags, manual dispatches, or the weekly rebuild) produce `FFChan-macOS-arm64-<version>.dmg` (Apple Silicon) and `FFChan-macOS-x86_64-<version>.dmg` (Intel or Apple Silicon with Rosetta 2); ad-hoc signed by default, so the first launch needs Finder's right-click "Open".
- **Distribution packages**: `.github/workflows/packages.yml` builds `.deb` and `.rpm` packages (x86_64 and arm64) plus x86_64 pacman packages inside Debian / Fedora / Arch containers, relying on the distribution's Qt/FFmpeg runtime. See [packaging/linux/README.md](./packaging/linux/README.md) for details, signing, and limitations.
- **Build from Source**: See [BUILDING.md](./BUILDING.md) (Chinese). Running from source requires `ffmpeg` and `ffprobe` (in `PATH`, configured in Settings, or installed via the guided setup).
- **Portable & Installed Config**: FFChan stores `ffchan_config.yaml` and `ffchan_history.json` beside the executable / `.AppImage` when writable, and automatically falls back to the user config directory for read-only system installs (see [CONFIG.md](./CONFIG.md)).

```bash
# Linux
make && make run

# Windows (Visual Studio Developer Command Prompt)
nmake -f Makefile.win QT_DIR=C:\Qt\6.8.3\msvc2022_64
```

## Screenshot

![](https://img.0v0.my/2026/12/02/4def6ea7b6d13071.webp)

## License

This mobile fork is licensed under the [GNU GPL v3](./LICENSE.md) (GPL-3.0-or-later). The upstream FFChan code remains available under the MIT License; its notice is kept in [LICENSE-MIT.md](./LICENSE-MIT.md).

Bundled third-party components:

- `third_party/miniz` (MIT) — ZIP/OOXML container unpacking;
- `third_party/qsourcehighlite` (MIT) — syntax highlighting for Code Screenshots;
- `third_party/libmobi` (LGPL-3.0-or-later) — Kindle ebook (`.mobi` / `.azw` / `.azw3`) parsing, source located in that directory. `libmobi` is statically linked from unmodified source; full source is provided so it can be replaced and rebuilt under the LGPL terms.
