# FFChan Mobile（Android 预览版）

> 交接状态、用户后续硬性要求与下一步见 [HANDOVER.md](./HANDOVER.md)。

FFChan 的移动端 fork，以 **GPL-3.0-or-later** 发布。上游 FFChan 原代码仍以 MIT 许可提供，原始声明见 [LICENSE-MIT.md](./LICENSE-MIT.md)。

当前 Android 版本 **0.2.0**，已接入**文字编码、图片与基础音视频处理**。代码截图、办公文档尚未移植；首页卡片仍分别标为「待接入」与「后续」。

> 当前图片/视频的触控页是过渡实现，交互尚未与桌面共享。下一步按**共享 PC QML 交互**推进：先把桌面图片页的平台依赖与紧凑布局拆出来，再迁移视频页。

## 当前能力

- **文字编码**：文本 / 十六进制 / 0x / 十进制 / 八进制 / 二进制 / C 与 Unicode 转义 / URL / 表单 / HTML 实体 / Quoted-Printable / Base 系列 / UTF-16·32 码元，以及摘要和 HMAC。输入通过文本框，结果可复制。
- **图片**：用系统文件选择器导入图片，预览后导出。支持 JPG / PNG / WebP，质量三档，最长边 800 / 1280 / 2048 或原始尺寸，居中裁剪为 1:1 / 4:3 / 16:9 / 原图，旋转 0° / 90° / 180° / 270°，导出后可调起系统分享。
- **视频**：导入视频并探测时长、分辨率与编码；转为 MP4（H.264 + AAC，三档 CRF），按起止秒裁剪；提取 M4A 音频；在指定时间截取 JPG 画面；显示进度并可取消，完成后可分享。
- **文件访问**：输入通过 Qt Quick Dialogs（Android DocumentsUI / SAF）选择；只接收图片/视频并复制到应用缓存再处理，不需要外部存储权限。结果写入应用数据目录，通过 Android FileProvider 分享；不申请 INTERNET。
- **外观与导航**：浅色 / 深色 / 跟随系统；中英文切换；系统返回键先关闭选择弹层，再返回概览；状态栏与系统导航栏跟随主题。
- **自适应布局**：手机竖屏底部导航单列；平板 / 展开态折叠屏左侧导航栏、首页多列、图片与视频/文字页双栏；折叠 / 展开随窗口尺寸实时切换。断点：600dp（导航形态）、900dp（首页三列/卡片两列）、840×520dp（双栏内容）。

## 复用主线代码

- 图片直接复用 `../src/services/ImageService.*` 与 `../src/services/image/`，没有移动端第二套图像管线；移动 UI 只暴露触控友好的子集。
- 视频复用 `../src/services/FFmpegService.*` 与 `../src/services/ffmpeg/` 的探测、命令构建、转码进度与取消逻辑。
- 共享服务改动尽量收敛为 `FFCHAN_MOBILE` 开关：`ThemeManager`、`TextCodecService`、`ImageInternal` 的桌面路径，以及 `FFmpegService` 的桌面音频预览/配置路径。移动端额外提供极小的 `MobileSettingsStub.cpp` 以满足共享服务的设置读取。
- Android / iOS / OHOS 共用的服务 API 与 QML 结构；平台差异集中在 `src/MobileFileBridge.*`（文件导入、结果分享）、平台入口的 FFmpeg 路径发布，以及 Android 的 `ShareHelper.java`、`SystemBars.java`。
- **Android 当前阶段的视频执行**：把 FFmpeg/FFprobe 作为独立的 GPL 可执行文件打包进 APK，通过 `QProcess` 调用；它们是静态编入 x264、libwebp 和 zlib 的二进制，以 `lib*.so` 名字落在 native library 目录，因此可以执行。
- **iOS / OHOS 仍需完成的架构工作**：这两个平台不能依赖可执行文件子进程；需要把 FFmpegService 的 probe/执行后端抽成接口，换成进程内 FFmpeg（FFmpegKit 或 libav）。共享命令构建、校验、图片服务、QML 与文件桥可以继续复用。当前 Android 实现没有声称已经完成这个后端抽象。

## 已知限制

