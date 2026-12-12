# 首次启动向导（wizard）

> **职责**：首次启动时的六步引导：语言、主题、FFmpeg、文档引擎、硬件加速、完成；并承载 FFmpeg 与文档引擎的图形化安装入口（macOS 的 Homebrew / 静态包 / LibreOffice 分支做在这两个复用弹窗里，不另加步骤）。
> **什么时候读**：加/改向导步骤、动 FFmpeg 下载源与安装脚本、改文档引擎安装、调步骤条与主窗口创建时。
> **代码入口**：外壳 `qml/Wizard.qml`，六步正文在 `qml/wizard/`；FFmpeg 安装后端在 `src/services/linuxsetup/`，文档引擎安装后端在 `src/services/document/DocumentEngineInstall.cpp`。
> **权威说明**：用户操作见 [MANUAL.md](../../MANUAL.md)，FFmpeg 与文档引擎的行为说明见 [DOCUMENTS.md](../../DOCUMENTS.md)。

## 1. 它在整体里的位置

- 加载方：`src/app/Loader.cpp` 在「可写目录下不存在 `ffchan_config.yaml`」时加载 `qml/Wizard.qml`，否则直接加载主窗口。
- 输入：用户选择的语言、主题、FFmpeg 路径、文档引擎、硬编接口。输出：写入配置（`ffmpeg-path`、`theme/*` 等），然后创建并显示主窗口。
- 相邻模块：FFmpeg 安装与设置页共用同一个对话框（`FFmpegDownloadDialog.qml`）；文档引擎安装与设置页共用 `DocEngineWizardDialog`。
- 引擎探测结果来自 `DocumentService::detectEngines()`（见 [documents.md](documents.md)）。

最小数据流：

1. `Loader` 判断没有配置文件 → 加载 `Wizard.qml`。
2. 用户逐步填写 → 每步直接写设置（语言/主题即时生效）。
3. 最后一步 `finishWizard()`：写 `ffmpeg-path` → `Qt.createComponent()` 创建主窗口 → 存进 `mainWin` → 关闭向导。

## 2. 代码地图

| 你要找的 | 去哪里 |
|---|---|
| 步骤编排、步骤条、主窗口创建 | `qml/Wizard.qml`、`qml/wizard/WizardStepIndicator.qml` |
| 各步正文 | `qml/wizard/WizardStep{Welcome,Theme,Ffmpeg,Docs,Hw,Ready}.qml` |
| macOS 环境准备（并进安装弹窗） | `qml/components/MacInstallCard.qml`、`src/services/linuxsetup/SetupMac.cpp` |
| FFmpeg 下载/安装对话框 | `qml/components/FFmpegDownloadDialog.qml`、`qml/components/ffmpegdl/` |
| FFmpeg 安装后端 | `src/services/linuxsetup/`（`SetupDetect` / `SetupDistro` / `SetupSources` / `SetupDownload{Linux,Windows}` / `SetupWinget` / `SetupInstall`） |
| 文档引擎安装 | `src/services/document/DocumentEngineInstall.cpp`、`qml/components/DocEngineWizardDialog.qml`、`qml/components/docengine/` |
| 启动分支 | `src/app/Loader.cpp` |

## 3. 关键设计

### 3.1 六步与步骤条

- 六步固定顺序：欢迎与语言 → 主题（明暗模式 + 主题色）→ FFmpeg 路径 → 文档转换引擎 → 硬件加速 → 完成。
- 顶部是编号圆形步骤条：连接进度线、已完成打勾、当前步骤显示标题、右侧 `n / 6`；窄窗口自动省略标题（`elide`）。
- 文档引擎单独占一步（从 FFmpeg 步骤拆出来的）：两者安装方式、失败原因、检测时机都不同，混在一步会让「FFmpeg 装好了但文档引擎没装」看不出来。
- **macOS 没有独立步骤**：环境准备并进已有的两个安装弹窗——`FFmpegDownloadDialog`（与设置页复用）里用 `MacInstallCard` 顶替 Linux 的包管理器轨道与便携包轨道；`DocEngineWizardDialog` 里用同一个卡片（`showMedia: false`）顶替 Linux / Windows 的引擎卡片。每次打开都会重新探测，已装的只显示状态。
  - Homebrew：检测不到 `brew` 才给按钮，经 `osascript` 打开 Terminal 跑官方脚本（GUI 进程无法应答 sudo 密码）；
  - FFmpeg / Pandoc：`macInstallBinary()` 用 `curl` + `gunzip` / `ditto -x -k` 解包到 `AppPaths::dataDirectory()/ffmpeg|pandoc`，成功后写 `ffmpeg-path` / `doc/pandoc-path`，进度复用 `installing` / `installStatus` / `installLog`；
  - LibreOffice：有 brew 时「用 brew 安装」走 `brew install --cask libreoffice`；「下载 DMG」打开官方下载页；「App Store」跳 `macappstore://`（LibreOffice Vanilla，付费版）。

