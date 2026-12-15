# FFChan Mobile（Android 预览版）

FFChan 的移动端 fork，以 **GPL-3.0-or-later** 发布。上游 FFChan 原代码仍以 MIT 许可提供，原始声明见 [LICENSE-MIT.md](./LICENSE-MIT.md)。

当前 Android 版本 **0.1.0**，只接入了**文字编码**：格式互转、字符集、Base 系列、摘要与 HMAC。图片工坊、代码截图、音视频和办公文档尚未移植；首页对应卡片分别标为「待接入」或「后续」。

## 当前能力

- 文字编码：文本 / 十六进制 / 0x / 十进制 / 八进制 / 二进制 / C 与 Unicode 转义 / URL / 表单 / HTML 实体 / Quoted-Printable / Base 系列 / UTF-16·32 码元，以及摘要和 HMAC。
- 输入通过文本框；结果可复制到剪贴板。按系统返回键：先关闭选择弹窗，再返回概览页。
- 浅色 / 深色 / 跟随系统；中英文切换；状态栏和系统导航栏跟随应用主题，不申请网络和外部存储权限。
- 自适应布局：
  - 手机竖屏：底部导航、单列内容。
  - 平板 / 展开态折叠屏：左侧导航栏、多列卡片；文字编码页为左右两栏。
  - 折叠 / 展开会随窗口尺寸变化实时切换，应用保持当前页面与输入内容。
- 适配宽度断点：600dp（导航形态）、900dp（首页三列 / 两列说明卡片）、840×520dp（文字页双栏）。

## 已知限制

- 尚未做文件选择器和文件导入/导出；当前只支持键盘输入与剪贴板。
- 图片工坊、代码截图、音视频、文档未移植。音视频需要移动端 FFmpeg 后端；当前 APK 不包含 FFmpeg，也没有 INTERNET / 存储权限。
- 折叠屏按窗口宽度自适应，**尚未做铰链避让**（没有使用 Jetpack WindowManager 读取 hinge）。
- 尚未做后台任务、进程被杀后的任务恢复、系统分享入口。
- 本机验证使用 x86_64 模拟器；`arm64-v8a` APK 已构建并签名，但尚未在实体 arm64 设备上安装验证。
- iOS / OHOS 尚未开始。

## 目录

```text
mobile/
├── CMakeLists.txt        # 独立移动端目标，不编译 Qt Widgets / 桌面 AppShell
├── Main.qml              # 自适应根壳、导航与返回键路由
├── components/           # 触控组件、图标、选择弹层
├── pages/                # 概览、文字编码、设置
├── src/main.cpp          # 移动端入口、主题/语言持久化、系统栏
├── resources.qrc         # 图标、翻译、应用图标
├── assets/icons/         # SVG 图标
└── android/
    ├── AndroidManifest.xml
    ├── res/mipmap-*/     # 启动图标
    └── src/.../SystemBars.java
```

共享业务代码仍来自 `../src/services`、`../src/core`；通过 `FFCHAN_MOBILE` 编译开关去掉桌面专用的 `Sysfetch` 依赖。桌面目标 `../CMakeLists.txt` 未改动。

## 构建环境

- Qt **6.12.1**：主机 Qt 和 Android 目标套件（`android_arm64_v8a`；模拟器需要 `android_x86_64`）。
- Android SDK Platform **37.0**、Build-Tools **37.0.0**、NDK **30.0.16248370**、Platform-Tools、JDK 17。
- Gradle 9.5.1 / Android Gradle Plugin 9.2.1 由 Qt 构建脚本拉取；首次构建需要网络。

本机安装方式（示例）：

```bash
python3 -m aqt install-qt linux desktop 6.12.1 linux_gcc_64 -O ~/Qt
python3 -m aqt install-qt all_os android 6.12.1 android_arm64_v8a -O ~/Qt
python3 -m aqt install-qt all_os android 6.12.1 android_x86_64 -O ~/Qt
# Android SDK/NDK 由 sdkmanager 安装到 ~/Android/Sdk
```

Qt 6.8 起 Android 目标包在 aqt 里归到 `all_os`；`linux android` 列表可能仍停在 6.7.3。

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

用本地自签密钥签名（密钥不提交进仓库；如要长期发布请自行生成并保管）：

```bash
BT="$ANDROID_SDK_ROOT/build-tools/37.0.0"
APK=build-mobile-android-arm64/android-build/build/outputs/apk/release/android-build-release-unsigned.apk
"$BT/zipalign" -f -p 4 "$APK" ffchan-aligned.apk
"$BT/apksigner" sign \
  --ks "$HOME/.android/ffchan-mobile.keystore" \
  --ks-pass pass:android --key-pass pass:android \
  --out FFChan-Mobile-0.1.0-arm64.apk ffchan-aligned.apk
adb install -r FFChan-Mobile-0.1.0-arm64.apk
```

本机生成的 APK 在 `dist/`（已被 gitignore）：

- `dist/FFChan-Mobile-0.1.0-android-arm64.apk` — 真机 arm64
- `dist/FFChan-Mobile-0.1.0-android-x86_64-emulator.apk` — x86_64 模拟器

## 验证记录

| 设备 / 尺寸 | 结果 |
|---|---|
| Pixel 8 模拟器：1080×2400，420dpi | 竖屏底部导航、单列卡片；文字编码转换 / 摘要、格式选择、键盘弹出时隐藏底部导航、返回键先关弹窗再回概览；浅色 / 深色和中文 / English 切换正常。 |
| Pixel Tablet 模拟器：2560×1600，320dpi | 左侧导航栏、首页三列卡片、文字页左右双栏（等宽）。 |
| Pixel Fold 模拟器：折叠 1080×2092 / 展开 2208×1840，420dpi | 折叠态底部导航、单列；展开态左侧导航栏、双栏；折叠 / 展开后布局自动切换，概览与文字页均可打开。未验证铰链避让。 |

模拟器使用 Android 16（API 36）x86_64 镜像和 `-gpu host`。使用 SwiftShader 软件 GPU 的模拟器运行 Qt Quick 时会出现纹理 / 文字渲染条纹，属于模拟器 GPU 兼容问题；`-gpu host` 下正常。

## 后续

1. 图片工坊：移动文件桥（系统选择器 → 沙箱副本 → 分享 / 保存）、`ImageService` 核心链路、触控裁剪 / 缩放 / 格式转换。
2. 代码截图：复用渲染与分页，重做预览 / 导出交互。
3. 音视频：先验证 Android 上的嵌入式 FFmpeg（GPL 许可已确定），再决定转换 / 裁剪 / 抽取范围。
4. 折叠屏铰链避让与后台任务。

## 许可

FFChan Mobile 以 GPL-3.0-or-later 发布。第三方组件保留各自许可：Qt（LGPL-3.0 / GPL-3.0 或商业许可）、zlib（zlib）、QtSvg 等。上游 FFChan 的 MIT 原文见 [LICENSE-MIT.md](./LICENSE-MIT.md)。
