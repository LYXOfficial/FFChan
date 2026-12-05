# Round-6 图片工坊（PicturesPage / ImageService）巡检报告 — stream `img`

- 测试者：img-tester（只读巡检，独立 Xvfb `:111`，窗口 1180x730）
- 仓库：`/media/Coding/FFChan` @ `30bd329`（= a4a5e09 + Qt6.8 CI 兼容修复；运行中的进程启动于重建前，仅有版本守卫差异，功能行为一致）
- 会话目录：`/media/Coding/.ffchan-tmp/r6/img/`；截图证据：`.agents/screenshots/r6/img/`
- 素材：`/media/Coding/.ffchan-tmp/r6/img/work/assets/`（seed 自 `/media/Coding/.ffchan-tmp/r6/assets/`）
- 基线参考：`.agents/archive/round4/FIX_ROUND4.md`（M-27）、`.agents/archive/round5/FEATURES_ROUND5.md`

## 0. 已确认结论（增量更新中）

### PASS 项（附证据）

| ID | 项目 | 结果 | 证据 |
|----|------|------|------|
| A1 | 载入 `land_1600x1000.png` → 「裁剪与旋转」页 → 启用画面裁剪 | 通过。默认裁剪框居中 80%，界面显示「裁剪后尺寸: 1280 × 800 px」，与 0.8×1600 / 0.8×1000 一致；右侧栏提示「此为裁剪区域大小，叠加旋转或输出缩放后，最终尺寸会按比例同步更新（缩放比例不变）」 | `.agents/screenshots/r6/img/04-crop-enabled.png`、`33-crop-enabled-fresh.png` |
| A2-a | cropAngle=0，查看结果 + 导出 PNG | 通过。导出 `1280x800` RGBA，与界面「裁剪后尺寸」一致；预览区（44%，566x354）与导出图逐像素差异 RMSE=3.72 / max=92（含缩放重采样误差）；导出四角纯白、无透明像素；黑十字水平（content_angle=0.11°，band tilt=0.00°） | `12-A2-angle0-result.png`、`34-first-export.png`、`A2-crop0-export.png`（导出件副本） |
| A2-b | cropAngle=4°（滑块残留值），查看结果 + 导出 PNG | 通过。导出仍 `1280x800`（裁剪框尺寸不随 cropAngle 变化，符合设计）；导出内容倾斜 content_angle=4.19°（与界面角度 4° 吻合，误差 0.19°），全图 opaque（该角度下旋转矩形仍完全落在源图内）；同帧预览 `25-pictures-returned.png` 中黑十字同向倾斜，肉眼与导出方向一致 | `25-pictures-returned.png`、`A2-crop4-export.png`（导出件副本） |
| — | 裁剪框旋转方向约定（代码核对 + 像素抽测） | 代码 `applyCrop()`（`src/services/ImageService.cpp:1932-1953`）在裁剪框旋转时调用 `rotateAffineWithAlgo(..., -cropAngle, ...)`；QML 裁剪覆盖层 `rotation: cropAngle`（`qml/pages/PicturesPage.qml:1215,1231`）。实测角 4° 时导出内容向 -4° 方向倾斜、预览叠加层向 +4° 旋转，两者互为逆变换，方向一致（PASS） | `A2-crop4-export.png`、`25-pictures-returned.png` |

### 受限/未测（原因）

