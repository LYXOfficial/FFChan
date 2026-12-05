# Linux 发行版安装包（deb / rpm / pacman）

把 FFChan 打成目标发行版的原生安装包。包内**不捆绑** Qt 运行时与 FFmpeg：二进制链接发行版自带的 Qt 6，运行期依赖发行版的 FFmpeg，因此体积只有主程序本体。

| 格式 | 目标发行版 | 产物示例 |
|---|---|---|
| `.deb` | Debian 13（trixie）、Ubuntu 25.04+ | `ffchan_26.12.05.1-1_amd64.deb` |
| `.rpm` | Fedora（当前稳定版） | `ffchan-26.12.05.1-1.x86_64.rpm` |
| pacman | Arch Linux（滚动） | `ffchan-26.12.05.1-1-x86_64.pkg.tar.zst` |

目前只构建 x86_64；ARM64 用户请使用 nightly 的 `.AppImage` / `.tar.gz`。

## 为什么必须在目标发行版里构建

安装包链接的是发行版的 `libQt6*.so.6` 与 glibc。在较新的发行版上构建、拿到较旧的发行版上安装会直接报 `GLIBC_x.yz not found` 或缺少 Qt 符号；反过来在旧发行版上构建则可以向前兼容。所以 CI 在三个发行版容器里分别构建：

- `.deb` → `debian:trixie`（Qt 6.8，glibc 2.41）
- `.rpm` → `fedora:latest`
- pacman → `archlinux:latest`

这也是为什么 Debian 13 构建出的 `.deb` 不能装在 Ubuntu 24.04（Qt 6.4）上。具体到更老的系统：

### 为什么 Debian 12 / Ubuntu 24.04 装不了

这不是打包参数问题，而是两个硬上限：

1. **glibc / libstdc++ 符号版本**：ELF 二进制的最低符号版本在**构建时**固定。`.deb` 在 Debian 13（glibc 2.41、GCC 14 的 libstdc++）里构建，拿到 Debian 12（glibc 2.36、GCC 12）上运行，动态加载器会直接报 `version GLIBC_2.38 not found` / `GLIBCXX_3.4.33 not found`。
2. **Qt 版本下限**：FFChan 的 QML 使用 `import QtQuick.Effects`（Qt 6.5 才引入），Debian 12 / Ubuntu 24.04 只有 Qt 6.4.2，运行时会缺 QML 模块；而且 bookworm 的 Qt 包名是旧的 `libqt6core6`（没有 trixie 的 `t64` 后缀），依赖也无法满足。

所以 Debian 12 / Ubuntu 24.04 用户请使用 `.AppImage` 或 `.tar.gz`（AppImage 自带 Qt 6.8 运行时与 FFmpeg）。要让 `.deb` 覆盖更老的系统，只能在更老的 suite 里构建，而 Qt 6.4 不满足 FFChan 的功能要求，因此当前不提供；把 Qt 运行时塞进 deb 又违背发行版打包原则，也不做。

## 依赖策略

- **Qt 6**：由发行版提供，包只声明运行期依赖（Debian 的 `libqt6*`/`qml6-module-*`，Fedora 的 `qt6-qt*`，Arch 的 `qt6-*`）。完整列表在 [`nfpm.yaml`](./nfpm.yaml) 的 `overrides:` 里。
- **FFmpeg**：Debian / Arch 依赖官方 `ffmpeg` 包；Fedora 官方仓库是 `ffmpeg-free`、RPM Fusion 是 `ffmpeg`，所以 `.rpm` 用文件依赖 `/usr/bin/ffmpeg` + `/usr/bin/ffprobe`，哪种提供者都能满足，不会强制用户换包。
- **Qt PDF**：Debian 有 `libqt6pdf6`、Fedora 有独立的 `qt6-qtpdf`，构建时启用。Arch 的 `libQt6Pdf` 只随 280 MiB 的 `qt6-webengine` 一起发布，因此 Arch 包不带 Qt PDF，改用 `poppler`（`pdftotext` / `pdftoppm`）完成 PDF 文本提取与页面渲染；AppImage / Windows 包仍然带 Qt PDF。
- **可选依赖**：`poppler-utils`（deb/rpm 的 Recommends）、`qt6-wayland`（deb 的 Recommends，原生 Wayland）、`libreoffice` / `pandoc`（Suggests / Arch optdepends）。

## 本地构建

先在目标发行版里安装 Qt 6 / FFmpeg 构建依赖（每个发行版的命令见 [`.github/workflows/packages.yml`](../../.github/workflows/packages.yml) 的矩阵项），然后：

```bash
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=MinSizeRel \
  -DFFCHAN_ENABLE_LTO=ON -DFFCHAN_VERSION="$(bash tools/version.sh)"
cmake --build build --parallel

packaging/linux/build-packages.sh \
  --build-dir build \
  --version "$(bash tools/version.sh)" \
  --format auto \
  --output dist
```

