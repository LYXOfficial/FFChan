<div align="center">

<img src="./icon.png" width="128" alt="FFChan" />

# FFChan

Successor to Alckan — a local media, image, and document utility built with C++23 / Qt6 / QtQuick.

[中文](./README.md) | English

</div>

> **Note: This project is currently under active development. UI, behavior, and details change frequently; the feature descriptions below are for reference only.**

## What It Does

- **Audio & Video**: Common and niche container/codec transcoding, hardware acceleration probed against your actual GPU (VA-API / AMF / NVENC / QSV), single-range trimming, live GPU preview for color/filters/rotation/interactive crop, real-time audio mixing audition (5-band EQ, reverb, compressor, limiter, loudnorm), independent video/audio reverse, frame extraction, and video-to-GIF. Exotic formats that Qt Multimedia cannot play directly automatically build a compatible preview proxy in the background.
- **Images**: Static images and multi-frame GIF/WebP (frame picker, animated vs. static export, GIF palette & dithering options), scaling algorithms, cropping, rotation & rounded corners, region matting, filters/color adjustments, side-by-side compare, and custom multi-size ICO export.
- **Documents**: Local conversion and page-to-image export across common office formats, plain text, Markdown, and PDF, including native OFD text extraction; image-only PDFs are detected up front and reported with an OCR hint. LibreOffice/Pandoc are optional backends.
- **Task Queue**: Background queue with progress tracking, pause/resume/cancel, and command logs.

## Documentation

The user manuals are currently written in Chinese:

| Document | Contents |
|---|---|
| [MANUAL.md](./MANUAL.md) | Walkthrough of every page and option |
| [CODECS.md](./CODECS.md) | Containers, codecs, hardware acceleration, subtitles, HLS |
| [DOCUMENTS.md](./DOCUMENTS.md) | Office formats, conversion engines, PDF / OFD, large-document safeguards |
| [CONFIG.md](./CONFIG.md) | Where the config lives, manual editing, recovery |
| [BUILDING.md](./BUILDING.md) | Building and packaging from source on Linux / Windows |
| [Developer docs](./docs/README.md) | Architecture, module notes and CI conventions for contributors and coding agents |

## Downloads & Building

- **Releases**: A versioned formal release is published whenever new commits land. Windows (x64 / ARM64) ships `<version>-windows-<arch>.zip` (slim, no FFmpeg) and `<version>-windows-<arch>_with_ffmpeg.zip` (complete, recommended); Linux (x64 / ARM64) ships a `.AppImage` (complete Qt runtime + FFmpeg, ready to run) and a minimal `.tar.gz`.
- **Distribution packages**: `.github/workflows/packages.yml` builds `.deb`, `.rpm` and pacman packages inside Debian / Fedora / Arch containers; after the nightly quality gate they ship with the nightly release together with a GPG-signed `SHA256SUMS.txt` (a `v*` tag or a manual `release_tag` run can attach them too). Those packages do not bundle Qt/FFmpeg and rely on the distribution runtime; see [packaging/linux/README.md](./packaging/linux/README.md) for the build, signing and limitations.
- **Build from Source**: See [BUILDING.md](./BUILDING.md) (Chinese). Running from source needs `ffmpeg` and `ffprobe` (in `PATH` or configured in Settings); the official `.AppImage` and `_with_ffmpeg` bundles include them.
- **Portable config**: FFChan stores its own files as `ffchan_config.yaml` and `ffchan_history.json` next to the executable / `.AppImage` (falling back to the user config directory for read-only installs).

```bash
# Linux
make && make run

# Windows (Visual Studio Developer Command Prompt)
nmake -f Makefile.win QT_DIR=C:\Qt\6.8.3\msvc2022_64
```

## License

Licensed under the [MIT License](./LICENSE.md).