| ID | 项目 | 状态 | 原因 |
|----|------|------|------|
| A2-c | cropAngle 0/+15/-15/45/-90/180 全矩阵 + 每角度「调整裁剪框」/「查看结果」截图 + 导出像素核验 | **受限，仅完成 0° 与 4° 抽测** | 每次导出后「处理队列」浮层（QueueFlyout）自动展开并随已完成行数增高：6 行时覆盖右侧参数面板 y≈70..547，正好盖住「调整裁剪框/查看结果」按钮（y≈366）与「裁剪框角度」滑块（y≈426），后续点击全部落在浮层上；同一路径重复导出又触发「文件已存在」冲突（设置默认 `overwrite/warn=true`），需手动点「替换」。约 03:32 后主窗口所有截图字节完全一致（139KB→同一 sha256），界面不再响应上述坐标点击，矩阵无法继续。详见 O-1/O-2。 |
| A2-d | 方向一致性四角颜色对照（红/绿/蓝/黄最终落点） | 受限 | 默认 80% 裁剪框在 ±15° 时四角色块已落在裁剪框外（按几何计算），无法用四角颜色判断；需先把裁剪框拖到全幅（原计划 A3 拖角），因 A2-c 阻塞未执行 |
| A3 | 角度 15° 下拖拽四角手柄缩放、尺寸联动 | 未测 | 同上阻塞 |
| A4 | 「查看结果」/切页签后预览与导出一致性 | 部分通过（0° 已做逐像素 diff），切页签往返未测 | 同上阻塞 |
| A5 | 竖图/方图 cropAngle ±15/45 抽测 | 未测 | 同上阻塞 |
| A6 | 同参数四路导出（单图 PNG / 动图帧 / ICO / FFmpeg 路径 TIFF/AVIF） | 未测 | 同上阻塞 |
| B | 整图旋转 rotateDeg + rotateScale + rotateCropOverflow 矩阵、estimateExportSize 与实际宽高对比 | 未测 | 同上阻塞（右侧面板下半部分需滚动，被浮层覆盖） |
| C | rotateAlgo 抗锯齿（supersample/bicubic/bilinear/neighbor） | 未测 | 同上 |
| D | 比例缩放 × 裁剪/旋转联动、maxLongEdge | 未测 | 同上 |
| E | >144MP 大图模式、±90/翻转、FFmpeg 导出、>400MP 拒绝 | 未测 | 同上 |
| F | 批量模式、并排对比、批量命名 | 未测 | 同上 |
| G | 设置页透明棋盘格配色自定义 + 主题切换 + 重启保留 | 未测 | 同上 |

### 观察项（未定性为缺陷，需 Lead 判断/复测）

- **O-1（P3 观感/UX 误导，待确认）**：任务队列浮层（`QueueFlyout`）在导出完成后自动展开，且会随已完成任务行数增高；当行数 ≥6 时浮层覆盖右侧参数面板 y≈70..547，遮住「裁剪与旋转」页的「调整裁剪框/查看结果」「裁剪框角度」等控件。浮层虽有 `closePolicy: CloseOnEscape | CloseOnPressOutside`（`qml/components/QueueFlyout.qml:68`），但实测按 Esc 后并未收起（或收起后下一次导出立即重新展开），导致连续调参导出时无法点到面板控件。证据：`.agents/screenshots/r6/img/26-queue-open.png`、`A3-crop45-adjust.png`（与上一张截图字节相同，UI 冻结）。
- **O-2（P3，待确认）**：设置页「已有文件替换警告」开关（`qml/pages/SettingsPage.qml:831`，默认 `true`）在会话中切换为关闭后（截图 `24-overwrite-warn-off.png` 状态为灰），本会话后续导出仍出现「文件已存在」冲突行，且 `$GUI_DIR/work/ffchan_config.yaml` 中始终没有写入 `overwrite/warn` 键（仅有 ffmpeg-path/theme/language/ffmpeg）。疑为开关未持久化/未生效，或 YAML 保存时机问题；**未能确认**（切换后约 1 分钟内我 `gui_stop` 重启了实例，可能丢失未落盘状态；但同一会话内后续冲突说明当时也未生效）。需专项复测设置项持久化。
- **O-3（P3，代码层风险，未像素验证）**：`rotateAffineWithAlgo()` 输出缓冲 `pmOut.fill(0)`（`src/services/ImageService.cpp:805-807`），源图外的采样返回全透明。cropAngle 让裁剪框旋转后，默认 80% 裁剪框在大角度（如 15° 时旋转矩形高 1104px > 源图 1000px）会超出源图边界，导出 PNG 边缘将出现透明楔形；JPG 等无 alpha 格式会按背景色/黑色填充。预览（QML 覆盖层 + 服务端 processImage）在理论上一致，但未能在 GUI 完成像素验证。

## 1. A2 cropAngle 全角度矩阵（land_1600x1000，默认裁剪框 1280×800）

固定流程：载入 → 「裁剪与旋转」→ 启用裁剪（默认框 1280×800）→ 设角度（0/-90/180 用预设按钮；±15/45 用校准后的滑块并回读，误差 ≤0.2°）→「调整裁剪框」截图 →「查看结果」截图 → 导出 PNG → 像素核验。
角度校准：`cropAngle` 滑块 0° 手柄中心 x=998.6，0.8398 px/deg（用 0°/+90° 两预设标定）。