- `--format auto` 按 `/etc/os-release` 选择本机格式；也可以显式传 `deb` / `rpm` / `archlinux`。`all` 会用同一份构建产物打三种包，只适合在容器里做冒烟，不要拿来发布。
- 包内容来自 `cmake --install`，因此 `CMakeLists.txt` / `src/CMakeLists.txt` 的 install 规则是安装文件集合的唯一真源；新增或移动安装文件时同步修改 [`nfpm.yaml`](./nfpm.yaml)。
- 脚本首次运行会从 GitHub Releases 下载固定版本的 [nFPM](https://nfpm.goreleaser.com)（默认 `2.49.0`，缓存在 `~/.cache/ffchan-nfpm`）并按 release 的 `checksums.txt` 校验。离线环境可用 `NFPM_BIN=/path/to/nfpm` 指定已有二进制，或用 `NFPM_VERSION` 换版本。
- 版本号处理：去掉前导 `v`，`-` 转 `.`，非数字开头（如本地默认的 `v.dev`）映射为 `0.0.0.dev`，满足 deb / rpm / pacman 对版本号的限制。

## 安装

```bash
sudo apt install ./ffchan_*.deb         # Debian / Ubuntu
sudo dnf install ./ffchan-*.rpm         # Fedora
sudo pacman -U ./ffchan-*.pkg.tar.zst   # Arch
```

## CI 行为

`.github/workflows/packages.yml`：

- 在修改 `packaging/**`、`CMakeLists.txt`、`src/CMakeLists.txt` 等文件的 PR 上运行，也可手动 `workflow_dispatch`，推送 `v*` tag 时运行。
- 三个任务各在对应发行版容器里构建，然后**用生成的包真实安装**并离屏启动 FFChan 做冒烟测试：解析 `ldd`、检查桌面文件、等待进程存活到超时，并扫描缺失 QML 模块 / `QQmlApplicationEngine` 失败等日志。依赖名写错会在这里失败。
- 构建时显式关闭可选的 KF6WindowSystem / LayerShellQt 集成，避免把构建机上的额外库带进包（否则包会少声明运行期依赖）。
- 构建后会调用 `packaging/linux/sign-artifacts.sh` 签名（配置了密钥时），见下节。
- **nightly 集成**：`nightly.yml` 的 `build-packages` job 在 **quality 质检门通过后**调用本工作流（`uses: ./.github/workflows/packages.yml`，传入同一个 `version`）；`publish-nightly` 依赖它，包与签名随 nightly release 一起发布，打包失败则不发版。
- 推送 `v*` tag 时，三个包与 `SHA256SUMS.txt` 会附加到该 tag 的 Release。手动运行本工作流并在 `release_tag` 填已存在的 release tag 也能补包（版本号留空时自动沿用 tag）；不填 `release_tag` 则只产出 Actions artifact。

## GPG 签名

CI 用仓库 secrets 里的密钥给产物签名；没配置密钥时（fork、PR、普通手动运行）自动跳过，不影响构建。

### 配置（一次性）

```bash
gpg --batch --quick-generate-key "FFChan Package Signing <packages@example.com>" rsa4096 sign 2y
gpg --armor --export-secret-keys <KEY_ID> > ffchan-signing-private.asc

# 仓库 secret（CI 读取）
gh secret set FFCHAN_GPG_PRIVATE_KEY < ffchan-signing-private.asc
gh secret set FFCHAN_GPG_PASSPHRASE --body '<口令>'   # 密钥无口令则跳过

# 可选：显式指定 key id；不填时从导入的密钥里自动取第一个签名密钥
gh variable set FFCHAN_GPG_KEY_ID --body <KEY_ID>
```

`packaging/linux/sign-artifacts.sh` 负责实际签名：

- `*.deb` → `<file>.asc`（armored detached signature）
- `*.rpm` → 内嵌签名（`rpmsign --addsign`，需要 `rpm-sign`）
- `*.pkg.tar.zst` → `<file>.sig`（binary detached signature，pacman 约定）
- `SHA256SUMS.txt` → `SHA256SUMS.txt.asc`（release / nightly job 生成全量校验和后再签）
- 公钥导出为 `ffchan-signing-key.asc` 一并发布
- 每个包原有的 `.sha256` 在签名后重算（RPM 内嵌签名会改变文件字节）

### 验证

```bash
gpg --import ffchan-signing-key.asc

# 1) 校验和清单本身 + 全量文件
gpg --verify SHA256SUMS.txt.asc SHA256SUMS.txt
sha256sum -c SHA256SUMS.txt

# 2) 各格式
gpg --verify ffchan_*.deb.asc ffchan_*.deb
rpm --import ffchan-signing-key.asc && rpm -K ffchan-*.rpm
gpg --verify ffchan-*.pkg.tar.zst.sig ffchan-*.pkg.tar.zst
```

注意：

- Debian 的 apt 默认**不校验单个 `.deb` 的签名**（只校验仓库元数据）。这里的 `.deb.asc` 用于发布页下载后的完整性/来源校验；要让 apt 自动验签需要搭建签名的 APT 仓库（当前未做）。
- `dnf install ./local.rpm` 默认 `localpkg_gpgcheck=0`；导入公钥并开启该选项后才会校验内嵌签名。
- pacman 对本地 `-U` 是否验签由 `SigLevel` 决定；导入公钥并 `pacman-key --lsign-key` 后才会强制校验。

## 已知限制

- 每个包只在构建它的发行版当前版本上验证（见「为什么 Debian 12 / Ubuntu 24.04 装不了」）。
- 签名是可选的：未配置 `FFCHAN_GPG_PRIVATE_KEY` 时产物不签名，且 Debian 单包签名不等于 apt 仓库信任。
- Fedora 的 `ffmpeg-free` 编码器比 RPM Fusion 的 `ffmpeg` 少；需要完整编码器时用户自行安装 RPM Fusion 的 `ffmpeg`。
- Arch 包不含 Qt PDF（原因见上）。
