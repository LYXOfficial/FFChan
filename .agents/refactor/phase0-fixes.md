# 阶段 0 回归修复设计（等交接后落地）

基线：`30bd329`。自动化基线（测试 Session 实测）：ctest 23/23、lint 7/7、离屏冒烟 EXIT=124。
待修：R6-L01 / R6-L02 / R6-L03（+ 交接时 4 个测试流的其余 findings）。

## L-01 拖入未知扩展名 → 不弹替换确认、不切页，改为轻量提示

文件：`qml/MainWindow.qml`

1. 在 `routeDroppedFile()` 中把最后一个 `else`（原 71–73 行）改为：

```qml
        } else {
            // Unrecognized drop: never route it to the media page (that used to
            // ask to clear media parameters and jump pages for unrelated files).
            showDropToast(i18n.tr("drop.unsupportedType").replace("%1", sysfetch.fileName(localPath)))
        }
```

（`i18n.locale` 由调用时的 `i18n.tr` 即时求值，无需绑定。）

2. 根对象新增函数：

```qml
    function showDropToast(text) {
        dropToast.message = text
        dropToastTimer.restart()
    }
```

3. 在 `globalConfirm` 之后新增浮层（保持 `z` 高于页面内容、低于拖拽提示）：

```qml
    // Transient bottom-centre hint for rejected drops (unrecognized file types).
    Rectangle {
        id: dropToast
        objectName: "dropRejectToast"
        property string message: ""
        z: 101
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 24
        width: Math.min(parent.width - 48, 520)
        height: dropToastLabel.implicitHeight + 20
        radius: 12
        color: theme.surfaceColor
        border.width: 1
        border.color: theme.borderColor
        visible: opacity > 0.01
        opacity: message.length > 0 ? 1.0 : 0.0
        Behavior on opacity { NumberAnimation { duration: 140; easing.type: Easing.OutCubic } }

        Label {
            id: dropToastLabel
            anchors.centerIn: parent
            width: parent.width - 24
            wrapMode: Text.WordWrap
            horizontalAlignment: Text.AlignHCenter
            text: dropToast.message
            color: theme.textColor
            font.pixelSize: 12
        }

        Timer {
            id: dropToastTimer
            interval: 4000
            onTriggered: dropToast.message = ""
        }
    }
```

i18n：`drop.unsupportedType` = zh「不支持的文件类型：%1」/ en「Unsupported file type: %1」。

测试：`tst_qml_smoke.cpp` 新增 `routeDroppedUnknownFile_isIgnored`：写 `junk.xyz` → 记录 `currentTab`
→ `routeDroppedFile` → 断言 `currentTab` 不变、`findChild("dropRejectToast")` 的 `message` 非空。

## L-02 大图警告：i18n / 不重叠 / 不重复 / 单位一致

文件：`qml/pages/PicturesPage.qml`、`src/services/ImageService.h/.cpp`、translations。

1. 大图模式不再显示底部警告条（右侧 `pictures.largeMode.notice` 已是 i18n 且信息更全，
   尺寸信息在底部元数据条）：`visible: ... && !picturesPage.largeImageMode`。
2. 底部警告条抬到缩放浮条之上（浮条占 `bottomMargin 60..96`）：
   - 单文件：`anchors.bottomMargin: 104`
   - 批量：`anchors.bottomMargin: (parent.height - picturesBatchStrip.top) + 44`
3. 保留的警告（截断动图）走 i18n：C++ 新增
   `Q_PROPERTY(QString loadWarningKey ...)` + `Q_PROPERTY(QVariantList loadWarningArgs ...)`（均 `NOTIFY sourceChanged`），
   在 `loadImage()` 设置 `pictures.loadWarning.animTruncated`（args = 已加载帧数 / 总帧数 / 预算 MB），
   `activateLargeMode()` 与 `clearImage()` 清空；`m_loadWarning`（中文诊断/`lastMessage`）保持不变。
   QML 文案绑定：key 非空时 `i18n.tr(key)` 逐参数替换 `%N`（显式读 `i18n.locale` 建立依赖），否则回退 `loadWarning`。
4. i18n：`pictures.loadWarning.animTruncated` = zh「动图帧数过多，仅加载前 %1 帧（共 %2 帧，内存上限 %3 MB）」
   / en「Too many animation frames: only the first %1 of %2 frames were loaded (memory limit %3 MB)」。

测试：扩展现有 `loadImage_animFrameBudgetTruncates`，断言 `loadWarningKey` 与 args；GUI 侧大图用例已有
`loadWarning` 非空断言（保持不变）。

## L-03 单实例锁与 TMPDIR 解耦

文件：`src/main.cpp`（+ `#include <QFileInfo>`）

```cpp
  const QString dataDir = FFChan::AppPaths::dataDirectory();
  // Keep the lock outside QDir::temp(): two launchers with different TMPDIR values
  // (shell vs. systemd PrivateTmp) would otherwise take different locks and open
  // two windows. Fall back to the system temp dir when the data dir is read-only.
  QString lockDir = dataDir;
  if (!QFileInfo(lockDir).isWritable())
    lockDir = QDir::tempPath();
  QLockFile instanceLock(
      QDir(lockDir).filePath(QStringLiteral("ffchan_instance_%1.lock").arg(static_cast<qulonglong>(qHash(dataDir)))));
```

验证（Xvfb `:96`）：同 `FFCHAN_CONFIG_DIR`、A 设 `TMPDIR=/media/Coding/.ffchan-tmp`、B 设 `TMPDIR=/tmp`
→ 第二个实例必须弹「FFChan 已在运行」并退出；同 TMPDIR 行为不变。

## 其它 4 个测试流的 findings

交接后逐条定性：真回归 → 修；观察项/非本 feat 引入 → 记入报告不修（避免"顺手改需求"）。
