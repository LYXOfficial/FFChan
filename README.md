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
- **文档处理**：常见办公文档与纯文本/Markdown/PDF 互转及导出图片，基础转换不强制依赖 LibreOffice，本机有安装时也可作为后端使用。
- **后台任务队列**：任务排队、进度显示、暂停/继续/取消以及命令日志查看。

## 获取与构建

- **每日构建（Nightly）**：GitHub Releases 中的 `nightly` 标签会自动构建 Windows（x64 / ARM64）和 Linux（x64 / ARM64）测试包。
- **从源码构建**：见 [BUILDING.md](./BUILDING.md)。运行时需要本机环境里有 `ffmpeg` 和 `ffprobe`（也可以在设置页手动填路径）。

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
