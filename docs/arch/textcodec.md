# 文字编码（Text Codec）

> **职责**：在可读文本、字节表示（hex / 转义 / Base / Quoted-Printable 等）与常见字符集之间互转，并计算摘要；支持打开文本/二进制文件直接转换。
> **什么时候读**：改编码格式、字符集、自动识别、Base 字母表、摘要算法或文件读取限制时。
> **代码入口**：`qml/pages/TextCodecPage.qml`、`qml/pages/textcodec/`、`src/services/TextCodecService.*`、`src/services/textcodec/`。
> **权威说明**：用户可见行为见 [MANUAL.md](../../MANUAL.md) 第七节。

## 1. 它在整体里的位置

- 入口是主窗口第 5 个标签页（`TextCodecPage`），左侧 `TextCodecInputPanel` 收文本/文件，右侧 `TextCodecOutputPanel` 显示转换结果或摘要。拖放/外部打开在 `MainWindowDropRouter` 里按「当前页优先」直接把任意文件交给 `loadDroppedFile()`（多文件只取第一个）。
- `Loader.cpp` 把 `TextCodecService` 注册为 context property `textCodec`；页面所有能力（转换、识别、摘要、文件读写）都只调这个门面。
- 两种输入形态：**字节格式**（hex / Base / 转义 / QP / 原始文件）和 **文本格式**（文本、Unicode 转义、HTML 实体、UTF-16/32 码元等）。字符集只出现在「文本 ↔ 字节」的边界：
  - 字节来源 → 文本 / 文本型目标：用**输入字符集**把字节解成 Unicode；
  - 文本来源 → 字节型目标 / 保存文本：用**输出字符集**把 Unicode 写成字节。
- 同一 `QByteArray` 的字节表示互转（hex → base64、转义 → 二进制）不经过字符集，避免把任意二进制误当文本。
- 服务不参与任务队列、不写配置、不依赖 FFmpeg；纯 CPU、同步完成，QML 用 160/260 ms 防抖调用。

## 2. 代码地图

| 要找什么 | 去哪个文件 |
|---|---|
| QML 页面状态、转换/文件/保存逻辑 | `qml/pages/TextCodecPage.qml` |
| 格式目录、字符集目录、分组顺序 | `qml/pages/textcodec/TextCodecFormats.qml` |
| 输入卡（来源格式、自动识别徽标、文件信息） | `qml/pages/textcodec/TextCodecInputPanel.qml` |
| 输出卡（目标格式、选项、结果、按钮） | `qml/pages/textcodec/TextCodecOutputPanel.qml` |
| 摘要列表与 HMAC 密钥 | `qml/pages/textcodec/TextCodecHashPanel.qml` |
| 标题 / 模式切换 / 字符集选择 / 状态条 | `qml/pages/textcodec/TextCodecHeader.qml` |
| 带二级子菜单的下拉选择器（字符集与来源/目标格式共用） | `qml/components/SubMenuComboBox.qml`、`qml/pages/textcodec/CharsetMenu.qml` |
| 服务门面（Q_INVOKABLE、文件 probe、保存） | `src/services/TextCodecService.cpp` |
| 字节表示（hex / dec / oct / bin / URL / URL form / QP） | `src/services/textcodec/TextCodecRepresentations.cpp`、`TextCodecExtra.cpp` |
| 文本表示（Unicode 转义 / HTML / U+ / UTF-16·32 码元 / `%uXXXX`） | `src/services/textcodec/TextCodecText.cpp`、`TextCodecExtra.cpp` |
| 字符集编解码与自动探测 | `src/services/textcodec/TextCodecCharset.cpp` |
| 自动识别评分 | `src/services/textcodec/TextCodecDetect.cpp` |
| Base64/32/36/45/58/62/85/91 | `src/services/textcodec/TextCodecBase.cpp`、`TextCodecBase85.cpp` |
| 摘要 / CRC / Adler / HMAC | `src/services/textcodec/TextCodecHash.cpp` |
| 共享小工具（hex 解析、UTF-8 追加、hexdump） | `src/services/textcodec/TextCodecHelpers.h` |

