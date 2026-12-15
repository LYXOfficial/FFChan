# FFChan Mobile 交接文档

**交接时间**：2026-12-16（Asia/Shanghai）
**仓库**：本仓库 `main` 分支已合入移动端 fork 的全部工作；`origin` 为 `LYXOfficial/FFChan`。
**给接手 agent 的第一句话**：当前 Android 图片/视频页是“跑通链路的过渡版”，不是最终范围。用户已明确否决过度裁功能，要求 **PC 完整体验对齐**，并且必须补上 **后台任务**。不要再按最小子集继续加按钮。

---

## 0. 用户硬性要求（优先级最高）

1. **PC 完整体验对齐**：保留 PC 功能集合和操作流程，只把平台相关实现换成移动等价物；不能因为“手机先做简单版”就删功能。交互按用户选择的方案：**共享 PC QML 交互**，移动端做触控/响应式与平台适配。当前两页只有格式/质量/尺寸/裁剪比例/90°旋转和 MP4/音频/抽帧，远远不够。
2. **后台任务**：这是用户点名的必需项，当前完全没做。视频转换、图片批量导出等必须支持离开页面/切到后台继续执行，并有通知、进度、取消、失败处理；不能只在前台页面同步跑或被 Activity 杀死。Android 应使用前台服务（必要时 WorkManager/JobScheduler），iOS/OHOS 要按各自后台执行限制设计；长任务还需要队列持久化与进程重启恢复。
3. **最终平台目标**：Android 优先，最终支持 iOS 和 OHOS。尽量复用 PC/主线代码，不要复制业务逻辑。
4. **许可证**：移动 fork 为 GPL-3.0-or-later；上游 FFChan 的 MIT 原文保存在 `LICENSE-MIT.md`。Android FFmpeg 构建带 GPL 的 x264 和 libwebp。
5. **交付方式**：Android 先侧载，不使用付费开发者账号。原型/阶段版本不能宣称“功能完整”。

---

## 1. 当前完成状态

- `mobile/` 是独立 CMake 目标，不链接 Qt Widgets；共享 `TextCodecService`、`ImageService`、`FFmpegService`、`ThemeManager`、`Translator`、`Localization`，共享改动通过 `FFCHAN_MOBILE` 开关隔离。
- 已接功能：
  - 文字编码（完整）。
  - 图片：JPG/PNG/WebP 导出、质量三档、最长边 800/1280/2048/原图、居中 1:1/4:3/16:9 裁剪、90° 步进旋转；图片选择、预览、结果分享。
  - 视频：MP4 H.264/AAC 转码（CRF 三档）、起止秒裁剪、提取 M4A 音频、指定时间截 JPG 画面；有进度、取消和分享。
  - Android 系统文件选择器（Qt Quick Dialogs / SAF），输入复制到缓存；输出写入应用数据目录，通过 FileProvider 分享；不申请 INTERNET 或外部存储权限。
  - 自适应布局：手机底部导航 + 单列；平板/展开态折叠屏左侧 rail + 双栏内容；首页三列。已验证平板双栏加载。
  - 浅色/深色/跟随系统、中英文切换；状态栏和系统导航栏跟随主题。
- 版本号：Android `0.2.0`（`versionCode 2`）；`dist/FFChan-Mobile-0.2.0-android-{arm64,x86_64-emulator}.apk` 是 lint 修复前的过渡包。
- **未经过实体 arm64 真机验证**；x86_64 模拟器验证了手机和平板；折叠屏新图片/视频页未复测；图片/视频页仍是移动端自写的简化交互。

## 2. 已验证 / 未验证

已验证（x86_64 Android 16 模拟器，`-gpu host`）：

- 手机：文字编码、图片导入/预览/裁剪旋转/JPG 与 WebP 导出/分享；视频探测、MP4 转码、1–2 秒裁剪输出 1 秒、M4A 音频提取、JPG 抽帧；系统分享预览正常。
- 平板：图片/视频页左侧 rail + 右侧双栏加载正常。
- 桌面主线：`make lint JOBS=4` 通过（8 checks、0 findings）；`cmake --build build -j4` 通过；离屏烟测 `EXIT=124`。
- 全量 `make test` 本轮未跑。桌面旧 CMake 缓存曾引用不存在的 `libKF6WindowSystem.so.6.32.0`；重新执行 `cmake -S . -B build` 后改指向当前的 6.33.0 并构建成功。
- FFmpeg/FFprobe 16 KB 页对齐、x264/libwebp/zlib 已编入；APK 仍会把 `libffmpeg.so`/`libffprobe.so` 当 bundled lib 预加载，见“技术债”。

