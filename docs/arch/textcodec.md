# 文字编码（Text Codec）

> **职责**：在可读文本、字节表示（hex / 转义 / Base / Quoted-Printable 等）与常见字符集之间互转，并计算摘要；支持打开文本/二进制文件直接转换。
> **什么时候读**：改编码格式、字符集、桥接管线、Base 字母表、摘要算法或文件读取限制时。
> **代码入口**：`qml/pages/TextCodecPage.qml`、`qml/pages/textcodec/`、`src/services/TextCodecService.*`、`src/services/textcodec/`。
> **权威说明**：用户可见行为见 [MANUAL.md](../../MANUAL.md) 第七节。

## 1. 它在整体里的位置

- 入口是主窗口第 6 个标签页（`TextCodecPage`，索引 5），左侧 `TextCodecInputPanel` 收文本/文件，右侧 `TextCodecOutputPanel` 显示转换结果或摘要，中间 `TextCodecBridge` 显式展示字符集边界。拖放/外部打开在 `MainWindowDropRouter` 里按「当前页优先」直接把任意文件交给 `textCodecPage.loadFile()`（多文件只取第一个）。
- `Loader.cpp` 把 `TextCodecService` 注册为 context property `textCodec`；页面所有能力（转换、摘要、文件读写）都只调这个门面。
- 每个格式固定属于两类之一（`TextCodecFormats.isBytes()` / `isTextBasedFormat()`）：
  - **文本类**：`text`、`uescape`、`ubraces`、`html`、`unicode`、`urlunicode`、`utf16`、`utf32`。
  - **字节类**：`raw`（仅文件输入或输出）、`hex`、`hex0x`、`dec`、`oct`、`bin`、`escape`、`url`、`urlform`、`qp`、Base 全家。
- 字符集只出现在「文本 ↔ 字节」的边界，由 `TextCodecBridge` 按方向显式写明（读 / 写），同侧互转默认不经过字符集，可按需开启「经字节重解释 / 经文字转码」。
- 服务不参与任务队列、不写配置、不依赖 FFmpeg；纯 CPU、同步完成，QML 用 160/260 ms 防抖调用。

## 2. 代码地图

| 要找什么 | 去哪个文件 |
|---|---|
| QML 页面状态、转换/文件/保存逻辑 | `qml/pages/TextCodecPage.qml` |
| 格式目录、字符集目录、文本/字节分类 | `qml/pages/textcodec/TextCodecFormats.qml` |
| 字符集桥（0/1/2 步显式路由、`\u` 提示） | `qml/pages/textcodec/TextCodecBridge.qml` |
| 输入卡（来源格式、类型徽标、文件编码、文件信息） | `qml/pages/textcodec/TextCodecInputPanel.qml` |
| 输出卡（目标格式、选项、结果、另存说明） | `qml/pages/textcodec/TextCodecOutputPanel.qml` |
| 摘要列表与 HMAC 密钥 | `qml/pages/textcodec/TextCodecHashPanel.qml` |
| 标题 / 模式切换 / 状态条 | `qml/pages/textcodec/TextCodecHeader.qml` |
| 带二级子菜单的下拉选择器（字符集与来源/目标格式共用） | `qml/components/SubMenuComboBox.qml`、`qml/pages/textcodec/CharsetMenu.qml` |
| 服务门面（Q_INVOKABLE、桥接管线、文件 probe、保存） | `src/services/TextCodecService.cpp` |
| 字节表示（hex / dec / oct / bin / URL / URL form / QP） | `src/services/textcodec/TextCodecRepresentations.cpp`、`TextCodecExtra.cpp` |
| 文本表示（Unicode 转义 / HTML / U+ / UTF-16·32 码元 / `%uXXXX`） | `src/services/textcodec/TextCodecText.cpp`、`TextCodecExtra.cpp` |
| 字符集编解码与自动探测 | `src/services/textcodec/TextCodecCharset.cpp` |
| Base64/32/36/45/58/62/85/91 | `src/services/textcodec/TextCodecBase.cpp`、`TextCodecBase85.cpp` |
| 摘要 / CRC / Adler / HMAC | `src/services/textcodec/TextCodecHash.cpp` |
| 共享小工具（hex 解析、UTF-8 追加、hexdump） | `src/services/textcodec/TextCodecHelpers.h` |