## 3. 关键设计

### 3.1 文本 / 字节双通道

`isTextBasedFormat()` 把格式分成两类：

- **文本型**：`text`、`uescape`、`ubraces`、`html`、`unicode`、`urlunicode`、`utf16`、`utf32`。输入经 `decodeTextFormat()` 直接得到 `QString`；输出经 `encodeTextFormat()` 直接写回文本。文本→文本默认保持 Unicode 不变；只有开启 `reinterpret` 时才按输入字符集编码、输出字符集解码。
- **字节型**：hex/0x/hexraw、dec/oct/bin、escape、url、urlform、qp、base16/32/…/91；`raw` 只作为已载入文件的来源，不再出现在目标格式下拉框。输入经 `decodeTextRepresentation()` / `decodeBase()` 得到 `QByteArray`，输出走对应的编码函数。

`TextCodecService` 根据来源与目标类型决定是否经过字符集：字节→文本/文本型目标先 `decodeBytesWithCharset()`；文本→字节型目标或保存文本先用 `encodeTextWithCharset()`。字节→字节只做表示转换。

### 3.2 字符集

字符集 id：`auto`（仅解码）、`raw`（仅输入，按 ISO-8859-1 逐字节映射）、`utf-8`、`utf-8-bom`、`utf-16`（BOM/LE）、`utf-16le`、`utf-16be`、`utf-32`（BOM/LE）、`utf-32le`、`utf-32be`、`gb18030`、`gbk`、`gb2312`、`big5`、`shift_jis`、`euc-kr`、`windows-1252`、`iso-8859-1`。GB2312 在 Unix 走 iconv 的严格 GB2312，Windows 共用 CP936（GBK 超集）。`utf-8-bom` 解码时剥离 `EF BB BF`，编码时写入该前缀；`utf-16`/`utf-32` 编码固定写小端 BOM（`FF FE` / `FF FE 00 00`），`utf-16-be-bom`/`utf-32-be-bom` 编码写大端 BOM（`FE FF` / `00 00 FE FF`）；解码一律按 BOM 支持大小端。源/目标字符集选择器由 `CharsetMenu.qml` 提供，来源/目标格式选择器直接用同一套 `qml/components/SubMenuComboBox.qml`：自绘 Popup 以沿用主题，不使用原生 Menu；左栏是顶层条目 + 分组行（字符集为 UTF-8/16/32/中日韩/其他，格式为文本/字节与转义/Unicode 与标记/Base 编码），悬停分组在右栏展开二级 flyout。分组数据来自 `TextCodecFormats.qml`（格式的 `header` 行即分组标题，`buildGroups()` 据此生成），所以加格式不用改选择器。

子菜单的 hover 规则（`SubMenuComboBox.qml`）：首个分组立即展开；已在展开状态时切到别的分组要等 110 ms，关闭要等 220 ms，指针进入右栏即取消——避免斜向移动时被别的行打断。flyout 的出现/位移/高度各由独立动画驱动，`flyoutReveal` 是透明度、位移与缩放的唯一来源，不要再给同一属性叠 `Behavior`，否则会和显式动画打架而抖动。切组时条目**不做淡入**：每个分组各有一个预先建好的 `ListView`（`Repeater` 按 `groups` 生成），切组只切 `visible`。共用一个 `ListView` 换 model 会有一帧没行，再叠一个从 30% 起步的内容淡入，切 hover 时面板就会黑一下。重复悬停当前分组不重播入场动画；点击分组行等同立即展开（触屏/触控板可用）。

再点一下控件本身要能关掉弹窗：`closePolicy` 用 `CloseOnPressOutsideParent`（按控件也算按在外面），控件的 `MouseArea` 按下即关闭、点击才打开，并用 `closedAt` 时间戳挡掉「同一次按压先被策略关掉、随后点击又把它打开」的情况。弹窗进出场动画与 `AppComboBox` 保持一致（进场 opacity + scale 0.96→1.0 / 150 ms OutCubic，退场 opacity + scale 1.0→0.97 / 110 ms InCubic），改动画时两处一起改。