| cropAngle | 框架实测角 | 导出尺寸 | 导出内容旋转（像素实测） | 预览 vs 导出 RMSE | 导出透明像素占比 | 结论 |
|---|---|---|---|---|---|---|
| 0° | 0.02° | 1280×800 | 0.00° | 3.72 | 0.0% | PASS：尺寸=界面显示 1280×800，画面不旋转 |
| +15° | +15.15° | 1280×800 | -15.0°（Qt 逆时针） | 4.41 | 1.0% | PASS：框架 +15° 与内容 -15° 互为反向（拉直语义正确）；导出=裁剪框尺寸 |
| -15° | -15.17° | 1280×800 | +15.0° | 4.40 | 1.0% | PASS：同上，方向对称正确 |
| +45° | 22.71°* | 1280×800 | -45°（TOP 标签落在左上、BOTTOM 在右下，见截图；垂直臂斜率测量为另一条臂 -44.0°） | 5.10 | 11.0% | PASS：内容逆时针 45°；*框架 PCA 因旋转框被画布裁切而失真，方向以 TOP/BOTTOM 标签与预览对照为准 |
| -90° | 0.14°（轴对齐，符合预期） | 1280×800 | 轴对齐 0°（90° 旋转后十字重新轴对齐） | 4.83 | **21.7%** | PASS（裁正语义）但见 IMG-Q2：1280 长边旋转 90° 后超出源图 1000 高，导出左右出现透明竖带 |
| 180° | 0.08°（轴对齐） | 1280×800 | 0.00°（上下左右翻转） | 4.54 | 0.0% | PASS |

- **尺寸一致性**：6 个角度导出均为 `1280x800`，与界面「裁剪后尺寸: 1280 × 800 px」一致；cropAngle 不改变输出尺寸（符合 `estimateExportSize()` 只按 cropW/cropH 折算的设计，`src/services/ImageService.cpp:172-183`）。
- **预览/导出一致性**：6 个角度「查看结果」预览（44% 显示，566×354）与导出图缩放后逐像素 RMSE 3.7–5.1（含双线性缩放误差），即预览与导出在旋转方向、裁切范围、透明区域上一致 → 方向一致性 PASS（不再依赖四角颜色）。
- **方向约定核对**：导出 `applyCrop()` 用 `-cropAngle`（`src/services/ImageService.cpp:1951`），QML 裁剪框 `rotation: cropAngle`（`qml/pages/PicturesPage.qml:1215,1231`）；实测 +15° 时框架顺时针 +15°、导出内容逆时针 -15°，两者互逆，与「Lightroom 拉直」语义一致。
- 证据截图：`A2-crop0/-crop15/-cropm15/-crop45/-cropm90/-crop180` 的 `-adjust.png` 与 `-result.png`；导出件副本待补（`a2c_c*.png` 在会话 assets 目录）。

### 新发现

- **IMG-Q2 | P3 | cropAngle 旋转框不做边界约束，大角度/90° 导出出现透明边带，界面无提示**
  - 文件:行号：`src/services/ImageService.cpp:1951`（`applyCrop` 直接按 `-cropAngle` 旋转后裁切，不校验旋转矩形是否落在源图内）；`src/services/ImageService.cpp:805-807`（`rotateAffineWithAlgo` 输出 `pmOut.fill(0)`，源图外采样为透明）
  - 复现：载入 `land_1600x1000.png` → 裁剪与旋转 → 启用裁剪（默认 1280×800）→ 裁剪框角度设为 -90°（或 +90°）→ 查看结果 → 导出 PNG。
  - 实际：导出 1280×800，左右各出现约 140px 宽的透明竖带（透明像素占 21.7%）。原因：裁剪框 1280 长边旋转 90° 后需要 1280px 的源图高度，而源图仅 1000px 高。界面没有任何"该角度下裁剪框超出原图"的提示；预览里透明区显示棋盘格（与导出一致，不算不一致）。
  - 期望：① 旋转裁剪框时按源图边界约束/提示（或至少在大角度下显示警示）；② 若允许超出，明确提示导出会产生透明/填充区域。
  - 证据：`.agents/screenshots/r6/img/A2-cropm90-result.png`、`A2-cropm90-adjust.png`（导出件 `a2c_cm90.png` 透明占比 21.7%）
  - 新发现（对照 FIX_ROUND4 M-27 / FEATURES_ROUND5 未见到相关条目；M-27 为旧裁剪/旋转缺陷）

