# Bundled FFmpeg (Windows & Linux releases)

FFChan resolves FFmpeg in this order:

1. `<app-dir>/ffmpeg/ffmpeg.exe` (or `ffmpeg`, `bin/ffmpeg.exe`) when **Prefer bundled FFmpeg** is enabled (default).
2. The path configured in Settings.
3. `ffmpeg` from `PATH`.

The Windows nightly publishes **two ZIP variants** per architecture, plus a single installer:

- `FFChan-<version>-windows-<arch>.zip` — no bundled FFmpeg (smaller; needs FFmpeg in PATH or `ffmpeg/`).
- `FFChan-<version>-windows-<arch>_with_ffmpeg.zip` — **recommended**; bundles the pinned FFmpeg below.
- `FFChan-<version>-windows-<arch>-setup.exe` — NSIS installer; bundles the same FFmpeg payload as an
  **optional component (checked by default)**. Uncheck it on the components page for the slim layout.
  There is no separate `_with_ffmpeg` installer variant.

The `_with_ffmpeg` variant packages a pinned **FFmpeg n8.1.3 (GPL shared build)** from
[BtbN/FFmpeg-Builds](https://github.com/BtbN/FFmpeg-Builds), release tag
`autobuild-2026-11-30-12-45`:

- `ffmpeg/ffmpeg.exe`, `ffmpeg/ffprobe.exe`
- the shared FFmpeg DLLs required by those executables
- `ffmpeg/FFmpeg-LICENSE.txt` and `ffmpeg/BUNDLE-INFO.txt`

The GPL FFmpeg executables are separate processes (QProcess); they are not linked
into FFChan (which remains MIT). Distributing the binaries requires complying
with FFmpeg's GPL license and providing the corresponding source (see the
upstream BtbN release / FFmpeg source).

The bundled variant adds roughly 60–90 MB to the compressed release ZIP
depending on architecture. The slim ZIP is much smaller (tens of MB).
If you do not want the FFmpeg payload at all, drop the "Bundle stable FFmpeg"
step from `.github/workflows/nightly.yml`; the app then falls back to
Settings/PATH.

## App-local VC++ runtime (Windows)

`packaging/windows/package.ps1` also copies the x64/ARM64 MSVC runtime
(`vcruntime140*.dll`, `msvcp140*.dll`, `concrt140.dll`) next to `FFChan.exe` and
passes `--compiler-runtime` to `windeployqt`. This makes both Windows ZIPs start
on a clean Windows install (no VC++ redistributable) and inside a Wine prefix
whose `system32` lacks a matching 64-bit `MSVCP140.dll` (Windows loads the
app-local copy first).

## Linux AppImage

`packaging/linux/build-appimage.sh` bundles the Qt runtime, the QML modules
FFChan imports, and the distro `ffmpeg`/`ffprobe` executables together with their
shared libraries. The resulting `.AppImage` is self-contained: it does not need
system Qt or FFmpeg, and it stores `ffchan_config.yaml` / `ffchan_history.json`
next to the `.AppImage` file. The minimal `.tar.gz` artifacts remain available
for users who prefer the system runtime.