- UTF 系列用 Qt 的 `QStringDecoder` / `QStringEncoder`；Latin-1 与 Windows-1252 为手写表。
- 其余编码：Linux/macOS 走 iconv（CMake `FindIconv`，未找到时只保留 UTF/Latin-1/1252）；Windows 走 `MultiByteToWideChar` / `WideCharToMultiByte` 代码页。
- `auto` 探测顺序：BOM → 严格 UTF-8（可打印率 ≥85%）→ 无 BOM UTF-16（按 NUL 分布）→ GB18030 / Big5 / Shift_JIS / EUC-KR（可打印率 + 对应文字比例）→ ISO-8859-1。
- 编码不可表示时返回 `charsetEncodeFailed`，解码不完整时返回 lossy 标记（UTF 替换字符）或 `charsetDecodeFailed`。

### 3.3 输出选项

「大写 / 加空格 / 填充 / 换行」只影响编码方向：`uppercase` 默认开启，作用于 hex 与 Base16；`spaced` 默认在 **hex** 为开、Base 系列为关，对十六进制按字节、Base16 按 2 字符、Base32 按 8 字符、Base64 按 4 字符、Base85 按 5 字符、其余 Base 按 8 字符分组；decimal/octal/binary、0x hex、Base45 及转义/URL/HTML 的空格属于语法，不提供空格开关。输入永远接受带空格、连写、逗号、`0x` 前缀等写法。`padding` 作用于 Base32/Base64。`wrap` + `wrapWidth`（16–200，默认 76）作用于所有空白不敏感输出：hex/dec/oct/bin/Unicode/UTF 码元与 Base16/32/36/45/58/62/64/85/91；有空格分隔时按 token 折行，紧凑输出按字符折行，Base45 的字母表含空格所以始终按字符折行。`hexraw` 仅保留在 C++ 兼容层，QML 不再单列，自动识别也归并为 `hex`。另有一个仅对 text→text 生效的 `reinterpret` 开关：按输入字符集编码左侧文本、再按输出字符集解码，用于修复乱码；默认关闭。

### 3.4 来源格式

来源格式**不再自动识别**，页面默认 `text`，用户手动选择 hex/Base/转义等。`loadFile()` 内部仍会调用 `detectTextRepresentation()` 并在结果里返回 `detected`/`confidence` 供将来使用，但 UI 不据其改来源格式，也不显示格式徽标；文件内容按用户选择的格式处理，二进制文件仍走 `raw` 来源。

### 3.5 文件探测与限制

`loadFile(path, charset)` 按所选字符集解码（`auto` 走 3.2 的探测）；解码失败或可打印率不足时按二进制载入并返回 hexdump 预览。文本文件超过 1 M 字符退化为二进制预览；文件上限 32 MB；输入上限 4 M 字符。转换结果只把前 64 K 字符交给 QML 预览，完整结果保存在服务里供复制/另存，避免大字符串拖垮 TextArea。QML 在 `auto` 命中字符集后会把「输入字符集」同步为检测结果，并把「输出字符集」默认保持在「跟随输入」，因此 hex/base 输出可复现原文件字节。

### 3.6 摘要

摘要对来源解码后的字节计算；文本型来源先按输入字符集编码（默认 UTF-8）。`computeHashes()` 输出 MD4 / MD5 / SHA-1 / 224 / 256 / 384 / 512 / SHA3-256 / SHA3-512 / BLAKE2b-256 / BLAKE2b-512 / BLAKE2s-256 / CRC32 / CRC32C / Adler-32；密钥非空时追加 HMAC-MD5 / SHA-1 / 224 / 256 / 384 / 512。CRC32 用 zlib，CRC32C/Adler-32 自行计算，统一按大端 4 字节转 hex / Base64。

## 4. 硬性规则（违反会坏）

