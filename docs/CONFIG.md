# FFChan 配置说明

FFChan 的配置只有一个可编辑的持久化真源：`ffchan_config.yaml`。程序运行期间设置只保存在内存里（`SettingsStore`），每次修改立即原子写回该 YAML；不再产生 `FFChan.ini` / `FFChan.conf`，也不写注册表副本（旧版本留下的副本只在启动时识别并备份一次，见第 3 节）。

相关实现：[`src/core/AppPaths.cpp`](../src/core/AppPaths.cpp)（目录解析与旧格式清理）、[`src/app/Settings.cpp`](../src/app/Settings.cpp)（内存存储与读写）、[`src/app/settings/SettingsYaml.cpp`](../src/app/settings/SettingsYaml.cpp)（YAML 键集与落盘）。

---

## 1. 文件清单

### `ffchan_config.yaml`（唯一持久化配置）

- 可手动编辑，但请**在 FFChan 退出后**修改：程序每次改设置都会用 `QSaveFile` 原子重写整个文件，运行中手改可能被覆盖。
- 只读写已知键。未知键不会报错，但会在下一次保存时被丢弃。新增设置项需要同时在加载与保存两处登记（`SettingsYaml.cpp`）。
- 顶层 `app: FFChan` 是 FFChan 的归属标记，用于识别旧版 `config.yaml`，不要删除。
- 常见键段：`theme`（`color` / `mode`）、`language`、`ffmpeg-path`、`ffmpeg`（`hwaccel` / `vaapi-device` / `user-choice`）、`history.enabled`、`queue.concurrency`、`output.*`、`doc.*`、`tray.*`、`widget.*`、`shell.context-menu`、`checker.*`、`overwrite.warn`、`open.*`、`font.*`。
- `doc` 段：`engine-priority`（`auto` / `office` / `linux-wps` / `wine-office` / `libreoffice` / `pandoc` / `native`）、`conversion-timeout`（0 = 自动按文件大小缩放，其它值为每次引擎尝试的固定超时秒数，范围 0–3600，设置页以 30 秒为步进）、各引擎手动路径（`libreoffice-path` / `pandoc-path` / `wine-prefix` / `wine-bin` / `linux-wps-path`）。
- 文件损坏（YAML 解析失败或根不是映射）时，启动会把原文件改名为 `ffchan_config.yaml.bad-<yyyyMMdd-HHmmss>` 并重建一份默认配置，不会让程序带着半截配置运行。
- 删除该文件等价于恢复默认设置：下一次启动会重新进入首次启动向导。

### `ffchan_history.json`（任务历史，默认关闭）

- 默认关闭（`history.enabled=false`），关闭时不读也不写。
- 开启后与 `ffchan_config.yaml` 放在同一目录，由 `QSaveFile` 原子写入；任务变化后约 400 ms 防抖保存，退出时再存一次。
- 启动时读回历史；排队 / 运行中 / 暂停 / 冲突等未完成任务一律标记为「已中断」（`cancelled`），不会自动重跑。
- 再次关闭开关会停止继续读写并保留磁盘上的历史文件，重新开启时会读回已有历史并与当前会话任务合并；历史条数与日志体积都有上限。

### 不会出现的文件

- 运行期不再生成或使用 `FFChan.ini`、`FFChan.conf`（旧文件只会在启动清理时被识别，见第 3 节）。
- 不再向 `HKCU\Software\FFChan` 写入设置。Windows 上仍会**只读**系统注册表来识别强调色 / 明暗模式，与 FFChan 自身配置无关。

---

## 2. 配置目录解析顺序

按以下顺序选择目录（[`AppPaths::resolveDataDirectory()`](../src/core/AppPaths.cpp)）：

1. `FFCHAN_CONFIG_DIR` 环境变量（最高优先级；目录不存在会自动创建）；
2. `.AppImage` 所在目录（`APPIMAGE` 环境变量指向的文件旁边）；
3. `FFChan` 可执行文件所在目录；
4. `QStandardPaths::AppConfigLocation`（Linux 通常为 `~/.config/FFChan/FFChan`，Windows 通常为 `%LOCALAPPDATA%\FFChan\FFChan`）。

候选目录内的取舍规则：

- 已存在 `ffchan_config.yaml` 的目录优先（且必须可写）；
- 其次选择存在可识别的旧版 `config.yaml` 的目录，并在启动时迁移为 `ffchan_config.yaml`；
- 否则选择第一个可写候选目录；
- 全部不可写（例如安装到 `/usr/bin`）时回退到系统配置目录。