- **图片**：只暴露以上 4 项能力；桌面版的自由框裁剪、翻转、调色/滤镜、抠图、动图逐帧、ICO、AVIF/TIFF/TGA 等格式、EXIF 编辑和超大图转换模式未移植到移动 UI。
- **视频**：没有播放/实时预览；只提供 MP4 H.264/AAC、M4A AAC 与 JPG 单帧；没有 HEVC/VP9/AV1、字幕、GPU 硬编、批量队列、后台任务或硬件探测；一次只处理一个任务。
- **文件**：尚未“保存到相册/下载目录”专用按钮，结果通过系统分享面板交给其他应用；选择器返回的 `content://` 会复制进应用缓存，大视频会占用额外空间。共享服务仍保留桌面端的 FFmpeg fallback 路径，因此部分错误信息可能较长，UI 已取末尾错误行。
- **折叠屏**：仍按窗口宽度自适应，**尚未做铰链避让**（没有使用 Jetpack WindowManager 读取 hinge）。
- **平台**：本机运行验证使用 x86_64 模拟器；`arm64-v8a` APK 已构建并签名，但尚未在实体 arm64 设备上安装验证。iOS / OHOS 尚未开始。
- 图片/视频两页的移动 UI 是新手写界面，尚未与桌面 QML 共享组件；共享的是服务层与业务参数。

## 目录

```text
mobile/
├── CMakeLists.txt        # 独立移动端目标，不编译 Qt Widgets / 桌面 AppShell
├── Main.qml              # 自适应根壳、导航与返回键路由
├── components/           # 触控组件、图标、输入、字段
├── pages/                # 概览、图片、视频、文字编码、设置
├── src/main.cpp          # 移动端入口、主题/语言、服务与 FFmpeg 路径、系统栏
├── src/MobileFileBridge.*# 系统选择器接入、缓存导入、结果路径、分享
├── src/MobileSettingsStub.cpp # 共享服务需要的设置读取默认值
├── resources.qrc         # 图标、翻译、应用图标
├── assets/icons/         # SVG 图标
├── tools/build-android-ffmpeg.sh # 构建 Android x264 / libwebp / FFmpeg
└── android/
    ├── AndroidManifest.xml
    ├── res/mipmap-*/
    └── src/.../SystemBars.java, ShareHelper.java
```

共享业务代码仍来自 `../src/services`、`../src/core`；桌面目标 `../CMakeLists.txt` 未改动。

## 构建环境

- Qt **6.12.1**：主机 Qt 和 Android 目标套件（`android_arm64_v8a`；模拟器需要 `android_x86_64`），并安装 `qtimageformats` 模块（WebP）与 `QuickDialogs2`。
- Android SDK Platform **37.0**、Build-Tools **37.0.0**、NDK **30.0.16248370**、Platform-Tools、JDK 17。
- Gradle 9.5.1 / Android Gradle Plugin 9.2.1 由 Qt 构建脚本拉取；首次构建需要网络。
- 构建 FFmpeg 需要 `curl`、`tar`、`cmake`、`ninja`、`pkg-config`、`nasm`；脚本会自动下载 x264、libwebp 与 FFmpeg 8.1.4。

本机安装方式（示例）：

```bash
python3 -m aqt install-qt linux desktop 6.12.1 linux_gcc_64 -O ~/Qt
python3 -m aqt install-qt all_os android 6.12.1 android_arm64_v8a -O ~/Qt
python3 -m aqt install-qt all_os android 6.12.1 android_x86_64 -O ~/Qt
python3 -m aqt install-qt all_os android 6.12.1 android_arm64_v8a --noarchives -m qtimageformats -O ~/Qt
python3 -m aqt install-qt all_os android 6.12.1 android_x86_64 --noarchives -m qtimageformats -O ~/Qt
# Android SDK/NDK 由 sdkmanager 安装到 ~/Android/Sdk
```

Qt 6.8 起 Android 目标包在 aqt 里归到 `all_os`；`linux android` 列表可能仍停在 6.7.3。

## 构建 FFmpeg（Android）

先构建 Android 版 FFmpeg/FFprobe，CMake 会在配置时检查 `dist/ffmpeg/android/<abi>/libffmpeg.so` 与 `libffprobe.so`：

```bash
export ANDROID_NDK_ROOT="$HOME/Android/Sdk/ndk/30.0.16248370"
for abi in x86_64 arm64-v8a; do
  ABI="$abi" JOBS=4 mobile/tools/build-android-ffmpeg.sh
done
```

输出在 `dist/ffmpeg/android/x86_64/` 与 `dist/ffmpeg/android/arm64-v8a/`（均被 gitignore）。脚本包含 x264、libwebp 与 zlib；x264 是 GPL，libwebp 是 BSD，FFmpeg 构建使用 `--enable-gpl --enable-libx264 --enable-libwebp`。FFmpeg/FFprobe 以 PIE 可执行文件构建，并按 16 KB 页对齐，支持 Android 15+ 的 16 KB 设备。

## 构建与签名

以 arm64 真机包为例：