- **字节→字节不经过字符集**：把 PNG 的 hex 转 Base64 时绝不能按文本解码，否则会损坏任意二进制数据。
- **格式 id 是 QML 与 C++ 的协议**：改 id 必须 `TextCodecFormats.qml`、`TextCodecDetect.cpp`、`TextCodecService.cpp` 与文档同步。`hexraw` 已从界面移除，不要再加回下拉框。
- **字符集只出现在文本边界**：新增字节格式不要接受/依赖 charset；新增文本格式必须走 `decodeTextFormat` / `encodeTextFormat`。
- **非 UTF 编码依赖平台能力**：Windows 用代码页 API，Unix 用 iconv；新增字符集必须同时在两侧映射（`windowsCodePage` / `iconvName`）并更新 QML 列表。
- **服务不返回中文文案**：错误用稳定 `errorCode`（`textCodec.error.*` 键）+ `errorArg`，QML 负责本地化；新错误必须同时补 `zh_CN` / `en`。
- **`raw` 来源只能来自已载入文件**：没有文件时返回 `rawSourceUnavailable`；`raw` 字符集只用于输入，按 ISO-8859-1 逐字节映射。
- **两种 TextArea 的 text 绑定会被用户编辑打断**：程序化写入必须通过 `Connections` 回推。
- **大数 Base 必须保留 8 KB 上限**：去掉后大文件会卡死 UI 线程。
- **摘要不可逆**：不要给 MD5/SHA 做「解密」或字典反查，也不要把 HMAC 当成可逆格式。

## 5. 常见改动怎么做

1. **加字节格式**：在 `TextCodecRepresentations.cpp` / `TextCodecExtra.cpp` 加 decode/encode 与错误分支 → `isTextBasedFormat` 不登记 → `TextCodecFormats.qml` 分组列表加项 → 翻译 `textCodec.format.<id>` → 构建 + 手测往返。
2. **加文本格式**：在 `TextCodecText.cpp` 加 `decodeTextFormat` / `encodeTextFormat` 分支并在 `isTextBasedFormat` 登记 → 格式目录与翻译 → 自动识别按需处理。
3. **加字符集**：`TextCodecCharset.cpp` 的 id/名称映射、UTF 或 OS 分支 → CMake/平台映射 → QML `sourceCharsets` / `targetCharsets` → MANUAL 第七节。
4. **加 Base 变体**：`TextCodecBase.cpp`（线性或大数）或 `TextCodecBase85.cpp`（85/91 类）→ `isBaseFormat()` 登记 → 格式目录与翻译。
5. **加摘要算法**：`TextCodecHash.cpp` 的 `kDigests` / `kHmacSpecs` 表加一行；QML `hashLabel()` 加显示名即可。
6. **改限制**：阈值在 `TextCodecService.cpp` 顶部常量，同步改 MANUAL 第七节。

## 6. 验证

- 构建：`cmake --build build -j4`；冒烟：`tools/test/run-isolated.sh --offscreen timeout 2s ./build/src/FFChan`（期望 `EXIT=124`）。
- 手测基线：来源格式选十六进制、输入 `c4 e3 ba c3` + 输入字符集自动 → 文本「你好」；输出字符集选 `UTF-8（BOM）` + 目标十六进制应以 `EF BB BF` 开头；文本「你好」+ 输出 GBK + 目标 hex → `c4 e3 ba c3`；文本 `Hi` + 输出 UTF-16LE + 目标 hex → `48 00 69 00`；`\\u4F60` 自动识别为 Unicode 转义并输出「你」。
- 转换：打开 GBK 文本 → 输出字符集选 UTF-8 → 目标「文本」另存，得到的文件应按 UTF-8 解码为原文。修复乱码时把输入/输出字符集设为错误/正确值并开启「重解释」，左侧文本应恢复为正确文字。
- 空格：hex 输入 `48656c6c6f`、`48 65 6c 6c 6f`、`0x48 0x65...` 都得到 `Hello`；hex 默认「加空格 + 大写」输出 `48 65 6C 6C 6F`，Base 系列默认紧凑输出，手动打开「加空格」后按分组显示且不影响解码。
- 摘要：摘要列表应含 15 个单向摘要；填密钥后追加 6 个 HMAC；`crc32c("123456789") == e3069283`。