## 3. 关键设计

### 3.1 单管线与「桥」

`TextCodecService::convert()` 统一走一条线：`decodeInput()` 得到文本或字节 → 走 0 / 1 / 2 步桥 → 渲染输出并记录 `m_lastSaveBytes`。

- **文本 → 字节**（1 步）：按 `writeCharset` 编码为字节。
- **字节 → 文本**（1 步）：按 `readCharset`（支持 `auto`）解码为文本，返回解析出的 `readCharset` 供桥展示。
- **同侧互转**（0 步，或 `viaBytes=true` 时 2 步）：
  - 文本 → 文本：默认直接转写（不编码），开启 `viaBytes` 后先按 `writeCharset` 存成字节、再按 `readCharset` 读回（修复乱码）。
  - 字节 → 字节：默认直接换写法（hex ↔ Base64 不经过字符集），开启 `viaBytes` 后先按 `readCharset` 读成文字、再按 `writeCharset` 存回字节（如 hex 形态下做 GBK ↔ UTF-8 转码）。

### 3.2 另存语义（所见即所存）

- 非 `raw` 目标：另存为按所选 `saveCharset`（默认 `utf-8`）编码输出框里的完整文本；所有字符集编码统一走 `encodeTextWithCharset(..., true)`，无法表示的字符（含 ``）自动替换为 `?` 并返回 `lossy` 警告（`iconv` 解码遇到非法字节同样容错替换为 ``）。
- `raw`（原始字节）目标：输出框显示前 8 KB 的 hexdump 预览，复制禁用，`m_lastSaveBytes` 存真正的原始字节。需要把十六进制 / Base64 还原为二进制文件、或把文本按指定字符集（如 GBK）写盘时，目标选 `raw` 即可。

### 3.3 字符集与转义

- 字符集 id：`auto`（仅「读」步骤与打开文件可用）、`utf-8`、`utf-8-bom`、`utf-16`（BOM/LE）、`utf-16-be-bom`、`utf-16le`、`utf-16be`、`utf-32`（BOM/LE）、`utf-32-be-bom`、`utf-32le`、`utf-32be`、`gb18030`、`gbk`、`gb2312`、`big5`、`shift_jis`、`euc-kr`、`ascii`、`windows-1252`、`iso-8859-1`（另接受内部 `raw`）。
- `CharsetMenu` 仅在「读」步骤与文件解码处开放 `allowAuto: true`；「写」步骤只列出明确字符集。
- `SubMenuComboBox` 的 hover/动画/关闭规则保持不变（首个分组立即展开，切组 110 ms、关闭 220 ms；`flyoutReveal` 唯一驱动；`CloseOnPressOutsideParent` + `closedAt`）。
- 字节型转义（`escape` / `url` / `urlform` / `qp`）中夹带的非 ASCII 字符：当 `readCharset` 指定为非 UTF 字符集时，`spellLiteralsInCharset()` 先把这些普通字符按该字符集写成对应字节转义再送入解码器，避免与桥上的字符集冲突。
- 输入选择 `escape` 但内容含 `\u` 时，`TextCodecBridge` 提示一键切换到 `uescape`。

### 3.4 输入默认与文件探测

- 输入无论粘贴什么内容，**默认一律按 `text`（纯文本）解释**，不做自动格式猜测。
- `loadFile(path, charset)` 按所选字符集解码（`auto` 走 BOM → 严格 UTF-8 → 无 BOM UTF-16 → CJK / Windows-1252 / ISO-8859-1），并始终保存 `m_loadedBytes` 且同时返回 `text` 与 `hexPreview`。除非文件编码解析失败（`!decoded.ok`）或文本超过 1 M 字符，否则默认强制以文本（`kind = "text"`）预览；用户手动将来源格式切为 `raw` 时切换为只读 hexdump 预览并直接消费 `m_loadedBytes`。文件上限 32 MB；输入上限 4 M 字符；预览上限 64 K 字符。
- 文本文件载入后会把 `writeCharset` 设为探测到的文件编码，方便直接把文本写回原编码字节。

