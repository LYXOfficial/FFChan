<div align="center">

<img src="./icon.png" width="128" alt="FFChan" />

# FFChan

Alckan 的继任者喵，采用 C++23 / Qt 6 / Qt Quick 开发的跨平台本地媒体、图片、代码截图、文字编码与办公文档处理工具。

特别鸣谢：Gemini 4 Neon&Hydrogen / DeepSeek V4.1 Flash 1017

中文 | [English](./README.en.md)

</div>

> **移动端 fork**：Android 预览版 0.2.0 已可侧载，已接入文字、图片与基础音视频处理；代码截图、文档与 iOS / OHOS 尚未接入。构建、安装与当前范围见 [MOBILE.md](./MOBILE.md)。

> **纯本地运行**：所有文件均在你的设备上完成处理，不上传云端；任务写盘采用临时文件原子替换并默认开启覆盖提醒，不轻易损毁原文件。
>
> 核心工作台、后台队列与多平台打包体系已成型并配有完整手册；部分跨平台桌面集成（如非 KDE 的 Linux 桌面环境）与部分 Windows 硬件加速组合仍在持续实测完善中，欢迎试用与反馈。

## 功能概览

- **音视频处理**：常见及小众封装/编码互转、按本机显卡实测启用的硬解硬编（VA-API / AMF / NVENC / QSV / VideoToolbox）、时间段裁剪与按目标体积估算码率、实时 GPU 画面调色/滤镜/旋转/框选裁剪、外挂与内嵌字幕软硬处理及双语烧录预览、5 段 EQ / 混响 / 压缩器 / 限制器 / 响度标准化实时试听、音视频独立倒放与倍速、抽帧与调色板 GIF 导出；小众格式自动在后台生成兼容预览代理。
- **图片工坊**：支持 14 种常见及专业输出格式、GIF/WebP 动图逐帧选择与动静态导出、缩放插值、自由角度裁剪旋转与圆角、区域抠图（智能去背 / 边缘魔棒 / 全局色键 + 手动精修画笔）、滤镜调色、并排对照、多尺寸 ICO 生成，以及 1.44 亿像素以上超大图安全导出模式。
- **代码截图**：无需浏览器内核，纯本地渲染 28 种语言语法高亮、10 套配色方案、3 种边框样式、CJK 字体回落、自动换行与长代码分页导出，支持放大灯箱预览、一键复制剪贴板或导出 PNG / JPG / WebP。
- **办公文档**：内置零依赖引擎，开箱即可处理常见办公文档、文本/Markdown/数据格式互转与导出图片，原生支持 OFD 版式文件文本提取、页面渲染及导出 PDF/图片；扫描版 PDF 自动探测并提示改用图片 + OCR；本机安装有 Office / WPS / LibreOffice / Pandoc 时也可作为高保真后端调用。
- **文字编码**：十六进制（可切换加空格）/ 0x / 十进制 / 八进制 / 二进制 / C 与 Unicode 转义 / URL / 表单 / `%uXXXX` / HTML 实体 / Quoted-Printable / UTF-16·32 码元互转，手动选择格式并忽略无关空白；支持 UTF-8（含 BOM）/ UTF-16 / UTF-32 / GB18030 / GBK / GB2312 / Big5 / Shift_JIS / EUC-KR / Windows-1252 / ISO-8859-1 字符集转换；Base16 / 32 / 36 / 45 / 58 / 62 / 64 / 85 / 91 家族（含 URL-safe、Crockford、Bitcoin / Ripple / Flickr 字母表）编解码；MD4 / MD5 / SHA / SHA3 / BLAKE2 / CRC32 / CRC32C / Adler-32 摘要与需要密钥的 HMAC；可直接打开或拖入文本 / 二进制文件转换，并按输出字符集另存。
- **任务队列与桌面效率**：支持音视频并发排队、进度与 ETA、任务栏进度、暂停/继续/取消与命令日志；提供首次 6 步向导、全局拖放、系统托盘 / macOS 菜单栏图标、置顶悬浮拖放控件、Windows（含 Win11 一级菜单）/ Linux 原生右键菜单、各平台「打开方式」入口、macOS Dock 图标拖放，以及 `--tray` / `--action` 命令行快捷调用。

## 文档

