# 模块文档索引（docs/arch）

> **职责**：每个主题一篇，讲清这块代码的入口、设计、硬规则、改动方式和验证方法。
> **什么时候读**：确定要改哪个模块之后；第一次进仓库请先读 [ARCHITECTURE.md](../ARCHITECTURE.md)。
> **维护**：改行为同步改对应文件；新增主题在本文 §2 登记。

## 1. 阅读顺序

1. [ARCHITECTURE.md](../ARCHITECTURE.md)：进程 / 线程、启动装配、context property、任务链路、配置流。
2. [STRUCTURE.md](../STRUCTURE.md)：完整目录树，定位文件。
3. 本文 §2 找到要改的模块，再读对应的 `arch/<主题>.md`。
4. 需要命令时看 [BUILD_AND_CI.md](../BUILD_AND_CI.md)；用户可见行为看仓库根目录的 [CODECS.md](../../CODECS.md)、[DOCUMENTS.md](../../DOCUMENTS.md)、[CONFIG.md](../../CONFIG.md)。
5. 动手前顺手查 [OPEN_ISSUES.md](../../.agents/OPEN_ISSUES.md)，别重复踩已知坑。

先看总览再读模块：模块文档只讲「这块怎么改」，跨模块的装配关系和配置流都在 ARCHITECTURE。

## 2. 模块索引

| 主题 | 代码位置 | 文档 | 什么时候读 |
|---|---|---|---|
| 媒体转码 / 预览 / 字幕 / 硬编 | `qml/pages/convert/`、`src/services/ffmpeg/`、`AudioPreviewEngine` | [media.md](media.md) | 动转码参数、预览管线、字幕、硬件加速、格式能力过滤 |
| 图片工坊 | `qml/pages/pictures/`、`src/services/image/` | [pictures.md](pictures.md) | 动裁剪 / 抠图 / 动图 / 大图 / ICO / 导出参数 |
| 代码截图 | `qml/pages/codeshot/`、`src/services/codeshot/` | [codeshot.md](codeshot.md) | 动高亮、字体回落、分页、画布缩放 |
| 办公文档与容器 | `src/services/document/`（含 `ofd/`）、`ZipMini.h` | [documents.md](documents.md) | 动格式矩阵、引擎回退、PDF / OFD、OOXML |
| 文字编码、字符集与摘要 | `qml/pages/textcodec/`、`src/services/textcodec/` | [textcodec.md](textcodec.md) | 动编码格式、自动识别、Base 字母表、摘要 / HMAC、文件读取限制 |
| 任务队列与单实例 | `src/core/queue/`、`TaskQueueManager`、`QueueFlyout.qml` | [queue.md](queue.md) | 动并发 / 取消 / 历史 / 输出安全 / 单实例锁 |
| 常驻 / 托盘 / 悬浮控件 / 右键菜单 | `src/app/AppShell.*`、`src/core/shell/`、`src/shell/` | [shell.md](shell.md) | 动系统集成、Linux 原生菜单、Windows 注册表 |
| 设置页 / 主题 / 配置 | `qml/pages/settings/`、`src/app/settings/`、`AppPaths` | [settings.md](settings.md) | 加设置项、改主题取色、改配置键 |
| 首次启动向导 | `qml/wizard/`、`src/services/linuxsetup/` | [wizard.md](wizard.md) | 动向导步骤、FFmpeg / 文档引擎安装 |
| Qt 6 / QML 坑点 | 全局 | [qml-pitfalls.md](qml-pitfalls.md) | 写新页面 / 控件、动动画 / 布局 / tooltip |
| 打包与安装程序 | `packaging/`、nightly / packages 产物 | [packaging.md](packaging.md) | 动 AppImage / deb / rpm / pacman / NSIS |

## 3. 每篇的统一结构

模块文档按同一骨架写，新增文档也照此填写：

| 部分 | 写什么 |
|---|---|
| 标题下的引用块 | 职责 / 什么时候读 / 代码入口 / 权威说明（有用户文档时才写） |
| `## 1. 它在整体里的位置` | 3–6 句：调用方、输入输出、相邻模块、一条最小数据流 |
| `## 2. 代码地图` | 表格：要找什么 → 去哪个文件 / 子目录 |
| `## 3. 关键设计` | 按主题分小节，每个设计点写「解决什么问题 → 现在怎么做」 |
| `## 4. 硬性规则（违反会坏）` | 每条带「为什么」和「违反后的症状」，宁可拆成多条短规则 |
| `## 5. 常见改动怎么做` | 编号步骤：改 A → B → 跑 C |
| `## 6. 验证` | 命令或手工步骤；没有自动化就写清手工路径 |

- 标题下那句话必须能让没读过代码的人知道这模块干嘛。
- 行内标识符用反引号，缩写首次出现给一句解释；一条 bullet 尽量 ≤120 字。
- 单文件目标 60–150 行，不为短丢信息，也不堆成无结构长文。

## 4. 维护规则

- **改行为就改文档**：动过的模块同步更新对应 `arch/<主题>.md`；跨模块规则改了同步 `AGENTS.md` 或 [ARCHITECTURE.md](../ARCHITECTURE.md)。
- **只链接，不复制**：用户可见行为链到根目录 [CODECS.md](../../CODECS.md) / [DOCUMENTS.md](../../DOCUMENTS.md) / [CONFIG.md](../../CONFIG.md)，构建命令链到 [BUILD_AND_CI.md](../BUILD_AND_CI.md)。
- **新增主题**：按 §3 骨架新建 `arch/<主题>.md`，再补进本文 §2 的索引表；README 索引漏登记等于文档不存在。
- **不写**：轮次报告、changelog、日期、归档截图；临时文件放 `.agents/_work/`。
- **规则要能执行**：每条硬规则带原因和症状；不确定的写法宁可写「见代码」，不要编造阈值或函数名。
- **模块文档不做入门教程**：全局概念放 [ARCHITECTURE.md](../ARCHITECTURE.md)，避免两处维护。
- **不复述代码**：只写结论和约束；代码改了先改结论，不贴大段实现。
- **只写当前事实**：过时结论直接改掉，不留「旧方案」段落。
- **用户文档不进 `docs/`**：使用说明留在仓库根目录。