### 3.5 摘要

摘要对输入解码后的字节计算；文本类输入先按桥上的 `writeCharset`（默认 UTF-8）编码，字节类输入直接计算。`computeHashes()` 输出 15 个单向摘要，填密钥后追加 6 个 HMAC。

## 4. 硬性规则（违反会坏）

- **默认输入永远是 `text`**：不要再加输入格式自动识别。
- **字节→字节默认不经过字符集**：只有用户显式打开「经文字转码」才走字符集。
- **格式 id 是 QML 与 C++ 的协议**：改 id 必须同步 `TextCodecFormats.qml`、`TextCodecService.cpp` 与文档。`hexraw` 已从界面移除，不要加回下拉框。
- **非 UTF 编码依赖平台能力**：Windows 用代码页 API，Unix 用 iconv；新增字符集必须同时在两侧映射并更新 `TextCodecFormats.qml`。
- **服务不返回中文文案**：错误用稳定 `errorCode`（`textCodec.error.*` 键）+ `errorArg`，QML 负责本地化；新错误必须同时补 `zh_CN` / `en`。
- **`raw` 来源只能来自已载入文件**：没有文件时返回 `rawSourceUnavailable`；`raw` 目标用于输出二进制字节。
- **两种 TextArea 的 text 绑定会被用户编辑打断**：程序化写入必须通过 `Connections` 回推。
- **大数 Base 必须保留 8 KB / 12K 字符上限**；**摘要不可逆**。

## 5. 常见改动怎么做

1. **加字节格式**：在 `TextCodecRepresentations.cpp` / `TextCodecExtra.cpp` 加 decode/encode → `TextCodecFormats.qml` 的 `byteIds` 加项 → 翻译 `textCodec.format.<id>`。
2. **加文本格式**：在 `TextCodecText.cpp` 加 `decodeTextFormat` / `encodeTextFormat` 分支并在 `isTextBasedFormat` 登记 → `TextCodecFormats.qml` 的 `textIds` 加项 → 翻译。
3. **加字符集**：`TextCodecCharset.cpp` 的 id/名称映射、UTF 或 OS 分支 → `TextCodecFormats.qml` 的 `charsetGroups` / `charsetNames` → `MANUAL.md` 第七节。
4. **加 Base 变体**：`TextCodecBase.cpp` / `TextCodecBase85.cpp` → `isBaseFormat()` 登记 → `TextCodecFormats.qml` 的 `baseIds` → 翻译。
5. **加摘要算法**：`TextCodecHash.cpp` 的 `kDigests` / `kHmacSpecs` 表加一行；QML `hashLabel()` 加显示名。

## 6. 验证

- 构建：`cmake --build build -j4`；冒烟：`tools/test/run-isolated.sh --offscreen timeout 2s ./build/src/FFChan`（期望 `EXIT=124`）。
- 手测基线：
  - 桥接：输入选十六进制 `c4 e3 ba c3`、输出选文本，桥显示「按 自动 解码为文字 · 识别为 GB18030」→「你好」；输入文本「你好」、输出十六进制、桥按 GBK 编码 → `C4 E3 BA C3`。
  - 乱码修复：文本 → 文本时点桥上的「＋ 经字节重解释」，设定「按 GBK 编码，再按 UTF-8 解码」，再点输出栏「反向」可复现/还原「锟斤拷」。
  - 二进制导出：十六进制输入 → 目标选「原始字节」→ 另存为即写入原始字节；打开 GBK 文件 → 目标选「原始字节」→ 桥上写字符集选 UTF-8 → 另存为即完成 GBK → UTF-8 转码写盘。