- **IMG-Q3 | P3 | 裁剪框旋转时框架在「调整裁剪框」画布中被裁切，45° 时 PCA/视觉对角线超出画布**
  - 复现：同上，cropAngle=45° → 调整裁剪框视图。裁剪框四角部分超出预览画布（截图里左上/右下角柄贴边），虽然可拖动，但用户看不到完整框架。
  - 期望：预览画布应留出旋转外接框余量（或缩小预览比例），保证完整框可见。
  - 证据：`A2-crop45-adjust.png`

## 2. A3 拖拽四角缩放 + 全幅方向验证 / A4 切页签一致性

| ID | 项目 | 实测 | 结论 |
|---|---|---|---|
| A3-1 | 0° 下拖四角外扩到全幅 | 起始 1280×800（框 271..736/215..510），四次角柄拖拽后框扩到图像全幅（bbox 214..793/179..546），界面「裁剪后尺寸」由 1280×800 变为 **1600×1000 px**，角柄跟手 | PASS |
| A3-2 | 15° 下拖左上角柄内缩 | 由全幅状态切回默认 80% 框（关/开裁剪开关重置为 0.1/0.8），角度 15°（界面回读），拖 TL 角柄 (323,169)→(365,198)；界面「裁剪后尺寸」变为 **1140 × 749 px**；导出 PNG = **1140×749**，内容实测 14.99°（Qt -15°），与界面尺寸完全一致 | PASS |
| A3-3 | 全幅 + 15° 方向验证（TOP/BOTTOM 标签） | 全幅 1600×1000 + cropAngle=15°：导出 1600×1000，内容 -15°（逆时针）；源图 TOP 标签落在导出 (679,53)（中心线 800 的左侧），BOTTOM 落在 (925,945)（右侧），即上边缘向**左**旋转 = 逆时针 = 裁剪框 +15° 的互逆方向；预览（查看结果）与导出 RMSE=3.09 | PASS（方向一致） |
| A4 | 「查看结果」→ 切到「格式与缩放」→ 回到「裁剪与旋转」→ 再导出 | 回来后界面仍显示「裁剪后尺寸 1140×749」「裁剪框角度 15°」；重新导出与切页签前的导出**逐像素完全相同**（max diff=0，differing=0.0000） | PASS（离开页签不会丢失 cropAngle） |

补充证据：`A3-0-fullcrop-adjust.png`、`A3-15-drag-tl.png`、`A3-15-drag-tl-result.png`、`A3-full15-adjust.png`、`A3-full15-result.png`、`A4-back-to-crop.png`、`A4-back-result.png`。

### 新发现（更新 IMG-Q3 严重度）

- **IMG-Q3 | P2 | 启用 cropAngle 且裁剪框较大时，旋转后的裁剪框角柄超出预览画布，无法拖动缩放**
  - 位置：`qml/pages/PicturesPage.qml:1170-1330`（cropOverlay 与角柄仅由 `imgStage` 的 `anchors.fill: parent` 定位，画布不随旋转外接框缩放）
  - 复现：载入 `land_1600x1000.png` → 启用裁剪 → 拖四角至全幅（裁剪后尺寸 1600×1000）→ 裁剪框角度 15° → 「调整裁剪框」。
  - 实际：`A3-full15-adjust.png` 中裁剪框旋转 15° 后只有左上/右下两个角柄可见（且被画布上下边缘裁切），右上/左下两个角柄完全在画布外，无法抓取；框的右边线也被画布右缘截断。用户无法在该状态下缩放裁剪框（只能先回 0° 缩框再旋转）。
  - 期望：预览画布对旋转框留出余量（按旋转外接框自适应缩放），或至少把角柄吸附在可视区域内。
  - 证据：`A3-full15-adjust.png`、`A3-0-fullcrop-adjust.png`（同状态 0° 时四角柄可见）
  - 新发现