## 3. 必做工作一：PC 完整体验对齐

### 3.1 原则

- **PC 已有功能默认要保留**，按平台能力替换实现或交互，而不是删除。真正只能隐藏/替换的是桌面壳集成（托盘/悬浮窗/右键菜单/窗口置顶/Win11 菜单/桌面路径输入/多窗口/桌面快捷键/系统拖放）和桌面专用外部后端。移动端可用系统分享、SAF、应用内通知/前台服务、MediaCodec 替代。
- 交互使用 **共享 PC QML**。先图片页，再视频页；不要维护两套选项模型。当前 `mobile/pages/PicturesPage.qml`、`mobile/pages/VideoPage.qml` 是过渡 UI，后续应被共享交互替换，而不是继续扩写。
- 需要的选项、默认值、校验、错误文案、导出流程尽量复用 PC 的 JS/服务/控件。

### 3.2 图片

PC 图片页包含 6 个页签：格式/缩放/ICO、裁剪旋转、抠图、滤镜、调色、EXIF；还有动图、批量、大图转换模式、并排比较、缩放平移、metadata、lossless stream copy。**这些都应在移动端保留**（触控/紧凑布局 + 平台文件选择适配）。

当前 PC 入口/依赖（接手时重点看）：

- `qml/pages/PicturesPage.qml`（376 行）及 `qml/pages/pictures/`（40 个组件/JS）。
- 依赖桌面上下文：`sysfetch`、`taskQueue`、`ffmpeg`、`settings`、`imageService`、`i18n`；`PicturesGlue` 监听 `taskQueue.taskCompleted`；`PicturesOptions.js`/`PicturesFiles.js`/`PicturesViewMath.js` 依赖 page 对象和 `sysfetchRef/taskQueueRef`。
- `src/core/Sysfetch.h` 的 `openFiles/openFolder/saveFile` 是 **同步 QFileDialog**（Qt Widgets），不能直接用于移动端；需要改为异步文件端口/注入接口（QML FileDialog 或 Android SAF/JNI），并去掉 `confirmDialog`、桌面路径、Qt Widgets 依赖。
- 导出要接移动端后台任务队列，而不是在主线程/Activity 中同步跑。

### 3.3 视频

PC 视频页/转码服务提供的能力（预览/播放、码率或 CRF、分辨率、帧率、编码/容器、音频、滤镜、倍速/倒放、裁剪、字幕软硬处理、抽帧、GIF、队列/硬件探测等）也要按平台能力恢复，而不是只保留 MP4/音频/抽帧。

关键架构：

- `src/services/FFmpegService.*` 和 `src/services/ffmpeg/*` 是命令构建、校验、探测、硬件能力的共享层。
- Android 当前用打包的 `ffmpeg`/`ffprobe` 可执行文件 + QProcess 执行；iOS/OHOS 最终不能依赖子进程，需要在 `FFmpegService` 外抽探测/执行后端接口，替换为进程内 FFmpeg（FFmpegKit/libav 等）。iOS 还需注意后台执行限制；OHOS 同理。
- Android 硬件加速应以 MediaCodec 替代桌面的 VA-API/AMF/NVENC/QSV/VideoToolbox；软件编码需补齐 FFmpeg 编解码依赖（当前只有 x264、aac、libwebp、zlib；x265/libvpx/libaom/opus/lame/libass 等未编入）。
- **后台任务**：视频转码必须支持前台服务、通知进度、取消、队列和异常恢复。

### 3.4 代码截图 / 文档

- 代码截图渲染、分页、导出等引擎可复用；需接入移动文件导出和触控 UI。
- 文档内置引擎（含 OFD/PDF 等）可移植；外部 Office/WPS/LibreOffice/Pandoc 调用在移动端不适用，用内置引擎替代。系统文件入口/分享用 SAF。

### 3.5 折叠屏