```bash
export QT_HOST_PATH="$HOME/Qt/6.12.1/gcc_64"
export ANDROID_SDK_ROOT="$HOME/Android/Sdk"
export ANDROID_HOME="$ANDROID_SDK_ROOT"
export ANDROID_NDK_ROOT="$ANDROID_SDK_ROOT/ndk/30.0.16248370"
export JAVA_HOME=/usr/lib/jvm/zulu-17

"$HOME/Qt/6.12.1/android_arm64_v8a/bin/qt-cmake" \
  -S mobile -B build-mobile-android-arm64 -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-mobile-android-arm64 -j4
```

产物是 `android-build/build/outputs/apk/release/android-build-release-unsigned.apk`。模拟器把 `android_arm64_v8a` 换成 `android_x86_64` 并另用构建目录。

Android 构建启用了 `QT_ANDROID_LEGACY_PACKAGING`，FFmpeg 二进制会与 native 库一起被解压到可执行目录；这是 Android 10+ 能执行它们的必要条件。

用本地自签密钥签名（密钥不提交进仓库；如要长期发布请自行生成并保管）：

```bash
BT="$ANDROID_SDK_ROOT/build-tools/37.0.0"
APK=build-mobile-android-arm64/android-build/build/outputs/apk/release/android-build-release-unsigned.apk
"$BT/zipalign" -f -p 4 "$APK" ffchan-aligned.apk
"$BT/apksigner" sign \
  --ks "$HOME/.android/ffchan-mobile.keystore" \
  --ks-pass pass:android --key-pass pass:android \
  --out FFChan-Mobile-0.2.0-arm64.apk ffchan-aligned.apk
adb install -r FFChan-Mobile-0.2.0-arm64.apk
```

本机生成的 APK 在 `dist/`（已被 gitignore）：

- `dist/FFChan-Mobile-0.2.0-android-arm64.apk` — 真机 arm64
- `dist/FFChan-Mobile-0.2.0-android-x86_64-emulator.apk` — x86_64 模拟器

## 验证记录

| 设备 / 尺寸 | 结果 |
|---|---|
| 手机模拟器：1080×2400 | 竖屏底部导航、单列；文字编码转换/摘要与返回键、主题/中英文；图片导入、预览、1:1 裁剪 + 90° 旋转 + WebP/JPG 导出与系统分享；视频探测、转 MP4、裁剪 1–2 秒后输出 1 秒、提取 M4A、截取 JPG 画面。 |
| 平板模拟器：2560×1600，320dpi | 左侧导航栏、首页三列、图片/视频页左右双栏；图片导入与预览、视频导入与信息显示及双栏操作区正常。 |
| 折叠屏模拟器：折叠 1080×2092 / 展开 2208×1840，420dpi | 0.1.0 时验证过折叠/展开布局切换、概览与文字页；加入图片/视频页后尚未复测。 |

模拟器使用 Android 16（API 36）x86_64 镜像和 `-gpu host`。软件渲染（SwiftShader）下 Qt Quick 会出现纹理/文字条纹，改用 `-gpu host` 后正常。

## 后续

0. **共享 PC QML 交互**：先图片页，再视频页。抽出文件选择、任务执行、桌面设置与紧凑/触控布局，使桌面与移动使用同一套交互组件与选项模型；现有触控页作为过渡版保留。
1. **移动端视频后端抽象**：把 FFmpegService 的探测与进程执行抽成 `MediaRunner` 接口，为 iOS/OHOS 接入进程内 FFmpeg（FFmpegKit/libav）；Android 可继续用当前可执行文件实现。
2. **更完整的触控图片体验**：交互式裁剪框、翻转、更多格式与动图导出；复用桌面已有 Options 约定。
3. **视频**：播放/预览、更多编码与分辨率、后台任务与取消恢复。
4. 代码截图、办公文档、折叠屏铰链避让。
5. 实体 arm64 与 16 KB 设备验证；iOS / OHOS 平台工程。

## 许可

FFChan Mobile 以 GPL-3.0-or-later 发布。第三方组件保留各自许可：

- Qt（LGPL-3.0 / GPL-3.0 或商业许可）；
- zlib（zlib）；
- FFmpeg 8.1.4（GPL-2.0-or-later，按 GPL 配置构建）；
- x264（GPL-2.0-or-later）；
- libwebp 1.5.0（BSD-3-Clause）。

FFmpeg、x264、libwebp 的源码可从各自上游获取；`mobile/tools/build-android-ffmpeg.sh` 记录了下载地址、版本与构建开关。上游 FFChan 的 MIT 原文见 [LICENSE-MIT.md](./LICENSE-MIT.md)。