### 3.2 FFmpeg 下载向导：双轨制

欢迎向导与设置页统一入口（`FFmpegDownloadDialog.qml`），分「包管理器」与「二进制下载」两条轨道。

**包管理器轨道**

- Windows：走 winget，命令固定为：

  ```powershell
  winget install --id Gyan.FFmpeg -e --accept-source-agreements --accept-package-agreements --disable-interactivity
  ```

- `Gyan.FFmpeg` 不存在时回退 `BtbN.FFmpeg` 重试一次；只有 `wingetAvailable()` 探测通过后才启用该选项。
- Linux：用发行版包管理器（`startPackageInstall()`，经 pkexec 提权）。

**二进制下载轨道**

- `github`：BtbN 官方构建（Linux/Windows）。
- `jellyfin`：兰州大学镜像的 Jellyfin FFmpeg 8.1.3 便携包（Linux `tar.xz` / Windows `zip`），国内直连；主源不可用时回退 `repo.jellyfin.org`。
- `ghproxy`：`gh-proxy.org` 前缀（也兼容 `gh-proxy.com` 等旧前缀）。
- `ghfast`：`ghfast.top` 前缀。
- `gyan`：`ffmpeg-release-essentials.zip`，仅 Windows x64；arm64 自动回退 `github`。
- FFmpeg 官方不发布二进制，以上都是第三方构建，镜像只是代理/镜像源。Jellyfin 的 Linux 包是扁平 `ffmpeg`/`ffprobe`（不是 BtbN 的 `*/bin/*`），Windows 包也是扁平 exe，安装脚本已分别适配。

**安装流程（两轨共用语义）**

- Windows 优先 `curl.exe` + `tar.exe`，回退 PowerShell；Linux 用 `sh` 脚本 + `curl`/`wget` + `tar`。
- Windows 装到 `<app-dir>/ffmpeg`（可写、便携）或配置目录；Linux 装到配置目录下的 `ffmpeg/`。两者都会写 `ffmpeg-path`。
- 装后跑一次 `-version` 校验，清理临时文件；取消/状态/日志的语义两条轨道一致。

**改下载源要改两边**：后端在 `src/services/linuxsetup/`，QML 侧是外壳 `qml/components/FFmpegDownloadDialog.qml` 与内容 `qml/components/ffmpegdl/FFmpegDownloadBody.qml`（源行在 `FFmpegSourceRow.qml`）。
源列表在 `FFmpegDownloadDialog.qml` 的 `binarySources`。只改一边会出现「界面能选但装的是旧源」或反之。

### 3.3 文档引擎安装

- LibreOffice / Pandoc / pywpsrpc 的安装已从 FFmpeg 步骤拆成独立步骤；主页不再提供「安装向导」按钮，入口只有首次向导与设置页（文档页缺引擎时给提示并跳设置）。
- Pandoc 便携包来自兰大 `github-release/jgm/pandoc` 镜像（3.14，Linux tar.gz / Windows zip 均支持）。
- LibreOffice 已改为**仅包管理器安装**（deb/rpm/winget），不再提供便携二进制安装；但检测仍接受用户已有的 `libreoffice` / `libreoffice.AppImage` 或手动路径。「官网下载」指向清华 `libreoffice` 镜像。
- pywpsrpc 安装会优先选择带 `ssl` 模块的 python3（`/usr/bin/python3` 等）创建独立 venv；若解释器确实没有 ssl，则自动回退到 HTTP 清华镜像并提示，避免直接失败在 `The 'ssl' module is unavailable`。

### 3.4 硬件加速步骤