用户之前要求竖屏/平板/折叠屏适配。当前按窗口宽度切换，未做铰链避让（Jetpack WindowManager/hinge）；需要补，尤其双栏与铰链区域。

## 4. 必做工作二：后台任务

当前没有：

- 没有任务队列、前台服务、通知、进程被杀后的恢复。
- `ImageService.exportImage` 在 QML 主线程同步执行；`FFmpegService` 用当前进程内 QProcess 直接跑；页面切换/应用进后台/Activity 重建不可靠。
- 没有 Android 前台服务、notification channel、WorkManager/JobScheduler、锁屏/Doze/OEM 后台策略处理。

建议先做统一任务队列（可复用 `TaskQueueManager` 的业务字段/状态机或抽兼容层），至少覆盖：

- 入队 -> 运行 -> 进度 -> 完成/失败/取消；通知栏进度/结果；分享结果按钮。
- 视频转码/裁剪/音频/抽帧/批量图片导出在后台继续。
- Android 前台服务（媒体处理类型）与 `POST_NOTIFICATIONS` 运行时权限策略（target 37；minSdk 28 注意旧版权限）。不要重新申请外部存储/INTERNET。
- 应用被杀/重启后的队列恢复策略和中间文件清理；大文件在应用数据目录的容量保护。
- iOS BGProcessingTask/beginBackgroundTask 限制与 OHOS 后台任务等价实现；不能在 iOS/OHOS 上假称 Android 的常驻方案可直接用。

## 5. 当前代码结构 / 关键文件

- `mobile/CMakeLists.txt`：独立移动目标；Android 打包 FFmpeg、legacy packaging、版本 0.2.0。
- `mobile/src/main.cpp`：入口，发布 `FFCHAN_MOBILE_FFMPEG/FFPROBE` 环境变量，注册 image provider、fileBridge、imageService、mediaService。
- `mobile/src/MobileFileBridge.*`：Qt Quick Dialogs 返回 `content://` 后的导入、视频头嗅探（部分 DownloadsProvider URI 无扩展名）、输出路径、FileProvider 分享（Android JNI `ShareHelper`）。
- `mobile/pages/{PicturesPage,VideoPage}.qml`：**过渡简化 UI**；`mobile/pages/HomePage.qml` 导航。
- `mobile/tools/build-android-ffmpeg.sh`：下载/编译 x264 + libwebp + FFmpeg 8.1.4（GPL、16 KB 页对齐）。
- `src/services/image/ImageInternal.cpp`：移动端 FFmpeg/FFprobe 路径走环境变量。
- `src/services/FFmpegService.cpp`、`src/services/ffmpeg/FfmpegPathResolver.cpp`：`FFCHAN_MOBILE` 保护桌面音频引擎与路径解析。
- `src/services/TextCodecService.cpp`、`src/core/ThemeManager.cpp`：移动开关。
- `mobile/src/MobileSettingsStub.cpp`：共享服务需要的设置读取默认值。
- `MOBILE.md`：构建/功能/范围说明；交接后应继续维护或链接本文件。
- 图片/视频共用的 PC QML 入口：`qml/pages/PicturesPage.qml`、`qml/pages/ConvertPage.qml` 及 `qml/pages/pictures/`、`qml/pages/convert/`；上下文注册见 `src/app/Loader.cpp`（`sysfetch/taskQueue/ffmpeg/imageService/settings/...`）和 `src/qml.qrc`（raw qrc 资源布局）。

## 6. 构建 / lint / 测试

环境（本机）：

- Qt 6.12.1：`$HOME/Qt/6.12.1/gcc_64` 主机、`android_arm64_v8a`、`android_x86_64`；Android 目标额外装 `qtimageformats`（WebP）、`QtQuick.Dialogs`。
- Android SDK `$HOME/Android/Sdk`：Platform 37.0、Build-Tools 37.0.0、NDK `30.0.16248370`、JDK 17 `/usr/lib/jvm/zulu-17`。
- 模拟器 AVD：`ffchan_phone`、`ffchan_tablet`、`ffchan_fold`。**必须 `-gpu host`**；SwiftShader 下 Qt Quick 会出假渲染条纹。设备启动后等 `dumpsys user` 到 `RUNNING_UNLOCKED`。
- 签名：`$HOME/.android/ffchan-mobile.keystore`，store/key password `android`，alias `ffchan`（不要丢；后续包要同钥匙才能覆盖安装）。不提交 keystore。
- 本机 Qt 6.12.1 路径是 `~/Qt/6.12.1/...`；Qt 6.8+ Android 包在 aqt 里为 `all_os`。