> **增量说明**：第 0 节写于矩阵受阻时，其中「A2-c 受限」已被第 1 节的完整 6 角度矩阵取代；以第 1 节为准。

## 3. A5 竖图 / 方图 cropAngle 抽测

| 图 | cropAngle | 界面「裁剪后尺寸」 | 导出实际 | 方向（内容实测） | 透明占比 | 结论 |
|---|---|---|---|---|---|---|
| `port_1000x1600.png` | +15° | 800 × 1280（80% 默认框） | **800×1280** | -15.00°（= 裁剪框 +15° 的逆） | 1.0% | PASS |
| `square_1200x1200.png` | +15° | 960 × 960 | **960×960** | -15.00° | 0% | PASS |
| `port_1000x1600.png` | 45° | 800 × 1280 | 800×1280（一次成功产物） | 检测不可靠（45° 十字双臂等宽，测量脚本无法区分垂直/水平臂） | 11.0% | 部分（尺寸 PASS，方向未确认） |
| `square_1200x1200.png` | -15° / 45° | — | 污染：一次误把整图 `rotateDeg` 设成 -17°，产物为 1200×1200 全图 / 960×960 混合旋转 | 未确认 | — | 受限（会话控件坐标混淆，见第 5 节说明） |

- 证据截图：`A5-port15-adjust/result`、`A5-square15-adjust/result`、`A5f-port45f-adjust/result`、`A5-squarem15e-result` 等（`.agents/screenshots/r6/img/A5-*.png`）。导出件：`/media/Coding/.ffchan-tmp/r6/img/work/assets/a5_port45f.png`（800×1280）、`manual_y.png`（800×1280，content -15.00°，transp 1.0%）。
- 说明：45° 时两臂等宽导致 my 的 `content_angle` 拟合不可用；该角度的方向以 A2 矩阵中 45° 的裁剪框 + TOP/BOTTOM 标签证据为准。

## 4. A6 四路导出（单图 PNG / 动图单帧 / ICO / FFmpeg 路径）— **受限，未完成**

- 已验证单路：**单图 PNG** 在 cropAngle 15° 下导出正确：
  - `land_1600x1000` 全幅：1600×1000、content -15.01°、透明 11.5%（`a3_full15.png`）；
  - `port_1000x1600` 默认框：800×1280、content -15.00°、透明 1.0%（`manual_y.png`）。
- ICO / TIFF / AVIF / 动图帧：**未完成**。A6 脚本连续三次 `EXPORT_FAIL`：`处理队列` 浮层（非模态 Popup，`parent: Overlay.overlay`，见 `qml/MainWindow.qml:628`）在每次入队时自动展开（`qml/MainWindow.qml:205-212`），而 popup 会把「第一次外部点击」吞掉用于关闭自身——导出按钮在浮层外，因此单击导出只会关掉浮层而不会入队；ICO/TIFF 的格式按钮点击同样被吞。最终 `a6_ico.png`、`a6_tiff.png`（06:40/06:42，38493B）实际仍是 PNG 内容，不能作为四路对比证据。
- 未测项：动图 `anim_4f.gif` 第 2 帧的帧选择与导出方向、ICO 方向、TIFF/AVIF（FFmpeg 路径）方向。**受限 + 原因：上述浮层点击吞噬问题；建议下一阶段脚本改用「每次导出前先把输出 stem 改成唯一名 + 先点预览空白两次关浮层 + 导出点击一次」，或直接调用 ImageService 的 C++ 单测路径。**

## 5. B / C / D / E / F / G — 未测（受限）

