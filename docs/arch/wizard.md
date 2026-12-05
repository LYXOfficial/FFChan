# 首次启动向导（wizard）

范围：`qml/Wizard.qml` + `qml/wizard/` 六步、`qml/components/linuxffmpeg/`、`qml/components/ffmpegdl/`、`src/services/linuxsetup/`。

## 首次启动向导

- 仅在可写目录下不存在 `ffchan_config.yaml` 时由 `Loader.cpp` 加载，共 6 步：欢迎与语言 → 主题（明暗模式 + 主题色）→ FFmpeg 路径 → 文档转换引擎 → 硬件加速 → 完成；顶部为编号圆形步骤条（连接进度线、已完成打勾、当前步骤显示标题、`n / 6`），窄窗口自动省略标题。
- **FFmpeg 下载向导（双轨制）**：欢迎向导与设置页统一入口（`FFmpegDownloadDialog.qml`），分「包管理器」与「二进制下载」两条轨道：
  - 包管理器：Windows `winget`（`winget install --id Gyan.FFmpeg -e --accept-source-agreements --accept-package-agreements --disable-interactivity`，缺 id 时回退 BtbN.FFmpeg；`wingetAvailable()` 探测后才启用）；Linux 用发行版包管理器（`startPackageInstall()`，pkexec）。
  - 二进制：`github`（BtbN 官方构建）/ `jellyfin`（兰州大学镜像的 Jellyfin FFmpeg 8.1.3 便携包，Linux tar.xz / Windows zip，国内直连）/ `ghproxy`（gh-proxy.com 前缀）/ `ghfast`（ghfast.top 前缀）/ `gyan`（`ffmpeg-release-essentials.zip`，仅 Windows x64；arm64 回退 github）。FFmpeg 官方不发布二进制，以上都是第三方构建，镜像只是代理/镜像源。Jellyfin 的 Linux 包是扁平 `ffmpeg`/`ffprobe`（不是 BtbN 的 `*/bin/*`），Windows 包也是扁平 exe，安装脚本已分别适配。
  - 安装：Windows 优先 curl.exe + tar.exe，回退 PowerShell；装到 `<app-dir>/ffmpeg`（可写，便携）或配置目录并写 `ffmpeg-path`；装后跑 `-version` 校验、清理临时文件；取消/状态/日志语义一致。
  - 安装后端（探测/发行版/下载源/winget/安装）在 `src/services/linuxsetup/`（`SetupDetect` / `SetupDistro` / `SetupSources` / `SetupDownload{Linux,Windows}` / `SetupWinget` / `SetupInstall`），QML 侧是 `qml/components/linuxffmpeg/` 三步与 `qml/components/ffmpegdl/FFmpegDownloadBody.qml`；改下载源要两边一起改。
- 文档转换引擎（LibreOffice/Pandoc/pywpsrpc）向导已从 FFmpeg 步骤拆成独立步骤；主页不再提供「安装向导」按钮，入口只在首次向导、设置页与文档页。国内镜像下 Pandoc 便携包来自兰大 `github-release/jgm/pandoc` 镜像（3.14，Linux tar.gz / Windows zip 均支持）；LibreOffice 已改为**仅包管理器安装**（deb/rpm/winget），不再提供便携二进制安装，但检测仍接受用户已有的 `libreoffice/libreoffice.AppImage` 或手动路径；「官网下载」指向清华 `libreoffice` 镜像。pywpsrpc 安装会优先选择带 `ssl` 模块的 python3（`/usr/bin/python3` 等）创建独立 venv；若解释器确实没有 ssl，则自动回退到 HTTP 清华镜像并提示，避免出现 `The 'ssl' module is unavailable` 直接失败。
- 向导结束后用 `Qt.createComponent(...).createObject(null)` 创建主窗口，**必须**把对象保存在 `mainWin` 属性里，否则会被 QML 垃圾回收导致闪退或主窗口不弹出；不要把主窗口设为向导的子对象（向导关闭时会被一并隐藏）。
- 没有检测到硬件编码器时，隐藏「硬件加速接口」下拉框，只显示「未检测到可用硬件编码器」；Linux 的 VA-API 设备输入框保留。向导进入文档转换引擎步骤时会重新 `detectEngines()`；LibreOffice/Pandoc 指示点分别按是否检测到显示绿色，旁边提供「重新检测」。