FFmpeg 构建：

```bash
export ANDROID_NDK_ROOT="$HOME/Android/Sdk/ndk/30.0.16248370"
ABI=x86_64   JOBS=4 mobile/tools/build-android-ffmpeg.sh
ABI=arm64-v8a JOBS=4 mobile/tools/build-android-ffmpeg.sh
```

- 产物：`dist/ffmpeg/android/<abi>/libffmpeg.so`、`libffprobe.so`（gitignore）。
- 先用 x86_64 模拟器验证，再构建 arm64。
- Android CMake 需要 FFmpeg 产物存在；`mobile/tools/build-android-ffmpeg.sh` 也会验证 x264/libwebp/zlib 编码能力。

构建（示例）：

```bash
export QT_HOST_PATH="$HOME/Qt/6.12.1/gcc_64"
export ANDROID_SDK_ROOT="$HOME/Android/Sdk" ANDROID_HOME="$ANDROID_SDK_ROOT"
export ANDROID_NDK_ROOT="$ANDROID_SDK_ROOT/ndk/30.0.16248370"
export JAVA_HOME=/usr/lib/jvm/zulu-17

cmake --build build -j4                            # 桌面
tools/test/run-isolated.sh --offscreen timeout 2s ./build/src/FFChan  # 期望 EXIT=124

/home/ariasaka/Qt/6.12.1/android_x86_64/bin/qt-cmake -S mobile -B build-mobile-x86 -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-mobile-x86 -j4
# 产物：build-mobile-x86/android-build/build/outputs/apk/release/android-build-release-unsigned.apk
# zipalign + apksigner 后安装；签名见上。
```

- Desktop 旧构建目录若报 `libKF6WindowSystem.so.6.32.0`，重新 `cmake -S . -B build` 即可（本机当前 6.33.0）。
- 主机 mobile 构建可用 `qt-cmake -S mobile -B .agents/_work/mobile-build-host`（本机已验证可编译、offscreen 启动 `EXIT=124`）。
- **lint 门禁**：`make lint JOBS=4` 已通过；当前本机 clang-tidy 23，CI 用 18。为让 23 也过：
  - 自动修复了 `performance-use-std-move`（8 个 textcodec 文件）并补 `<utility>`；
  - `SetupMac.cpp` 的静态 QString 提示改为内联；
  - `.clang-tidy` 设置 `bugprone-signed-bitwise.IgnorePositiveIntegerLiterals: true`；
  - `TextCodecBase/Base85/Charset/Escapes/Extra/Hash/Representations` 补齐无符号类型/位移操作数。
  - 不要再删除这些修复；如果 CI 的 clang-tidy 18 对 `IgnorePositiveIntegerLiterals` 有兼容问题，优先固定 CI 工具版本而不是回退全部。
- 全量测试未重跑；普通改动至少保持 `cmake --build build -j4` + 离屏烟测 `EXIT=124`，发布前再跑 `make check JOBS=4`。

## 7. 已知技术债 / 坑

