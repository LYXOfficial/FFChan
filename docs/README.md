# FFChan 开发文档（docs/）

> 这里只放**开发文档**：写给要改代码的人和 agent，讲代码入口、设计取舍、硬性规则和验证方式。
> 用户文档在仓库根目录。第一次进仓库先读 [ARCHITECTURE.md](ARCHITECTURE.md)。

---

## 1. 文档分层

| 层 | 位置 | 读者 | 写什么 |
|---|---|---|---|
| 开发文档 | `docs/`（本目录） | 改代码的人、agent | 代码入口 → 设计 → 规则（为什么）→ 验证 |
| 用户文档 | 仓库根目录 | 使用者、打包者 | 能做什么、怎么点、参数什么意思 |
| Agent 台账 | `.agents/` | agent 自己 | 已知问题、慢测方法论 |

仓库根目录的用户文档（不要搬进 `docs/`）：

| 文件 | 内容 |
|---|---|
| [README.md](../README.md) / [README.en.md](../README.en.md) | 项目介绍（中 / 英） |
| [MANUAL.md](../MANUAL.md) | 使用手册：每个页面怎么用 |
| [CODECS.md](../CODECS.md) | 格式 / 编码器支持清单（权威） |
| [DOCUMENTS.md](../DOCUMENTS.md) | 办公文档格式与转换引擎 |
| [CONFIG.md](../CONFIG.md) | 配置键、默认值与配置目录解析（权威） |
| [BUILDING.md](../BUILDING.md) | 从源码构建（Linux / Windows） |

`docs/` 下只有这些开发文档：

| 文件 | 内容 |
|---|---|
| [ARCHITECTURE.md](ARCHITECTURE.md) | 架构心智模型：进程 / 线程、启动装配、context property、任务链路、配置流 |
| [STRUCTURE.md](STRUCTURE.md) | 完整目录树 |
| [BUILD_AND_CI.md](BUILD_AND_CI.md) | 构建、5 个单测、CI、lint、隔离测试环境 |
| [arch/README.md](arch/README.md) | 模块文档索引与阅读顺序 |
| `arch/<主题>.md` | 单模块：入口、设计、硬规则、改动方式、验证 |

## 2. 推荐阅读顺序

1. [AGENTS.md](../AGENTS.md)：每次会话自动加载的铁律与模块地图。
2. [ARCHITECTURE.md](ARCHITECTURE.md)：先建立全局心智模型。
3. [STRUCTURE.md](STRUCTURE.md)：要动文件时查目录树。
4. [arch/README.md](arch/README.md)：定位要改的模块，再读对应 `arch/<主题>.md`。
5. [BUILD_AND_CI.md](BUILD_AND_CI.md)：需要构建、跑测试或看 CI 时。
6. [OPEN_ISSUES.md](../.agents/OPEN_ISSUES.md)、[TEST_METHODOLOGY.md](../.agents/TEST_METHODOLOGY.md)：动手前查已知坑。

## 3. 按任务找文档

| 你要做的 | 先读 | 再看 |
|---|---|---|
| 改媒体转码 / 预览 / 字幕 / 硬编 | [arch/media.md](arch/media.md) | [CODECS.md](../CODECS.md)、`src/services/ffmpeg/` |
| 改图片工坊 | [arch/pictures.md](arch/pictures.md) | `src/services/image/`、`qml/pages/pictures/` |
| 改代码截图 | [arch/codeshot.md](arch/codeshot.md) | `src/services/codeshot/`、`qml/pages/codeshot/` |
| 改办公文档 / OFD / OOXML | [arch/documents.md](arch/documents.md) | [DOCUMENTS.md](../DOCUMENTS.md)、`src/services/document/` |
| 改文字编码 / Base / 字符集 / 摘要 | [arch/textcodec.md](arch/textcodec.md) | `src/services/textcodec/`、`qml/pages/textcodec/` |
| 改任务队列 / 单实例 | [arch/queue.md](arch/queue.md) | `src/core/queue/`、`qml/components/QueueFlyout.qml` |
| 改托盘 / 悬浮控件 / 右键菜单 | [arch/shell.md](arch/shell.md) | `src/app/AppShell.*`、`src/core/shell/` |
| 加设置项 / 改主题 / 改配置键 | [arch/settings.md](arch/settings.md) | [CONFIG.md](../CONFIG.md)、`src/app/settings/` |
| 改首次向导 / FFmpeg 安装 | [arch/wizard.md](arch/wizard.md) | `qml/wizard/`、`src/services/linuxsetup/` |
| 写新页面 / 新控件 | [arch/qml-pitfalls.md](arch/qml-pitfalls.md) | `qml/components/`、`qml/pages/` |
| 改打包 / 安装程序 | [arch/packaging.md](arch/packaging.md) | `packaging/`、[BUILD_AND_CI.md](BUILD_AND_CI.md) |
| 看 CI / 构建失败 | [BUILD_AND_CI.md](BUILD_AND_CI.md) | [BUILDING.md](../BUILDING.md)、`tools/lint/` |

## 4. 谁是权威

- **代码结构**：以 [STRUCTURE.md](STRUCTURE.md) 为准；模块级细节以 `docs/arch/` 为准。
- **构建与测试命令**：以 [BUILD_AND_CI.md](BUILD_AND_CI.md) 为准。
- **用户可见行为**：以根目录 [CODECS.md](../CODECS.md)、[DOCUMENTS.md](../DOCUMENTS.md)、[CONFIG.md](../CONFIG.md)、[MANUAL.md](../MANUAL.md) 为准。
- 开发文档只链接这些权威说明，不整段复制；两处冲突时以代码和权威文档为准，并修正另一方。

## 5. 维护规则

- 行为变了就同步改文档：开发约定改 `AGENTS.md` 或对应的 `docs/arch/<主题>.md`；用户可见行为改根目录 [MANUAL.md](../MANUAL.md) / [CODECS.md](../CODECS.md) / [DOCUMENTS.md](../DOCUMENTS.md) / [CONFIG.md](../CONFIG.md)。不写 changelog。
- 新增模块：按 [arch/README.md](arch/README.md) 的统一骨架新建 `arch/<主题>.md`，再登记进模块索引。
- 不写轮次报告、不写日期、不放截图；临时文件放 `.agents/_work/`。
- 用户文档改动留在仓库根目录，不要放进 `docs/`。

## 6. 格式约定（新增 / 改文档时对照）

- **用户文档**：`# 标题` → `> 一句话定位 + 相关文档` → `## 一、二、三`；用「你」，给操作步骤和参数表格；不写类名 / 函数名 / 源码路径。
- **开发文档**：按 [arch/README.md](arch/README.md) §3 的骨架；标题下 blockquote 写清「职责 / 什么时候读 / 代码入口 / 权威说明」。
- **事实以代码为准**：不确定的阈值、函数名、平台行为不要写；写完回头对照源码。
- **不复制**：同一事实只写一处，另一处给链接。
- **不写**：日期、changelog、轮次报告、归档截图。