| 项 | 状态 | 受限原因 |
|---|---|---|
| B 整图旋转 rotateDeg × rotateScale × rotateCropOverflow，estimateExportSize vs 实际宽高 | 未测 | 时间被 A2 矩阵执行及浮层/冲突排查占满；右侧面板下半部需滚动（滚轮可滚动但每次坐标随内容变化）。`estimateExportSize()`（`src/services/ImageService.cpp:172-229`）与 QML `pictures.outputW/outputH`（`qml/pages/PicturesPage.qml:451-455`）代码层一致，但未实测。 |
| C rotateAlgo 抗锯齿（supersample/bicubic/bilinear/neighbor） | 未测 | 同上；`aa_source_1600x1000.png` 未载入 |
| D 比例缩放 × 裁剪/旋转联动、maxLongEdge | 未测 | 同上；仅确认代码中 export 缩放发生在 crop+rotate 之后（`ImageService::processImage` 步骤 7） |
| E 大图模式（huge_15000x10000 / absurd_21000x19500） | 未测 | 同上 |
| F 批量模式 / 并排对比 | 未测 | 同上（仅截图 `12-A2-angle0-result.png` 中「并排对比」按钮可见） |
| G 设置页透明棋盘格配色 | 部分观察 | 设置页截图 `22-settings-top.png` 显示「透明背景格子」卡片有浅色/深色各 2 个色块（默认 #FFFFFF/#E8ECF4 与 #2A2D36/#333743，见 `ffchan_config.yaml` 的 `checker:` 段）；未做改色→预览实时生效验证 |

## 6. 缺陷 / 观察项汇总（本轮新增）

| ID | 严重度 | 标题 | 位置 | 证据 |
|---|---|---|---|---|
| IMG-Q1 | **P2** | 任务队列浮层在每次入队时自动展开，遮挡右侧参数面板并吞掉第一次外部点击，连续调参→导出流程被打断 | `qml/MainWindow.qml:205-212`（onTaskEnqueued → queueFlyout.open()）、`qml/components/QueueFlyout.qml:66-68`（宽 420 / 高 ≤520，`closePolicy: CloseOnEscape \| CloseOnPressOutside`，`parent: Overlay.overlay` 见 `qml/MainWindow.qml:628`） | `26-queue-open.png`、`82-export-result.png`、`84-export-manual-y.png` |
| IMG-Q2 | P3 | cropAngle 旋转裁剪框不做源图边界约束，±90° 等大角度导出出现透明竖带，界面无提示 | `src/services/ImageService.cpp:1951`（applyCrop 直接旋转裁切）、`src/services/ImageService.cpp:805-807`（`pmOut.fill(0)`） | `A2-cropm90-adjust.png`、`A2-cropm90-result.png`；导出 1280×800 透明 21.7% |
| IMG-Q3 | **P2** | 大裁剪框 + cropAngle 旋转后，裁剪框角柄超出预览画布（四角仅 2 个可见且被边缘裁切），无法拖动缩放 | `qml/pages/PicturesPage.qml:1170-1330`（overlay/handles 仅按 imgStage 定位，不随旋转外接框缩放） | `A3-full15-adjust.png`（对比 `A3-0-fullcrop-adjust.png` 四角柄可见） |
| IMG-Q4 | P3 | 「已有文件替换警告」默认开启（`settings.overwriteWarnTitle` 默认 true）时，同路径重复导出每次都要手动选「替换」；批量/连续导出场景容易积压冲突任务 | `qml/pages/SettingsPage.qml:831`、`src/core/TaskQueueManager.cpp:428-438` | `62-after-manual-export.png`、`86-state3.png` |

补充（非产品缺陷，工具链注意）：`gui_lib.sh` 的 `gui_start` 会用仓库根 `ffchan_config.yaml` 覆盖 `$GUI_DIR/work/` 配置，重启会丢失会话中改过的设置（如 overwrite/warn、checker 配色）；因此每轮重启后需重新关闭替换警告或改用唯一输出名。

## 7. 通过项覆盖率小结（本 stream）

- 已 PASS：A1（载入/裁剪页/默认框 1280×800）、A2 全 6 角度（尺寸、裁剪框角度 vs 导出内容方向互逆、预览 vs 导出 RMSE 3.7–5.1）、A3-1/A3-2（0° 与 15° 下四角拖拽、尺寸联动、导出=界面尺寸）、A3-3（全幅 15° 方向：框架顺时针、内容逆时针、TOP 标签落在中心左侧）、A4（切页签往返后导出逐像素一致）、A5 的 port15 / square15。
- 部分通过：A2 的 ±90/180 方向（内容轴对齐后只能靠预览一致性 RMSE 与对称性判断）、A5 的 45°（方向检测不可靠）。
- 未测/受限：A6 的 ICO/动图帧/TIFF-AVIF 三路、B、C、D、E、F、G（原因见第 5 节）。
- 截图总数：`.agents/screenshots/r6/img/` 下 80+ 张（含失败/调试帧）；关键证据为上述各表引用文件。