- **AppData vs Cache**：Android API 30+ Qt 的 `qtprovider_paths.xml`（v30）没有 `cache-path`；输出写 `QStandardPaths::AppDataLocation`，不要写 Cache 再分享。输入导入目前放 Cache。
- **Movie URI**：DownloadsProvider 可能返回 `msf:21` 这种无扩展名 URI；`MobileFileBridge` 嗅探 ftyp/RIFF/MKV/FLV/TS，避免保存成 `.video`。
- **FileProvider**：分享 Intent 要给 send 和 chooser 都加 `FLAG_GRANT_READ_URI_PERMISSION`，并设置 ClipData；否则系统分享面板/接收方打不开。
- **FileDialog 过滤**：Qt Quick Dialog 在 Android 上名字过滤不总是按视频/图片限制；页面需探测并拒绝不符合类型的内容。
- **GridLayout 递归**：双栏页不要把 `Layout.preferredWidth` 绑定到 GridLayout 自己的 `width`；会触发 `Detected recursive rearrange` 卡死/空白。当前用 `Layout.preferredWidth: 1` + fillWidth 保持等宽。
- **TextField 绑定**：`MobileTextField` 用户编辑会打断 binding；加载新视频要显式把 `start/end/frame` 写回字段。
- **FFmpeg 打包**：`QT_ANDROID_EXTRA_LIBS` 要求 `.so` 名字，Qt 的 `bundled_libs` 会把 `libffmpeg.so`/`libffprobe.so` 当库预加载；目前可工作但浪费内存/语义不干净。可按需改为自定义 packaging overlay 直接放 `libs/<abi>`，避免 libs.xml 登记。`android:extractNativeLibs` 不要显式写（AGP 9.2 报错），用 `QT_ANDROID_LEGACY_PACKAGING TRUE`。
- **FFmpeg 可执行环境变量**：`FFCHAN_MOBILE_FFMPEG` / `FFCHAN_MOBILE_FFPROBE`，在 `main.cpp` 由 nativeLibraryDir 发布；`ImageInternal` 需要单独读 ffprobe 环境变量。
- **FFmpeg 错误显示**：完整 stderr 很长；UI 已压缩到错误行，但错误文案仍可能不完善。
- **图片预览线程**：当前 provider 在主线程更新；批处理/后台上线时要处理线程安全与取消。
- **桌面硬编**：PC 的 VA-API/AMF/NVENC/QSV/VideoToolbox 在移动端不能用，需 MediaCodec 适配。
- **iOS/OHOS 不能执行 ffmpeg 可执行文件**：必须抽 media runner 接口并做进程内后端。
- **当前 APK 不含后台任务**；不能把它当作最终交付。
- 项目根目录 `.agents/` 只允许保留 `OPEN_ISSUES.md` 和 `TEST_METHODOLOGY.md`；测试临时文件放 `.agents/_work/`（gitignore），不要提交截图/构建产物。
- 不要创建 `.vscode/`；不要直接运行 `./build/src/FFChan`，一律通过 `tools/test/run-isolated.sh`。
- 此次曾尝试把移动端拆到独立仓库 `/media/Coding/FFChan-Mobile`；已按用户指示撤销并合回 main。当前 `main` 是唯一维护点；不要在后续再次分仓。

## 8. 下一步建议顺序

1. 先做统一移动后台任务/队列 + Android 前台服务，作为图片/视频共享基础设施；同时把 `ImageService` 导出从主线程移出。
2. 图片页共享 PC QML：先实现文件/任务/设置依赖的可注入接口，再改桌面 `PicturesPage` 可 compact/触控布局，移动端直接挂载；恢复六个 tab 和动图/批量等。
3. 视频页共享 Convert 交互 + 后台执行；抽象 `MediaRunner`，Android 可保留可执行文件实现，iOS/OHOS 做进程内 FFmpeg；补编码器和 MediaCodec。
4. 代码截图、文档内置引擎；补折叠屏 hinge；实体 arm64/16 KB 验证；iOS/OHOS 平台工程。
5. 每个里程碑保留 PC 与移动的回归验证；不要再用“首版简化”砍等价功能。

## 9. 验收口径（建议）

- 图片：PC 图片页的可见能力在移动端可用（以平台能力隐藏/替换的只有桌面专属接入），共享选项模型，后台/取消/分享可靠。
- 视频：PC 视频核心流程与选项对齐；不依赖 QProcess 的进程内后端在 iOS/OHOS 可用；后台任务进程存续/通知/恢复。
- 后台任务：离开 Activity、切后台、锁屏后任务继续/可恢复，通知进度/取消/结果可用；Android 前台服务；iOS/OHOS 等价策略。
- lint：`make lint JOBS=4` 通过；桌面构建 + 离屏烟测通过；必要时 CI 通过。
- 实体 arm64 至少一台设备安装；16 KB 设备/emulator 验证。

—— 接手时先读本文件、`AGENTS.md`、`MOBILE.md`，再读 `qml/pages/PicturesPage.qml` 与 `qml/pages/ConvertPage.qml` 的依赖；有问题先向用户确认，但不要再把功能砍掉当默认。