| 文档 | 内容 |
|---|---|
| [使用手册 MANUAL.md](./MANUAL.md) | 每个页面怎么用、参数是什么意思、后台常驻与命令行 |
| [音视频格式 CODECS.md](./CODECS.md) | 容器 / 编码器 / 硬件加速 / 字幕 / HLS 支持范围 |
| [办公文档格式 DOCUMENTS.md](./DOCUMENTS.md) | 文档格式、转换引擎、PDF / OFD、超大文档保护 |
| [配置说明 CONFIG.md](./CONFIG.md) | 配置文件在哪、怎么手动改、损坏后怎么找回 |
| [构建指南 BUILDING.md](./BUILDING.md) | 在 Linux / Windows 上从源码构建与打包；macOS 通用包 / dmg（尽力而为） |
| [移动端 MOBILE.md](./MOBILE.md) | Android 预览版的当前范围、自适应布局、构建与侧载 |
| [开发文档](./docs/README.md) | 给改代码的人与 agent 的架构、模块说明与 CI 约定 |

## 获取与构建

- **自动发布（Windows / Linux / macOS）**：有新提交且通过 nightly 质量门后会自动发布带版本号的 Release：
  - **Windows（x64 / ARM64）**：提供安装程序 `FFChan-<版本>-windows-<arch>-setup.exe`（内置 FFmpeg，安装时可取消勾选，并自动处理 Win11 右键菜单证书），以及便携包 `<版本>-windows-<arch>_with_ffmpeg.zip`（完整，内置 FFmpeg）与 `<版本>-windows-<arch>.zip`（精简，不含 FFmpeg）。
  - **Linux（x64 / ARM64）**：提供 `.AppImage`（内含完整 Qt 运行时与 FFmpeg，开箱即用）与精简 `.tar.gz`（依赖系统 Qt/FFmpeg）。
  - **macOS（社区构建，尽力而为）**：nightly 构建和 `.github/workflows/macos.yml` 的 `v*` tag、手动触发、每周重建都会生成 `FFChan-macOS-arm64-<版本>.dmg`（Apple Silicon）与 `FFChan-macOS-x86_64-<版本>.dmg`（Intel，或 Apple Silicon + Rosetta 2）；默认 ad-hoc 签名，首次打开需在 Finder 里右键「打开」。
- **发行版安装包**：`.github/workflows/packages.yml` 在 Debian / Fedora / Arch 容器里构建 `.deb`、`.rpm`（x86_64 与 arm64）和 pacman 包（x86_64），依赖发行版 Qt/FFmpeg 运行时；构建方式、签名与已知限制见 [packaging/linux/README.md](./packaging/linux/README.md)。
- **从源码构建**：见 [BUILDING.md](./BUILDING.md)。从源码运行需本机安装 `ffmpeg` / `ffprobe`（也可在设置页手动指定或使用内置引导安装）。
- **配置与便携布局**：自身配置文件为 `ffchan_config.yaml` 与 `ffchan_history.json`，在可写目录（如便携包 / `.AppImage` 同目录）下随程序存放，安装到只读系统目录时自动回退至用户配置目录（详见 [CONFIG.md](./CONFIG.md)）。

```bash
# Linux
make && make run

# Windows（Visual Studio 开发者命令行）
nmake -f Makefile.win QT_DIR=C:\Qt\6.8.3\msvc2022_64
```

## 截图

![](https://img.0v0.my/2026/12/02/4def6ea7b6d13071.webp)

## 开源协议

移动端 fork 以 [GNU GPL v3](./LICENSE.md)（GPL-3.0-or-later）发布；上游 FFChan 原代码仍以 MIT 许可提供，原始 MIT 声明保留在 [LICENSE-MIT.md](./LICENSE-MIT.md)。

随包编译的第三方组件：

- `third_party/miniz`（MIT）——ZIP/OOXML 容器解包；
- `third_party/qsourcehighlite`（MIT）——代码截图语法高亮；
- `third_party/libmobi`（LGPL-3.0-or-later）——Kindle 电子书（`.mobi` / `.azw` / `.azw3`）解析，源码见该目录。libmobi 以未修改的源码静态链接，本项目源码完整提供，可按 LGPL 要求替换该库并重新构建。
