<div align="center">

<img src="./icon.png" width="128" alt="FFChan" />

# FFChan

Alckan 的继任者喵，采用 C++23 / Qt6 / QtQuick 开发的本地媒体、图片与文档处理小工具。

特别鸣谢：Gemini 4 Neon&Hydrogen / DeepSeek V4.1 Flash 1017

中文 | [English](./README.en.md)

</div>

> **注意：当前项目仍在频繁开发中，界面、交互和细节随时可能改动，下面的功能说明仅供参考，不保证与最新提交完全一致。**

## 大概能干什么

- **音视频处理**：常见及小众封装/编码互转、硬解硬编（按本机显卡实测启用 VA-API / AMF / NVENC / QSV 等）、单段裁剪、画面调色/滤镜/旋转/框选裁剪实时 GPU 预览、5 段 EQ / 混响 / 压缩器 / 限制器 / 响度标准化实时试听、音视频独立倒放、抽帧、转 GIF；小众格式预览不了时会自动在后台生成兼容预览代理。
- **图片处理**：常见静图与 GIF/WebP 动图（逐帧选择、动态/静态导出、GIF 调色板与抖动参数），缩放算法、裁剪、旋转圆角、区域抠图、滤镜调色、并排对照以及自定义多尺寸 ICO 生成。
- **文档处理**：常见办公文档与纯文本/Markdown/PDF 互转及导出图片，支持 OFD 版式文件文本提取；扫描版 PDF 会直接提示改用图片 + OCR，基础转换不强制依赖 LibreOffice，本机有安装时也可作为后端使用。
- **后台任务队列**：任务排队、进度显示、暂停/继续/取消以及命令日志查看。

## 文档

| 文档 | 内容 |
|---|---|
| [使用手册 MANUAL.md](./MANUAL.md) | 每个页面怎么用、参数是什么意思、后台常驻与命令行 |
| [音视频格式 CODECS.md](./CODECS.md) | 容器 / 编码器 / 硬件加速 / 字幕 / HLS 支持范围 |
| [办公文档格式 DOCUMENTS.md](./DOCUMENTS.md) | 文档格式、转换引擎、PDF / OFD、超大文档保护 |
| [配置说明 CONFIG.md](./CONFIG.md) | 配置文件在哪、怎么手动改、损坏后怎么找回 |
| [构建指南 BUILDING.md](./BUILDING.md) | 在 Linux / Windows 上从源码构建与打包 |
| [开发文档](./docs/README.md) | 给改代码的人与 agent 的架构、模块说明与 CI 约定 |

## 获取与构建

- **自动发布**：仓库会在有新提交时发布带版本号的正式 Release。Windows（x64 / ARM64）提供 `<版本>-windows-<arch>.zip`（精简，不含 FFmpeg）与 `<版本>-windows-<arch>_with_ffmpeg.zip`（完整，推荐）；Linux（x64 / ARM64）提供 `.AppImage`（内含完整 Qt 运行时与 FFmpeg，可直接运行）和精简 `.tar.gz`。
- **发行版安装包**：`.github/workflows/packages.yml` 在 Debian / Fedora / Arch 容器里分别构建 `.deb`、`.rpm`（x86_64 与 arm64）和 pacman 包（x86_64）；nightly 质量门通过后会随 nightly release 发布（推 `v*` tag 或手动指定 `release_tag` 也可补包）。包内不捆绑 Qt/FFmpeg，依赖发行版运行时，构建方法、签名与已知限制见 [packaging/linux/README.md](./packaging/linux/README.md)。
- **从源码构建**：见 [BUILDING.md](./BUILDING.md)。从源码运行需要本机有 `ffmpeg` / `ffprobe`（也可以在设置页手动填路径）；官方 `.AppImage` 与 `_with_ffmpeg` 包已内置。
- **便携配置**：自身文件为 `ffchan_config.yaml` 与 `ffchan_history.json`，保存在可执行文件 / `.AppImage` 同目录（只读安装位置则回退到用户配置目录）。

```bash
# Linux
make && make run

# Windows（Visual Studio 开发者命令行）
nmake -f Makefile.win QT_DIR=C:\Qt\6.8.3\msvc2022_64
```

## 截图

![](https://img.0v0.my/2026/12/02/4def6ea7b6d13071.webp)

## 开源协议

本项目基于 [MIT License](./LICENSE.md) 开源。

随包编译的第三方组件：

- `third_party/miniz`（MIT）——ZIP/OOXML 容器解包；
- `third_party/qsourcehighlite`（MIT）——代码截图语法高亮；
- `third_party/libmobi`（LGPL-3.0-or-later）——Kindle 电子书（`.mobi` / `.azw` / `.azw3`）解析，源码见该目录。libmobi 以未修改的源码静态链接，本项目源码完整提供，可按 LGPL 要求替换该库并重新构建。