**当前工作目录（启动目录）不在候选中**：从任意文件夹启动 FFChan 都不会把配置写到那个文件夹里。AppImage 从任意工作目录启动时，配置读写发生在 `.AppImage` 同目录；解压式便携包则发生在 `FFChan` 可执行文件同目录。

`FFCHAN_CONFIG_DIR` 的相对路径是唯一与启动目录有关的情况：相对值会在启动时按当时的工作目录转成绝对路径并固定下来，之后进程再切换工作目录也不影响配置位置。需要完全可控时请直接给绝对路径。

调试系统主题色时，可先删除 `ffchan_config.yaml`（以及旧版本留下的 `~/.config/FFChan/`），再启动复测。

---

## 3. 旧格式清理（启动时执行）

仅当使用真实配置路径时执行（测试使用临时路径不会触发），见 [`AppPaths::cleanupLegacyArtifacts()`](../src/core/AppPaths.cpp)：

- **旧版 `config.yaml` / `history.json`**：只有内容确实属于 FFChan（带 `app: FFChan` 标记或 FFChan 专属键）时，才会在同目录改名为 `ffchan_config.yaml` / `ffchan_history.json`；其他工具的 `config.yaml` 保持不动。
- **旧 QSettings 文件**（YAML 之前版本留下的冗余副本）：
  - Linux：`~/.config/FFChan/FFChan.conf`、`~/.config/FFChan/FFChan.ini`；
  - Windows：`%APPDATA%\FFChan\FFChan.conf`、`%APPDATA%\FFChan\FFChan.ini`。

  只有文件为空，或含 `[General]` 段及 FFChan 常用键（如 `ffmpeg-path` / `language`）时才会被认作旧设置；备份为 `<原文件名>.legacy-<yyyyMMdd-HHmmss>.bak` 后删除原文件（例如 `FFChan.ini.legacy-20261205-174500.bak`）。
- **旧 Windows 注册表**：`HKCU\Software\FFChan` 下的子组与键会被逐项删除并 `sync()`；注册表内容没有导出成备份文件。

这些旧副本都只是对 `ffchan_config.yaml` 的历史镜像，清理后不影响正常配置。

---

## 4. 手动找回备份

- **旧 `FFChan.ini` / `FFChan.conf` 备份**：与旧文件同目录，文件名形如 `FFChan.ini.legacy-20261205-174500.bak`。

  ```bash
  # Linux
  ls -l ~/.config/FFChan/*.legacy-*.bak
  ```

  ```powershell
  # Windows
  Get-ChildItem "$env:APPDATA\FFChan\*.legacy-*.bak"
  ```

  这些是旧 QSettings 格式，不能直接改名成 YAML。需要旧值时，打开备份按 `[段]`/`键` 对照写入 `ffchan_config.yaml`（例如 `[General]` 下的 `ffmpeg-path` 对应顶层 `ffmpeg-path:`，`[theme]` 下的 `color` 对应 `theme:` 下的 `color:`）。
- **损坏的 YAML 备份**：同目录下的 `ffchan_config.yaml.bad-<yyyyMMdd-HHmmss>`。退出 FFChan 后修好内容，再改名回 `ffchan_config.yaml` 即可；直接启动则会继续使用当前的新配置。
- **旧 `config.yaml` / `history.json`**：已被自动改名迁移，原文件不再存在；内容保存在新的 `ffchan_*` 文件中。
- **旧注册表**：程序不会自动导出备份。正常情况下不需要恢复——YAML 才是唯一真源，旧注册表值只是镜像；如需保留，请在旧版本上先执行 `reg export HKCU\Software\FFChan ffchan-registry.bak`，再用 `reg import ffchan-registry.bak` 导入。

---

## 5. 打包与便携包

发布包内**不应**出现 `ffchan_config.yaml`、`ffchan_history.json`、`*.legacy-*.bak` 或 `*.bad-*`：

- Windows 打包脚本 `packaging/windows/package.ps1` 在 staging 开始时只清理 `$DistDir` 下这两个扁平文件，防止有人先在该目录运行过 `FFChan.exe` 后残留配置被带进 ZIP（导致用户首次启动跳过向导、继承打包机路径）。这是防呆，不是打包内容。
- Linux `packaging/linux/build-appimage.sh` 每次都从空的 AppDir 重新部署，配置只会在运行 AppImage 时生成在 `.AppImage` 同目录，不会进入 AppImage；`--self-test` 成功后会删除自检生成的配置。
