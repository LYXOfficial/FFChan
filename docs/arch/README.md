# 模块架构与避坑要点（docs/arch）

> **什么时候读**：要改某个模块之前，先读对应文件。`AGENTS.md` 只留「到处都适用的铁律」，模块级细节都在这里。
> **维护**：改行为时同步改对应文件；本目录每个文件都必须在下面的表里出现（`tools/docs/check_agent_docs.py` 会检查孤儿文件）。

| 主题 | 代码位置 | 文档 | 什么时候读 |
|---|---|---|---|
| 媒体转码 / 预览 / 字幕 / 硬编 | `qml/pages/convert/`、`src/services/ffmpeg/`、`AudioPreviewEngine` | [media.md](media.md) | 动转码参数、预览管线、字幕、硬件加速、格式能力过滤 |
| 图片工坊 | `qml/pages/pictures/`、`src/services/image/` | [pictures.md](pictures.md) | 动裁剪/抠图/动图/大图/ICO/导出参数 |
| 代码截图 | `qml/pages/codeshot/`、`src/services/codeshot/` | [codeshot.md](codeshot.md) | 动高亮、字体回落、分页、画布缩放 |
| 办公文档与容器 | `src/services/document/`（含 `ofd/`）、`ZipMini.h` | [documents.md](documents.md) | 动格式矩阵、引擎回退、PDF/OFD、OOXML |
| 任务队列与单实例 | `src/core/queue/`、`TaskQueueManager`、`QueueFlyout.qml` | [queue.md](queue.md) | 动并发/取消/历史/输出安全/单实例锁 |
| 常驻 / 托盘 / 悬浮控件 / 右键菜单 | `src/app/AppShell.*`、`src/core/shell/`、`src/shell/` | [shell.md](shell.md) | 动系统集成、Linux 原生菜单、Windows 注册表 |
| 设置页 / 主题 / 配置 | `qml/pages/settings/`、`src/app/settings/`、`AppPaths` | [settings.md](settings.md) | 加设置项、改主题取色、改配置键 |
| 首次启动向导 | `qml/wizard/`、`src/services/linuxsetup/` | [wizard.md](wizard.md) | 动向导步骤、FFmpeg/文档引擎安装 |
| Qt 6 / QML 坑点 | 全局 | [qml-pitfalls.md](qml-pitfalls.md) | 写新页面/控件、动动画/布局/tooltip |
| 打包与安装程序 | `packaging/`、nightly/packages 产物 | [packaging.md](packaging.md) | 动 AppImage / deb / rpm / pacman / NSIS |