- 没有检测到硬件编码器时，隐藏「硬件加速接口」下拉框，只显示「未检测到可用硬件编码器」；Linux 的 VA-API 设备输入框保留（`/dev/dri/renderD128` 是默认值）。
- 硬件编码器列表来自 `ffmpeg.hwEncoders`，接口标签由 `HwAccelLabels.js` 映射，不要在 QML 里写死英文文案。

### 3.5 步骤间的联动

- 进入文档转换引擎步骤时会重新 `detectEngines()`：用户可能刚在外部装了 LibreOffice/Pandoc。
- 指示点（`●` / `○`）分别按 `hasLibreOffice` / `hasPandoc` 显示绿色，旁边有「重新检测」按钮。

### 3.6 向导结束：创建主窗口的所有权

- 用 `Qt.createComponent(...).createObject(null)` 创建主窗口，**必须**把对象保存在 `mainWin` 属性里。
- 原因：不存引用会被 QML 垃圾回收，表现为主窗口闪退或不弹出。
- 不要把主窗口设为向导的子对象：向导关闭时会连同子对象一起隐藏。

## 4. 硬性规则（违反会坏）

- **创建的主窗口必须存进 `mainWin`**：QML 对象没有 JS 引用就会被 GC。违反症状：点完成后主窗口闪退，或根本不出现。
- **主窗口不能当向导的子对象**：QML 父子关系决定可见性。违反症状：向导一关，主窗口跟着消失。
- **下载源改动必须同时改后端与 QML**：两处各存一份源列表。违反症状：界面显示「GitHub」实际下的是镜像地址，或选了新源却回退旧源。
- **新增 FFmpeg 安装步骤时要走统一对话框**：`FFmpegDownloadDialog` 是向导与设置页共用的唯一入口。违反症状：两处安装逻辑分叉，修了一边另一边还是坏的。
- **`-version` 校验不能省**：下载的压缩包可能是错误页/半截文件。违反症状：装完显示成功，实际 `ffmpeg` 起不来。
- **文档引擎安装不要假设有便携二进制**：LibreOffice 现在只走包管理器。违反症状：给用户一条永远失败的下载路径。
- **硬件加速下拉框按检测结果显隐**：没有编码器还显示下拉框会让人以为能选。违反症状：用户选了硬编，导出时静默回退软编。

## 5. 常见改动怎么做

1. 加一个向导步骤：`qml/wizard/` 新建 `WizardStepXxx.qml` → `Wizard.qml` 加 `visible: step === N` 与步骤条计数 → 注意 `onStepChanged` 里需要触发的探测/刷新。
2. 加一种 FFmpeg 下载源：`SetupSources.cpp` 的 id 映射与 URL → `FFmpegDownloadDialog.qml` 的 `binarySources` 与 `sourceLabel/sourceHint` → 两份翻译。
3. 改安装目录策略：`SetupDownloadWindows.cpp` / `SetupDownloadLinux.cpp` 的 `chooseInstallDir` 与 `-version` 校验，改完手动装一次确认写进了 `ffmpeg-path`。
4. 改文档引擎安装项：`DocumentEngineInstall.cpp` 的 `engineInfo` 与安装脚本，同时确认设置页卡片与向导步骤都能看到。
5. 改步骤条样式：`WizardStepIndicator.qml`；`n / 6` 的数字来自 `stepCount`，加步骤要一起改。

## 6. 验证

```bash
cmake --build build -j4
tools/test/run-isolated.sh --offscreen timeout 2s ./build/src/FFChan; echo "EXIT=$?"   # 期望 124
```

手工路径（没有自动化用例）：

1. 删掉隔离环境里的 `ffchan_config.yaml` 再启动，确认进入向导；六步都能前进/后退，步骤条打勾正确。
2. 在 FFmpeg 步骤分别点一次「包管理器」和「二进制下载」，确认源列表、复制命令、日志都正常。
3. 装完后确认 `ffmpeg-path` 已写入配置，主程序能识别到 FFmpeg。
4. 文档引擎步骤：确认进入时自动重新探测，`●`/`○` 与「重新检测」行为正确。
5. 在无硬编的机器上确认硬件加速下拉框隐藏、只显示提示；Linux 上 VA-API 输入框仍在。
6. 点「完成」确认主窗口出现且向导关闭后不消失（`mainWin` 生效）。
