// Unit / integration tests for FFChan::ImageService.
//
// Covers the multi-frame loader, the non-destructive preview pipeline and the
// whole QImageReader/QImageWriter + FFmpeg export matrix.  Every assertion is
// written against the intended user-visible contract, so a failure means the
// service itself misbehaves -- not that the test harness is unstable.
//
// Environment dependent features (missing Qt image plugins, missing FFmpeg
// encoders) are detected at runtime and reported as QSKIP, never as failures.
#include "services/ImageService.h"
#include "support/ffchan_test.h"

#include <QBuffer>
#include <QColor>
#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QImageWriter>
#include <QPainter>
#include <QRegularExpression>
#include <QSet>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace FFChan;

namespace {

QString fixture(const QString &name) { return FFChanTest::fixturePath(name); }

QStringList imageWriterFormats() {
  static QStringList formats;
  if (formats.isEmpty()) {
    for (const QByteArray &f : QImageWriter::supportedImageFormats())
      formats << QString::fromLatin1(f).toLower();
  }
  return formats;
}

QStringList imageReaderFormats() {
  static QStringList formats;
  if (formats.isEmpty()) {
    for (const QByteArray &f : QImageReader::supportedImageFormats())
      formats << QString::fromLatin1(f).toLower();
  }
  return formats;
}

QString canonicalFormat(QString ext) {
  ext = ext.toLower();
  if (ext == "jpg")
    return QStringLiteral("jpeg");
  if (ext == "tif")
    return QStringLiteral("tiff");
  return ext;
}

bool canWriteWithQt(const QString &ext) { return imageWriterFormats().contains(canonicalFormat(ext)); }

void recordFailure(const QString &message) { QTest::qFail(qPrintable(message), __FILE__, __LINE__); }
bool canReadWithQt(const QString &ext) { return imageReaderFormats().contains(canonicalFormat(ext)); }

// Parses `ffmpeg -encoders` once and answers "is this encoder available?".
bool ffmpegHasEncoder(const QString &name) {
  static QSet<QString> encoders;
  static bool scanned = false;
  if (!scanned) {
    const auto result =
        FFChanTest::runProcess(FFChanTest::ffmpegBin(), {QStringLiteral("-hide_banner"), QStringLiteral("-encoders")});
    for (const QString &line : QString::fromUtf8(result.out).split('\n')) {
      for (const QString &part : line.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts)) {
        encoders.insert(part);
      }
    }
    scanned = true;
  }
  return encoders.contains(name);
}

QImage readImageFile(const QString &path, QString *error = nullptr) {
  QImageReader reader(path);
  reader.setAutoTransform(false);
  QImage img = reader.read();
  if (img.isNull() && error)
    *error = reader.errorString();
  return img;
}

QByteArray readFileBytes(const QString &path) {
  QFile f(path);
  if (!f.open(QIODevice::ReadOnly))
    return {};
  return f.readAll();
}

bool writeImageFile(const QString &path, const QImage &img) { return img.save(path, "PNG"); }

// 64x64 fully transparent canvas with an opaque 32x32 blue square in the middle.
QImage makeMattingSource(int centerAlpha = 255) {
  QImage img(64, 64, QImage::Format_ARGB32);
  img.fill(Qt::transparent);
  QPainter p(&img);
  p.fillRect(QRect(16, 16, 32, 32), QColor(0, 0, 255, centerAlpha));
  p.end();
  return img;
}

QImage makeSolid(const QSize &size, const QColor &color) {
  QImage img(size, QImage::Format_ARGB32);
  img.fill(color);
  return img;
}

// Counts pixels that were fully transparent before but turned opaque afterwards.
int opaqueTransparentRegression(const QImage &before, const QImage &after) {
  int bad = 0;
  for (int y = 0; y < before.height(); ++y) {
    for (int x = 0; x < before.width(); ++x) {
      if (qAlpha(before.pixel(x, y)) == 0 && qAlpha(after.pixel(x, y)) != 0)
        ++bad;
    }
  }
  return bad;
}

struct JpegProbe {
  int sofMarker = -1;    // 0xC0 baseline, 0xC1 extended sequential, 0xC2 progressive
  QList<int> components; // per-component sampling byte (H<<4 | V)
};

JpegProbe probeJpeg(const QString &path) {
  JpegProbe info;
  const QByteArray d = readFileBytes(path);
  if (d.size() < 4 || static_cast<quint8>(d[0]) != 0xFF || static_cast<quint8>(d[1]) != 0xD8)
    return info;
  int i = 2;
  while (i + 3 < d.size()) {
    if (static_cast<quint8>(d[i]) != 0xFF) {
      ++i;
      continue;
    }
    const int marker = static_cast<quint8>(d[i + 1]);
    if (marker == 0xFF) {
      ++i;
      continue;
    }
    if (marker == 0x01 || (marker >= 0xD0 && marker <= 0xD7) || marker == 0xD8) {
      i += 2;
      continue;
    }
    if (marker == 0xD9)
      break;
    const int length = (static_cast<quint8>(d[i + 2]) << 8) | static_cast<quint8>(d[i + 3]);
    if (length < 2 || i + 2 + length > d.size())
      break;
    const bool isSof = (marker >= 0xC0 && marker <= 0xC3) || (marker >= 0xC5 && marker <= 0xC7) ||
                       (marker >= 0xC9 && marker <= 0xCB) || (marker >= 0xCD && marker <= 0xCF);
    if (isSof) {
      info.sofMarker = marker;
      // marker(2) + length(2) + precision(1) + height(2) + width(2) + nComp(1)
      // then per component: id(1) sampling(1) quantTable(1)
      const int nComp = static_cast<quint8>(d[i + 9]);
      for (int c = 0; c < nComp; ++c) {
        const int samplingOffset = i + 11 + c * 3;
        if (samplingOffset < d.size())
          info.components.append(static_cast<quint8>(d[samplingOffset]));
      }
      return info;
    }
    i += 2 + length;
  }
  return info;
}

struct IcoEntry {
  int width = 0;
  int height = 0;
  QByteArray payload;
};

QList<IcoEntry> parseIco(const QString &path) {
  QList<IcoEntry> entries;
  const QByteArray d = readFileBytes(path);
  if (d.size() < 6)
    return entries;
  auto u16 = [&](int off) -> int { return static_cast<quint8>(d[off]) | (static_cast<quint8>(d[off + 1]) << 8); };
  auto u32 = [&](int off) -> quint32 {
    return static_cast<quint32>(static_cast<quint8>(d[off])) |
           (static_cast<quint32>(static_cast<quint8>(d[off + 1])) << 8) |
           (static_cast<quint32>(static_cast<quint8>(d[off + 2])) << 16) |
           (static_cast<quint32>(static_cast<quint8>(d[off + 3])) << 24);
  };
  if (u16(0) != 0 || u16(2) != 1)
    return entries;
  const int count = u16(4);
  for (int i = 0; i < count; ++i) {
    const int base = 6 + 16 * i;
    if (base + 16 > d.size())
      break;
    IcoEntry e;
    e.width = static_cast<quint8>(d[base]) == 0 ? 256 : static_cast<quint8>(d[base]);
    e.height = static_cast<quint8>(d[base + 1]) == 0 ? 256 : static_cast<quint8>(d[base + 1]);
    const quint32 size = u32(base + 8);
    const quint32 offset = u32(base + 12);
    if (static_cast<int>(offset + size) <= d.size())
      e.payload = d.mid(static_cast<int>(offset), static_cast<int>(size));
    entries.append(e);
  }
  return entries;
}

int gifLoopCount(const QString &path) {
  const QByteArray d = readFileBytes(path);
  const int idx = d.indexOf("NETSCAPE2.0");
  if (idx < 0 || idx + 15 > d.size())
    return -1;
  if (static_cast<quint8>(d[idx + 11]) != 0x03 || static_cast<quint8>(d[idx + 12]) != 0x01)
    return -1;
  return static_cast<quint8>(d[idx + 13]) | (static_cast<quint8>(d[idx + 14]) << 8);
}

QImage readIcoFrame(const IcoEntry &entry) { return QImage::fromData(entry.payload, "PNG"); }

} // namespace

class TestImageService : public QObject {
  Q_OBJECT

private slots:
  void initTestCase();

  // Loader
  void availableFormats_containsExportMatrix();
  void loadImage_basic_data();
  void loadImage_basic();
  void loadImage_rejectsNonImage();
  void loadImage_missingFile_failsWithStatus();
  void loadImage_corruptFile_fails();
  void loadImage_rejectsOversizedDeclaredSource();

  // Animation
  void loadImage_animatedGif();
  void loadImage_animatedWebp();
  void loadImage_alphaPixelDetection();
  void loadImage_failedReloadKeepsPreviousState();
  void loadImage_animFrameBudgetTruncates();

  // Preview pipeline
  void preview_crop();
  void preview_transformRotateFlip();
  void preview_colorAdjust();
  void preview_filters_data();
  void preview_filters();
  void preview_roundedCorners();
  void preview_rotateScaleKeepsCanvas();
  void preview_cropRotationStraightens();
  void cropAngle_anglesAspectsAndAllExportPaths();
  void preview_cornerFollowRotation();
  void rotateAlgo_antiAliasingAlgorithms();
  void preview_strokeState();
  void preview_invalidOptionsDoNotCrash();
  void preview_blurSlidingWindowMatchesReference();

  // Matting (regression: original alpha must survive)
  void matting_keepsTransparentPixelsTransparent();
  void matting_keepStrokeRestoresOriginalAlpha();
  void matting_keepStrokeNeverTouchesTransparentPixels();
  void matting_regionBoxRemovesOutsideOnly();
  void matting_exportKeepsAlpha();
  void matting_strokeProcessesFullResolutionBBox();
  void matting_pptMultiSeedHandlesGradientAndTransparentMargin();
  void matting_spatialFeatherSoftensCrispEdge();
  void matting_smartBrushFollowsMultiColorStrokeAndStopsAtEdge();
  void matting_manualBrushDoesNotExpand();
  void matting_fineZoomedBrushNotOverClamped();

  // Color picker + preview provider
  void pickColor_bounds();
  void previewProvider_requestImage();

  // Export: still images
  void export_png_data();
  void export_png();
  void export_jpg_baseline();
  void export_jpg_progressiveWith444_keepsProgressive();
  void export_formats_data();
  void export_formats();
  void export_tgaDefaultRle();
  void export_webp();
  void export_avif();

  // Export: animated / frames
  void export_animated_data();
  void export_animated();
  void export_selectedFrameStatic();
  void export_gifPaletteParametersHaveEffect();

  // Export: ICO
  void export_ico_multiSize();
  void export_ico_defaultSizes();
  void export_ico_filtersInvalidSizes();
  void export_ico_roundTripsThroughLoader();

  // Export: scaling and pipeline order
  void export_scaleAlgorithms_data();
  void export_scaleAlgorithms();
  void export_pipelineOrder();

  // Export: alpha handling
  void export_alphaFlatten();
  void export_transparencyRetention();

  // Export: failures
  void export_failures();
  void export_atomicTempWriteLeavesNoPartials();
  void export_preservesTargetOnFailure();
  void export_rejectsAbsurdTargetDimensions();
  void export_batchExternalInputAndScaleModes();
};

void TestImageService::initTestCase() {
  QVERIFY2(QDir(FFChanTest::fixturesDir()).exists(),
           qPrintable(QStringLiteral("fixtures dir missing: %1").arg(FFChanTest::fixturesDir())));
  const QStringList needed = {"sample_image.png",       "sample_image.jpg",       "sample_image.webp",
                              "sample_image_alpha.png", "sample_image_large.png", "sample_anim.gif",
                              "sample_anim.webp",       "sample_h264.mp4"};
  for (const QString &name : needed) {
    if (!FFChanTest::requireFixture(name))
      QSKIP(qPrintable(QStringLiteral("缺少 fixture: %1").arg(name)));
  }
  // Fail fast with a readable message if FFmpeg is unusable at all.
  if (!ffmpegHasEncoder(QStringLiteral("png")))
    QSKIP("环境中的 FFmpeg 不可用，无法验证导出矩阵");
}

void TestImageService::availableFormats_containsExportMatrix() {
  ImageService svc;
  const QStringList formats = svc.availableFormats();
  for (const QString &expected : QStringList{"png", "webp", "jpg", "avif", "gif", "bmp", "ico", "tiff", "tga", "ppm",
                                             "jp2", "qoi", "exr", "hdr"}) {
    QVERIFY2(formats.contains(expected), qPrintable(QStringLiteral("availableFormats() 缺少 %1").arg(expected)));
  }
}

void TestImageService::loadImage_basic_data() {
  QTest::addColumn<QString>("file");
  QTest::addColumn<QSize>("size");
  QTest::addColumn<QSize>("previewSize");
  QTest::newRow("png") << fixture("sample_image.png") << QSize(640, 480) << QSize(640, 480);
  QTest::newRow("jpg") << fixture("sample_image.jpg") << QSize(640, 480) << QSize(640, 480);
  QTest::newRow("webp") << fixture("sample_image.webp") << QSize(640, 480) << QSize(640, 480);
  QTest::newRow("alpha-png") << fixture("sample_image_alpha.png") << QSize(128, 96) << QSize(128, 96);
  QTest::newRow("large-png") << fixture("sample_image_large.png") << QSize(1920, 1080) << QSize(640, 360);
}

void TestImageService::loadImage_basic() {
  QFETCH(QString, file);
  QFETCH(QSize, size);
  QFETCH(QSize, previewSize);

  ImageService svc;
  QSignalSpy sourceSpy(&svc, &ImageService::sourceChanged);
  QSignalSpy statusSpy(&svc, &ImageService::statusChanged);
  QSignalSpy previewSpy(&svc, &ImageService::previewChanged);

  QVERIFY2(svc.loadImage(file), qPrintable(QStringLiteral("loadImage 失败: %1").arg(file)));
  QCOMPARE(svc.sourcePath(), file);
  QCOMPARE(svc.sourceWidth(), size.width());
  QCOMPARE(svc.sourceHeight(), size.height());
  QCOMPARE(svc.frameCount(), 1);
  QVERIFY(!svc.isAnimated());
  QCOMPARE(svc.currentFrame(), 0);
  QVERIFY(!svc.animPlaying());
  QVERIFY(svc.lastSuccess());
  QVERIFY(svc.lastMessage().isEmpty());
  QCOMPARE(svc.currentPreview(true).size(), previewSize);
  QCOMPARE(svc.currentPreview(false).size(), previewSize);
  QVERIFY(sourceSpy.count() >= 1);
  QVERIFY(statusSpy.count() >= 1);
  QVERIFY(previewSpy.count() >= 1);

  // The provider is what QML actually shows; keep it working for both ids.
  ImagePreviewProvider provider(&svc);
  QSize reported;
  QVERIFY(!provider.requestImage(QStringLiteral("preview"), &reported, QSize()).isNull());
  QCOMPARE(reported, previewSize);
}

void TestImageService::loadImage_rejectsNonImage() {
  ImageService svc;
  QVERIFY(!svc.loadImage(fixture("sample_h264.mp4")));
  QVERIFY(!svc.lastSuccess());
  QVERIFY(!svc.lastMessage().isEmpty());
  QVERIFY(!svc.loadImage(fixture("sample.md")));
  QVERIFY(!svc.lastSuccess());
}

void TestImageService::loadImage_missingFile_failsWithStatus() {
  ImageService svc;
  const QString missing = QDir::temp().filePath(QStringLiteral("ffchan_definitely_missing.png"));
  QVERIFY(!svc.loadImage(missing));
  // Contract: a failed load must be observable through lastSuccess/lastMessage,
  // exactly like the other load failure paths do.
  QVERIFY2(!svc.lastSuccess(), "loadImage(不存在的路径) 返回 false 但 lastSuccess 仍为 true");
  QVERIFY2(!svc.lastMessage().isEmpty(), "loadImage(不存在的路径) 没有给出错误信息");
}

void TestImageService::loadImage_corruptFile_fails() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString bad = dir.filePath(QStringLiteral("corrupt.png"));
  QFile f(bad);
  QVERIFY(f.open(QIODevice::WriteOnly));
  f.write(QByteArrayLiteral("this is definitely not a png file"));
  f.close();

  ImageService svc;
  QVERIFY(!svc.loadImage(bad));
  QVERIFY(!svc.lastSuccess());
  QVERIFY(!svc.lastMessage().isEmpty());
  QVERIFY(svc.currentPreview(false).isNull());
}

void TestImageService::loadImage_animatedGif() {
  ImageService svc;
  QSignalSpy frameSpy(&svc, &ImageService::currentFrameChanged);
  QVERIFY(svc.loadImage(fixture("sample_anim.gif")));
  QVERIFY(svc.isAnimated());
  QCOMPARE(svc.frameCount(), 10);
  QVERIFY(svc.animPlaying());
  QCOMPARE(svc.sourceWidth(), 160);
  QCOMPARE(svc.sourceHeight(), 120);
  QTRY_VERIFY_WITH_TIMEOUT(svc.currentFrame() != 0, 3000);
  QVERIFY(frameSpy.count() >= 1);

  svc.setAnimPlaying(false);
  QVERIFY(!svc.animPlaying());
  const int frozen = svc.currentFrame();
  QTest::qWait(240);
  QCOMPARE(svc.currentFrame(), frozen);

  svc.setCurrentFrame(-5);
  QCOMPARE(svc.currentFrame(), 0);
  svc.setCurrentFrame(9999);
  QCOMPARE(svc.currentFrame(), svc.frameCount() - 1);

  svc.setAnimPlaying(true);
  QVERIFY(svc.animPlaying());
  QTRY_VERIFY_WITH_TIMEOUT(svc.currentFrame() != svc.frameCount() - 1, 3000);
  svc.setAnimPlaying(false);
}

void TestImageService::loadImage_animatedWebp() {
  ImageService svc;
  QVERIFY(svc.loadImage(fixture("sample_anim.webp")));
  if (!svc.isAnimated())
    QSKIP("此环境的 Qt WebP 解码器不支持动图（imageCount<=1），无法验证多帧路径");
  QCOMPARE(svc.frameCount(), 10);
  QCOMPARE(svc.sourceWidth(), 160);
  QCOMPARE(svc.sourceHeight(), 120);
  QTRY_VERIFY_WITH_TIMEOUT(svc.currentFrame() != 0, 3000);
  svc.setAnimPlaying(false);
}

void TestImageService::loadImage_failedReloadKeepsPreviousState() {
  ImageService svc;
  QVERIFY(svc.loadImage(fixture("sample_anim.gif")));
  QVERIFY(svc.animPlaying());
  const QString oldSource = svc.sourcePath();
  const int oldFrames = svc.frameCount();
  const int oldWidth = svc.sourceWidth();
  const int oldHeight = svc.sourceHeight();
  const QImage oldPreview = svc.currentPreview(false);
  QVERIFY(!oldPreview.isNull());

  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString bad = dir.filePath(QStringLiteral("corrupt.png"));
  QFile f(bad);
  QVERIFY(f.open(QIODevice::WriteOnly));
  f.write(QByteArrayLiteral("garbage"));
  f.close();

  QVERIFY(!svc.loadImage(bad));
  QVERIFY(!svc.lastSuccess());
  QVERIFY(!svc.lastMessage().isEmpty());
  // A failed load is atomic: the previously loaded image (including its
  // animation) stays fully intact so QML state can never become inconsistent.
  QCOMPARE(svc.sourcePath(), oldSource);
  QCOMPARE(svc.frameCount(), oldFrames);
  QVERIFY(svc.isAnimated());
  QVERIFY2(svc.animPlaying(), "失败的重新加载不得停掉仍然有效的旧动图");
  QCOMPARE(svc.sourceWidth(), oldWidth);
  QCOMPARE(svc.sourceHeight(), oldHeight);
  QVERIFY(!svc.currentPreview(false).isNull());
  QCOMPARE(svc.currentPreview(false).size(), oldPreview.size());
}

void TestImageService::preview_crop() {
  ImageService svc;
  QVERIFY(svc.loadImage(fixture("sample_image.png")));
  const QImage base = svc.currentPreview(true);
  QCOMPARE(base.size(), QSize(640, 480));
  const int revision = svc.previewRevision();

  QVariantMap opts;
  opts["cropEnabled"] = true;
  opts["cropX"] = 0.25;
  opts["cropY"] = 0.25;
  opts["cropW"] = 0.5;
  opts["cropH"] = 0.5;
  // Preview-time width/height must be ignored (only export applies resize).
  opts["width"] = 100;
  opts["height"] = 100;
  svc.updatePreview(opts);
  const QImage cropped = svc.currentPreview(false);
  QCOMPARE(cropped.size(), QSize(320, 240));
  QVERIFY(svc.previewRevision() > revision);
  QCOMPARE(cropped.pixel(0, 0), base.pixel(160, 120));

  // While the crop overlay is being dragged the preview shows the full image.
  opts["editingCropOverlay"] = true;
  svc.updatePreview(opts);
  QCOMPARE(svc.currentPreview(false).size(), QSize(640, 480));

  // Out-of-range crop rectangles are clamped instead of crashing.
  QVariantMap wild;
  wild["cropEnabled"] = true;
  wild["cropX"] = 5.0;
  wild["cropY"] = -3.0;
  wild["cropW"] = 9.0;
  wild["cropH"] = 9.0;
  svc.updatePreview(wild);
  const QImage clamped = svc.currentPreview(false);
  QVERIFY(clamped.width() >= 1);
  QVERIFY(clamped.height() >= 1);
  QVERIFY(clamped.width() <= 640);
  QVERIFY(clamped.height() <= 480);
}

void TestImageService::preview_transformRotateFlip() {
  ImageService svc;
  QVERIFY(svc.loadImage(fixture("sample_image.png")));
  const QImage base = svc.currentPreview(true);

  svc.updatePreview(QVariantMap{{"rotateDeg", 90.0}});
  QCOMPARE(svc.currentPreview(false).size(), QSize(480, 640));

  // Default (rotateScale=false, rotateCropOverflow=true): rotate at 1:1 scale
  // keeping original canvas size and cropping overflowing corners.
  svc.updatePreview(QVariantMap{{"rotateDeg", 45.0}});
  QCOMPARE(svc.currentPreview(false).size(), base.size());

  // rotateScale=false + rotateCropOverflow=false: keep 1:1 scale and expand
  // the canvas to hold the entire rotated picture.
  svc.updatePreview(QVariantMap{{"rotateDeg", 45.0}, {"rotateCropOverflow", false}});
  const QImage expanded45 = svc.currentPreview(false);
  QVERIFY(expanded45.width() > 640);
  QVERIFY(expanded45.height() > 480);

  // Switch ON (rotateScale=true): keeps canvas size and shrinks the rotated
  // picture so nothing is cropped.
  svc.updatePreview(QVariantMap{{"rotateDeg", 45.0}, {"rotateScale", true}});
  const QImage rotated45 = svc.currentPreview(false);
  QCOMPARE(rotated45.size(), base.size());

  svc.updatePreview(QVariantMap{{"flipH", true}});
  const QImage flipH = svc.currentPreview(false);
  QCOMPARE(flipH.size(), base.size());
  QCOMPARE(flipH.pixel(0, 0), base.pixel(base.width() - 1, 0));
  QCOMPARE(flipH.pixel(flipH.width() - 1, flipH.height() - 1), base.pixel(0, base.height() - 1));

  svc.updatePreview(QVariantMap{{"flipV", true}});
  const QImage flipV = svc.currentPreview(false);
  QCOMPARE(flipV.pixel(0, 0), base.pixel(0, base.height() - 1));

  svc.updatePreview(QVariantMap{{"flipH", true}, {"flipV", true}});
  const QImage flipBoth = svc.currentPreview(false);
  QCOMPARE(flipBoth.pixel(0, 0), base.pixel(base.width() - 1, base.height() - 1));

  // Rotation preserves the pivot: a 90 degree turn of a wide image is the
  // mirrored transpose of the source.
  svc.updatePreview(QVariantMap{{"rotateDeg", 90.0}});
  const QImage rot90 = svc.currentPreview(false);
  QCOMPARE(rot90.pixel(rot90.width() - 1, 0), base.pixel(0, 0));
  QCOMPARE(rot90.pixel(0, rot90.height() - 1), base.pixel(base.width() - 1, 0));
}

void TestImageService::preview_colorAdjust() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString coloredPath = dir.filePath(QStringLiteral("colored.png"));
  QVERIFY(writeImageFile(coloredPath, makeSolid(QSize(16, 16), QColor(200, 100, 50, 255))));

  ImageService svc;
  QVERIFY(svc.loadImage(coloredPath));

  svc.updatePreview(QVariantMap{{"brightness", 50}});
  QImage bright = svc.currentPreview(false);
  QVERIFY2(qRed(bright.pixel(4, 4)) > 220, "brightness=+50 没有提亮像素");
  QCOMPARE(qAlpha(bright.pixel(4, 4)), 255);

  svc.updatePreview(QVariantMap{{"brightness", -100}});
  QImage dark = svc.currentPreview(false);
  QCOMPARE(qRed(dark.pixel(4, 4)), 0);
  QCOMPARE(qGreen(dark.pixel(4, 4)), 0);

  svc.updatePreview(QVariantMap{{"contrast", 100}});
  QImage contrast = svc.currentPreview(false);
  // (200-128)*2+128 = 272 -> clamped 255; (100-128)*2+128 = 72
  QCOMPARE(qRed(contrast.pixel(4, 4)), 255);
  QVERIFY(qAbs(qGreen(contrast.pixel(4, 4)) - 72) <= 2);

  svc.updatePreview(QVariantMap{{"saturation", -100}});
  QImage gray = svc.currentPreview(false);
  QCOMPARE(qRed(gray.pixel(4, 4)), qGreen(gray.pixel(4, 4)));
  QCOMPARE(qGreen(gray.pixel(4, 4)), qBlue(gray.pixel(4, 4)));
  QVERIFY(qAbs(qRed(gray.pixel(4, 4)) - 124) <= 2);

  // Alpha must never be touched by the colour pipeline.
  const QString translucentPath = dir.filePath(QStringLiteral("translucent.png"));
  QVERIFY(writeImageFile(translucentPath, makeSolid(QSize(8, 8), QColor(200, 100, 50, 128))));
  ImageService svcAlpha;
  QVERIFY(svcAlpha.loadImage(translucentPath));
  svcAlpha.updatePreview(QVariantMap{{"brightness", 50}, {"saturation", 40}});
  QCOMPARE(qAlpha(svcAlpha.currentPreview(false).pixel(2, 2)), 128);

  // Hue shift: pure red rotated by 120 degrees lands on green.
  const QString redPath = dir.filePath(QStringLiteral("red.png"));
  QVERIFY(writeImageFile(redPath, makeSolid(QSize(8, 8), QColor(255, 0, 0, 255))));
  ImageService svcHue;
  QVERIFY(svcHue.loadImage(redPath));
  svcHue.updatePreview(QVariantMap{{"hueShift", 120}});
  const QColor shifted = svcHue.currentPreview(false).pixelColor(2, 2);
  QVERIFY2(shifted.green() > shifted.red() && shifted.green() > shifted.blue(),
           qPrintable(QStringLiteral("hueShift=120 结果不是绿色系: %1,%2,%3")
                          .arg(shifted.red())
                          .arg(shifted.green())
                          .arg(shifted.blue())));
}

void TestImageService::preview_filters_data() {
  QTest::addColumn<QString>("preset");
  QTest::newRow("grayscale") << "grayscale";
  QTest::newRow("sepia") << "sepia";
  QTest::newRow("invert") << "invert";
  QTest::newRow("cool") << "cool";
  QTest::newRow("warm") << "warm";
  QTest::newRow("vintage") << "vintage";
  QTest::newRow("cyber") << "cyber";
}

void TestImageService::preview_filters() {
  QFETCH(QString, preset);
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString path = dir.filePath(QStringLiteral("filter.png"));
  QVERIFY(writeImageFile(path, makeSolid(QSize(16, 16), QColor(200, 100, 50, 255))));
  ImageService svc;
  QVERIFY(svc.loadImage(path));
  const QImage before = svc.currentPreview(false);

  svc.updatePreview(QVariantMap{{"filterPreset", preset}});
  const QImage after = svc.currentPreview(false);
  QCOMPARE(after.size(), before.size());
  QCOMPARE(qAlpha(after.pixel(4, 4)), 255);

  if (preset == "grayscale") {
    QCOMPARE(qRed(after.pixel(4, 4)), qGreen(after.pixel(4, 4)));
    QCOMPARE(qGreen(after.pixel(4, 4)), qBlue(after.pixel(4, 4)));
    QVERIFY(qAbs(qRed(after.pixel(4, 4)) - 124) <= 2);
  } else if (preset == "invert") {
    QVERIFY(qAbs(qRed(after.pixel(4, 4)) - 55) <= 1);
    QVERIFY(qAbs(qGreen(after.pixel(4, 4)) - 155) <= 1);
    QVERIFY(qAbs(qBlue(after.pixel(4, 4)) - 205) <= 1);
  } else if (preset == "sepia") {
    QVERIFY(qAbs(qRed(after.pixel(4, 4)) - 165) <= 2);
    QVERIFY(qAbs(qGreen(after.pixel(4, 4)) - 147) <= 2);
    QVERIFY(qAbs(qBlue(after.pixel(4, 4)) - 114) <= 2);
  } else {
    QVERIFY2(after.pixel(4, 4) != before.pixel(4, 4),
             qPrintable(QStringLiteral("滤镜 %1 没有产生任何像素变化").arg(preset)));
  }
}

void TestImageService::preview_roundedCorners() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString path = dir.filePath(QStringLiteral("rounded.png"));
  QVERIFY(writeImageFile(path, makeSolid(QSize(64, 64), QColor(255, 255, 255, 255))));
  ImageService svc;
  QVERIFY(svc.loadImage(path));
  svc.updatePreview(QVariantMap{{"cornerRadius", 50}});
  const QImage rounded = svc.currentPreview(false);
  QCOMPARE(rounded.size(), QSize(64, 64));
  QCOMPARE(qAlpha(rounded.pixel(0, 0)), 0);
  QCOMPARE(qAlpha(rounded.pixel(63, 0)), 0);
  QCOMPARE(qAlpha(rounded.pixel(32, 32)), 255);
}

void TestImageService::preview_rotateScaleKeepsCanvas() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString path = dir.filePath(QStringLiteral("tilt.png"));
  QVERIFY(writeImageFile(path, makeSolid(QSize(400, 300), QColor(30, 120, 200, 255))));
  ImageService svc;
  QVERIFY(svc.loadImage(path));
  QVERIFY(!svc.sourceHasAlphaPixels());

  const auto transparentCount = [](const QImage &img) {
    int count = 0;
    for (int y = 0; y < img.height(); ++y) {
      for (int x = 0; x < img.width(); ++x) {
        if (qAlpha(img.pixel(x, y)) == 0)
          ++count;
      }
    }
    return count;
  };

  // Mode 1 (default: rotateScale=false, rotateCropOverflow=true): keeps canvas
  // size and rotates at 1:1 scale, cropping parts outside the original bounds.
  svc.updatePreview(QVariantMap{{"rotateDeg", 30.0}});
  const QImage cropped = svc.currentPreview(false);
  QCOMPARE(cropped.size(), QSize(400, 300));
  QCOMPARE(qAlpha(cropped.pixel(0, 0)), 0);
  QCOMPARE(qAlpha(cropped.pixel(200, 0)), 255); // unscaled rotated edge still hits y=0

  // Mode 2 (rotateScale=false, rotateCropOverflow=false): keeps 1:1 scale and
  // grows the canvas so the whole rotated picture stays uncropped.
  svc.updatePreview(QVariantMap{{"rotateDeg", 30.0}, {"rotateCropOverflow", false}});
  const QImage plain = svc.currentPreview(false);
  QVERIFY(plain.width() > 400 && plain.height() > 300);
  QCOMPARE(qAlpha(plain.pixel(0, 0)), 0);
  const int plainTotal = plain.width() * plain.height();
  QVERIFY2(transparentCount(plain) > plainTotal / 4, "a plain tilt must expose empty corners");

  // Mode 3 (rotateScale=true): keeps canvas size and shrinks the picture so it
  // fits completely inside - whole image visible, centered.
  svc.updatePreview(QVariantMap{{"rotateDeg", 30.0}, {"rotateScale", true}});
  const QImage fitted = svc.currentPreview(false);
  QCOMPARE(fitted.size(), QSize(400, 300));
  QCOMPARE(qAlpha(fitted.pixel(0, 0)), 0);       // empty canvas corner
  QCOMPARE(qAlpha(fitted.pixel(200, 0)), 0);     // shrunk picture leaves top edge margin clear
  QCOMPARE(qAlpha(fitted.pixel(399, 299)), 0);   // empty canvas corner
  QCOMPARE(qAlpha(fitted.pixel(200, 150)), 255); // picture still centered
  // The shrunk picture keeps every original pixel's information: its opaque area
  // covers the rotated 400x300 rectangle, i.e. roughly 2 * (400*300)/(cos+sin)^2.
  const int opaque = fitted.width() * fitted.height() - transparentCount(fitted);
  QVERIFY2(opaque > 45000, "the fitted picture shrank out of existence");

  // Quarter turns need no fitting/cropping and simply swap the canvas dimensions.
  svc.updatePreview(QVariantMap{{"rotateDeg", 90.0}});
  QCOMPARE(svc.currentPreview(false).size(), QSize(300, 400));
  svc.updatePreview(QVariantMap{{"rotateDeg", 90.0}, {"rotateCropOverflow", false}});
  QCOMPARE(svc.currentPreview(false).size(), QSize(300, 400));
  svc.updatePreview(QVariantMap{{"rotateDeg", 90.0}, {"rotateScale", true}});
  QCOMPARE(svc.currentPreview(false).size(), QSize(300, 400));
}

void TestImageService::preview_cropRotationStraightens() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  // White 200x200 with a green marker at (100, 60): rotating the picture by 90
  // degrees under the crop frame must move that marker to the frame's left edge.
  QImage src(200, 200, QImage::Format_ARGB32);
  src.fill(Qt::white);
  {
    QPainter p(&src);
    p.fillRect(QRect(97, 57, 6, 6), QColor(0, 255, 0));
  }
  const QString path = dir.filePath(QStringLiteral("straighten.png"));
  QVERIFY(writeImageFile(path, src));
  ImageService svc;
  QVERIFY(svc.loadImage(path));

  QVariantMap opts;
  opts["cropEnabled"] = true;
  opts["cropX"] = 0.30; // 60 px
  opts["cropY"] = 0.40; // 80 px
  opts["cropW"] = 0.40; // 80 px
  opts["cropH"] = 0.20; // 40 px
  svc.updatePreview(opts);
  const QImage plain = svc.currentPreview(false);
  QCOMPARE(plain.size(), QSize(80, 40));
  QCOMPARE(plain.pixelColor(40, 20), QColor(255, 255, 255));

  opts["cropAngle"] = 90.0;
  svc.updatePreview(opts);
  const QImage turned = svc.currentPreview(false);
  QCOMPARE(turned.size(), QSize(80, 40));
  // Marker maps to (0, 20) after the 90 degree turn about the crop centre.
  QCOMPARE(turned.pixelColor(1, 20), QColor(0, 255, 0));
  // The frame centre still samples the crop centre (white), i.e. nothing shifted.
  QCOMPARE(turned.pixelColor(40, 20), QColor(255, 255, 255));

  opts["cropAngle"] = 0.0;
  svc.updatePreview(opts);
  QCOMPARE(svc.currentPreview(false).size(), QSize(80, 40));
}

void TestImageService::cropAngle_anglesAspectsAndAllExportPaths() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());

  auto makeQuadrantImage = [](const QSize &sz) {
    QImage img(sz, QImage::Format_ARGB32);
    const int hw = sz.width() / 2;
    const int hh = sz.height() / 2;
    for (int y = 0; y < sz.height(); ++y) {
      for (int x = 0; x < sz.width(); ++x) {
        QColor c;
        if (x < hw && y < hh)
          c = QColor(220, 40, 40, 255); // TL: red
        else if (x >= hw && y < hh)
          c = QColor(40, 200, 40, 255); // TR: green
        else if (x < hw && y >= hh)
          c = QColor(40, 80, 220, 255); // BL: blue
        else
          c = QColor(230, 210, 40, 255); // BR: yellow
        img.setPixelColor(x, y, c);
      }
    }
    return img;
  };

  struct AspectCase {
    const char *name;
    QSize size;
  };
  const QList<AspectCase> aspects = {
      {"portrait", QSize(120, 360)},
      {"square", QSize(240, 240)},
      {"ultrawide", QSize(480, 80)},
  };
  const QList<double> angles = {15.0, 45.0, 90.0, -90.0, 180.0};

  for (const AspectCase &ac : aspects) {
    const QString srcPath = dir.filePath(QStringLiteral("%1.png").arg(QString::fromLatin1(ac.name)));
    QVERIFY(writeImageFile(srcPath, makeQuadrantImage(ac.size)));

    ImageService svc;
    QVERIFY(svc.loadImage(srcPath));

    QVariantMap baseOpts;
    baseOpts[QStringLiteral("cropEnabled")] = true;
    baseOpts[QStringLiteral("cropX")] = 0.25;
    baseOpts[QStringLiteral("cropY")] = 0.25;
    baseOpts[QStringLiteral("cropW")] = 0.50;
    baseOpts[QStringLiteral("cropH")] = 0.50;
    baseOpts[QStringLiteral("cropAngle")] = 0.0;
    svc.updatePreview(baseOpts);
    const QImage unrotated = svc.currentPreview(false);

    for (double angle : angles) {
      QVariantMap opts = baseOpts;
      opts[QStringLiteral("cropAngle")] = angle;
      // Even if UI left editingCropOverlay=true when user hit Export, export must
      // still apply crop + cropAngle.
      opts[QStringLiteral("editingCropOverlay")] = true;
      const QString outPng =
          dir.filePath(QStringLiteral("%1_%2.png").arg(QString::fromLatin1(ac.name)).arg(static_cast<int>(angle)));
      opts[QStringLiteral("outputPath")] = outPng;
      opts[QStringLiteral("format")] = QStringLiteral("png");
      QVERIFY2(svc.exportImage(opts), qPrintable(svc.lastMessage()));

      const QImage exported(outPng);
      QVERIFY(!exported.isNull());
      QCOMPARE(exported.size(), QSize(ac.size.width() / 2, ac.size.height() / 2));

      opts[QStringLiteral("editingCropOverlay")] = false;
      svc.updatePreview(opts);
      const QImage preview = svc.currentPreview(false);
      QCOMPARE(preview.size(), exported.size());
      // Preview and lossless PNG export must be pixel-identical for <=640px sources.
      QCOMPARE(preview.convertToFormat(QImage::Format_ARGB32), exported.convertToFormat(QImage::Format_ARGB32));
      // Every tested non-zero angle must visually differ from 0-degree crop.
      QVERIFY2(exported != unrotated,
               qPrintable(QStringLiteral("%1 cropAngle=%2 did not change pixels")
                              .arg(QString::fromLatin1(ac.name))
                              .arg(angle)));

      // External-path simulation: exportImageWithSnapshot with inputPath != sourcePath.
      ImageService freshSvc;
      const QString extPng =
          dir.filePath(QStringLiteral("%1_%2_ext.png").arg(QString::fromLatin1(ac.name)).arg(static_cast<int>(angle)));
      QVariantMap extOpts = opts;
      extOpts[QStringLiteral("inputPath")] = srcPath;
      extOpts[QStringLiteral("outputPath")] = extPng;
      QVERIFY2(freshSvc.exportImage(extOpts), qPrintable(freshSvc.lastMessage()));
      QCOMPARE(QImage(extPng).convertToFormat(QImage::Format_ARGB32), exported.convertToFormat(QImage::Format_ARGB32));
    }
  }

  // Verify ICO and FFmpeg-encoded outputs carry cropAngle too.
  const QString sqPath = dir.filePath(QStringLiteral("square.png"));
  ImageService svcExport;
  QVERIFY(svcExport.loadImage(sqPath));
  QVariantMap icoOpts;
  icoOpts[QStringLiteral("cropEnabled")] = true;
  icoOpts[QStringLiteral("cropX")] = 0.25;
  icoOpts[QStringLiteral("cropY")] = 0.25;
  icoOpts[QStringLiteral("cropW")] = 0.50;
  icoOpts[QStringLiteral("cropH")] = 0.50;
  icoOpts[QStringLiteral("cropAngle")] = 90.0;
  icoOpts[QStringLiteral("format")] = QStringLiteral("ico");
  icoOpts[QStringLiteral("icoSizes")] = QVariantList{64};
  const QString icoOut = dir.filePath(QStringLiteral("crop90.ico"));
  icoOpts[QStringLiteral("outputPath")] = icoOut;
  QVERIFY2(svcExport.exportImage(icoOpts), qPrintable(svcExport.lastMessage()));
  const QList<IcoEntry> icoFrames = parseIco(icoOut);
  QCOMPARE(icoFrames.size(), 1);
  const QImage icoImg = QImage::fromData(icoFrames.first().payload, "PNG");
  QVERIFY(!icoImg.isNull());
  // At +90deg, TR (green) rotates to TL of the cropped output.
  QVERIFY(icoImg.pixelColor(10, 10).green() > 150);

  if (ffmpegHasEncoder(QStringLiteral("tiff"))) {
    QVariantMap tiffOpts = icoOpts;
    tiffOpts[QStringLiteral("format")] = QStringLiteral("tiff");
    const QString tiffOut = dir.filePath(QStringLiteral("crop90.tiff"));
    tiffOpts[QStringLiteral("outputPath")] = tiffOut;
    QVERIFY2(svcExport.exportImage(tiffOpts), qPrintable(svcExport.lastMessage()));
    const QImage tiffImg(tiffOut);
    QVERIFY(!tiffImg.isNull());
    QVERIFY(tiffImg.pixelColor(10, 10).green() > 150);
  }

  // Animated GIF frames must also carry cropAngle.
  ImageService animSvc;
  QVERIFY(animSvc.loadImage(fixture(QStringLiteral("sample_anim.gif"))));
  QVariantMap animOpts;
  animOpts[QStringLiteral("cropEnabled")] = true;
  animOpts[QStringLiteral("cropX")] = 0.1;
  animOpts[QStringLiteral("cropY")] = 0.1;
  animOpts[QStringLiteral("cropW")] = 0.8;
  animOpts[QStringLiteral("cropH")] = 0.8;
  animOpts[QStringLiteral("cropAngle")] = 45.0;
  animOpts[QStringLiteral("exportAnimated")] = true;
  animOpts[QStringLiteral("format")] = QStringLiteral("gif");
  const QString animOut = dir.filePath(QStringLiteral("crop45_anim.gif"));
  animOpts[QStringLiteral("outputPath")] = animOut;
  QVERIFY2(animSvc.exportImage(animOpts), qPrintable(animSvc.lastMessage()));
  QImageReader animReader(animOut);
  QVERIFY(animReader.imageCount() > 1);
}

void TestImageService::preview_cornerFollowRotation() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString path = dir.filePath(QStringLiteral("corner-rotate.png"));
  QVERIFY(writeImageFile(path, makeSolid(QSize(400, 400), QColor(255, 255, 255, 255))));
  ImageService svc;
  QVERIFY(svc.loadImage(path));

  const auto opaqueSpan = [](const QImage &img) {
    int minX = img.width();
    int maxX = -1;
    for (int y = 0; y < img.height(); ++y) {
      for (int x = 0; x < img.width(); ++x) {
        if (qAlpha(img.pixel(x, y)) > 8) {
          minX = qMin(minX, x);
          maxX = qMax(maxX, x);
        }
      }
    }
    return maxX >= minX ? maxX - minX + 1 : 0;
  };

  // Rounding first then rotating keeps the rounded shape at the rotated corners,
  // so the rotated tips are cut off and the opaque span stays below the canvas.
  svc.updatePreview(QVariantMap{{"cornerRadius", 20}, {"rotateDeg", 45.0}, {"rotateScale", true}});
  const QImage follow = svc.currentPreview(false);
  // Rounding the final canvas instead leaves the rotated tips sharp.
  svc.updatePreview(
      QVariantMap{{"cornerRadius", 20}, {"rotateDeg", 45.0}, {"rotateScale", true}, {"cornerFollowRotation", false}});
  const QImage cut = svc.currentPreview(false);
  QCOMPARE(follow.size(), cut.size());
  const int followSpan = opaqueSpan(follow);
  const int cutSpan = opaqueSpan(cut);
  QVERIFY2(followSpan < follow.width() * 95 / 100, qPrintable(QStringLiteral("follow span %1 of %2")
                                                                 .arg(followSpan).arg(follow.width())));
  QVERIFY2(cutSpan > cut.width() * 98 / 100,
           qPrintable(QStringLiteral("no-follow span %1 of %2").arg(cutSpan).arg(cut.width())));
  QVERIFY(cutSpan > followSpan + 40);

  // Without rotation both modes are identical.
  svc.updatePreview(QVariantMap{{"cornerRadius", 20}});
  const QImage beforeRotate = svc.currentPreview(false);
  svc.updatePreview(QVariantMap{{"cornerRadius", 20}, {"cornerFollowRotation", false}});
  QCOMPARE(svc.currentPreview(false), beforeRotate);
}

void TestImageService::rotateAlgo_antiAliasingAlgorithms() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString path = dir.filePath(QStringLiteral("aa_src.png"));
  QVERIFY(writeImageFile(path, makeSolid(QSize(100, 100), QColor(240, 80, 40, 255))));

  ImageService svc;
  QVERIFY(svc.loadImage(path));

  auto countPartialAlpha = [](const QImage &img) {
    int partial = 0;
    for (int y = 0; y < img.height(); ++y) {
      const QRgb *line = reinterpret_cast<const QRgb *>(img.constScanLine(y));
      for (int x = 0; x < img.width(); ++x) {
        const int a = qAlpha(line[x]);
        if (a > 0 && a < 255)
          ++partial;
      }
    }
    return partial;
  };

  // Anti-aliased algorithms must produce smooth fractional edge alphas in preview
  // for both whole-image rotation and crop-frame rotation.
  for (const QString &algo : {QStringLiteral("supersample"), QStringLiteral("bicubic"), QStringLiteral("bilinear")}) {
    svc.updatePreview(QVariantMap{
        {QStringLiteral("rotateDeg"), 20.0},
        {QStringLiteral("rotateScale"), false},
        {QStringLiteral("rotateCropOverflow"), false},
        {QStringLiteral("rotateAlgo"), algo},
    });
    const QImage rotOut = svc.currentPreview(false);
    QVERIFY2(countPartialAlpha(rotOut) > 40,
             qPrintable(QStringLiteral("rotateAlgo=%1 produced no AA edge pixels on rotateDeg").arg(algo)));

    svc.updatePreview(QVariantMap{
        {QStringLiteral("cropEnabled"), true},
        {QStringLiteral("cropX"), 0.0},
        {QStringLiteral("cropY"), 0.0},
        {QStringLiteral("cropW"), 1.0},
        {QStringLiteral("cropH"), 1.0},
        {QStringLiteral("cropAngle"), 20.0},
        {QStringLiteral("rotateAlgo"), algo},
    });
    const QImage cropOut = svc.currentPreview(false);
    QVERIFY2(countPartialAlpha(cropOut) > 40,
             qPrintable(QStringLiteral("rotateAlgo=%1 produced no AA edge pixels on cropAngle").arg(algo)));
  }

  // Nearest-neighbor ("neighbor") explicitly disables anti-aliasing.
  svc.updatePreview(QVariantMap{
      {QStringLiteral("rotateDeg"), 20.0},
      {QStringLiteral("rotateScale"), false},
      {QStringLiteral("rotateCropOverflow"), false},
      {QStringLiteral("rotateAlgo"), QStringLiteral("neighbor")},
  });
  QCOMPARE(countPartialAlpha(svc.currentPreview(false)), 0);
}

void TestImageService::loadImage_alphaPixelDetection() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());

  QImage opaque(QSize(8, 8), QImage::Format_ARGB32);
  opaque.fill(QColor(10, 20, 30, 255));
  ImageService svc;
  const QString opaquePath = dir.filePath(QStringLiteral("opaque.png"));
  QVERIFY(writeImageFile(opaquePath, opaque));
  QVERIFY(svc.loadImage(opaquePath));
  // PNG carries an alpha channel, but the picture itself is fully opaque.
  QVERIFY(svc.sourceInfo().value(QStringLiteral("hasAlpha")).toBool());
  QVERIFY(!svc.sourceHasAlphaPixels());

  QImage translucent = opaque;
  translucent.setPixelColor(3, 3, QColor(10, 20, 30, 128));
  const QString translucentPath = dir.filePath(QStringLiteral("translucent.png"));
  QVERIFY(writeImageFile(translucentPath, translucent));
  QVERIFY(svc.loadImage(translucentPath));
  QVERIFY(svc.sourceHasAlphaPixels());

  QImage transparent = opaque;
  transparent.setPixelColor(7, 0, QColor(10, 20, 30, 0));
  const QString transparentPath = dir.filePath(QStringLiteral("transparent.png"));
  QVERIFY(writeImageFile(transparentPath, transparent));
  QVERIFY(svc.loadImage(transparentPath));
  QVERIFY(svc.sourceHasAlphaPixels());

  svc.clearImage();
  QVERIFY(!svc.sourceHasAlphaPixels());
}

void TestImageService::preview_strokeState() {
  ImageService svc;
  QVERIFY(svc.loadImage(fixture("sample_image.png")));
  QSignalSpy strokesSpy(&svc, &ImageService::strokesChanged);

  QCOMPARE(svc.strokeCount(), 0);
  svc.beginStroke(true, 0.5, 0.5, 0.05);
  QCOMPARE(svc.strokeCount(), 1);
  svc.addStrokePoint(0.6, 0.5);
  svc.addStrokePoint(0.7, 0.6);
  QCOMPARE(svc.strokeCount(), 1);
  svc.beginStroke(false, 0.2, 0.2, 0.03);
  QCOMPARE(svc.strokeCount(), 2);
  QVERIFY(strokesSpy.count() >= 2);

  svc.undoStroke();
  QCOMPARE(svc.strokeCount(), 1);
  svc.clearStrokes();
  QCOMPARE(svc.strokeCount(), 0);
  svc.undoStroke();             // must not crash on empty state
  svc.clearStrokes();           // nor on repeated clears
  svc.addStrokePoint(0.1, 0.1); // must not crash without an active stroke
  QCOMPARE(svc.strokeCount(), 0);

  // Out-of-range radius/coordinates are clamped, not fatal.
  svc.beginStroke(true, -5.0, 9.0, 100.0);
  QCOMPARE(svc.strokeCount(), 1);
  svc.updatePreview(QVariantMap{});
  QVERIFY(!svc.currentPreview(false).isNull());
}

void TestImageService::preview_invalidOptionsDoNotCrash() {
  ImageService svc;
  // updatePreview before load is a no-op.
  svc.updatePreview(QVariantMap{{"brightness", 50}});
  QVERIFY(svc.currentPreview(false).isNull());
  QVERIFY(svc.loadImage(fixture("sample_image.png")));

  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  QVariantMap opts;
  opts["brightness"] = 1000;
  opts["contrast"] = -1000;
  opts["saturation"] = 1000;
  opts["hueShift"] = 9999;
  opts["blurRadius"] = 999;
  opts["sharpen"] = 999;
  opts["vignette"] = 999;
  opts["cornerRadius"] = 999;
  opts["rotateDeg"] = 123456.0;
  opts["cropEnabled"] = true;
  opts["cropX"] = -10.0;
  opts["cropW"] = 0.0;
  opts["mattingMode"] = "unknown-mode";
  opts["keyColor"] = QStringLiteral("not-a-color");
  svc.updatePreview(opts);
  const QImage out = svc.currentPreview(false);
  QVERIFY(!out.isNull());
  QVERIFY(out.width() >= 1);
  QVERIFY(out.height() >= 1);
}

void TestImageService::matting_keepsTransparentPixelsTransparent() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString path = dir.filePath(QStringLiteral("matte.png"));
  QVERIFY(writeImageFile(path, makeMattingSource()));

  ImageService svc;
  QVERIFY(svc.loadImage(path));
  const QImage before = svc.currentPreview(true);
  QCOMPARE(before.size(), QSize(64, 64));
  QCOMPARE(qAlpha(before.pixel(1, 1)), 0);

  QVariantMap opts;
  opts["mattingMode"] = "global";
  opts["keyColor"] = QStringLiteral("#0000ff");
  opts["mattingTolerance"] = 100;
  opts["mattingFeather"] = 0;
  svc.updatePreview(opts);

  const QImage after = svc.currentPreview(false);
  QCOMPARE(qAlpha(after.pixel(32, 32)), 0); // key colour removed
  QCOMPARE(qAlpha(after.pixel(1, 1)), 0);   // already transparent stays transparent
  QCOMPARE(opaqueTransparentRegression(before, after), 0);
}

void TestImageService::matting_keepStrokeRestoresOriginalAlpha() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString path = dir.filePath(QStringLiteral("matte.png"));
  QVERIFY(writeImageFile(path, makeMattingSource()));

  ImageService svc;
  QVERIFY(svc.loadImage(path));
  QVariantMap opts;
  opts["mattingMode"] = "global";
  opts["keyColor"] = QStringLiteral("#0000ff");
  opts["mattingTolerance"] = 100;
  opts["mattingFeather"] = 0;
  svc.updatePreview(opts);
  QCOMPARE(qAlpha(svc.currentPreview(false).pixel(32, 32)), 0);

  // Keep brush over the removed foreground restores the ORIGINAL alpha and RGB.
  svc.beginStroke(true, 0.5, 0.5, 0.12);
  svc.updatePreview(opts);
  const QImage restored = svc.currentPreview(false);
  QCOMPARE(qAlpha(restored.pixel(32, 32)), 255);
  QCOMPARE(restored.pixelColor(32, 32), QColor(0, 0, 255, 255));
}

void TestImageService::matting_keepStrokeNeverTouchesTransparentPixels() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());

  // A: fully transparent background, opaque centre.
  const QString opaquePath = dir.filePath(QStringLiteral("matte_opaque.png"));
  QVERIFY(writeImageFile(opaquePath, makeMattingSource(255)));
  ImageService svc;
  QVERIFY(svc.loadImage(opaquePath));
  QVariantMap opts;
  opts["mattingMode"] = "global";
  opts["keyColor"] = QStringLiteral("#0000ff");
  opts["mattingTolerance"] = 100;
  opts["mattingFeather"] = 0;
  svc.updatePreview(opts);

  svc.beginStroke(true, 0.03, 0.03, 0.25); // keep brush over transparent corner
  svc.beginStroke(true, 0.5, 0.5, 0.12);   // and one over the removed centre
  svc.updatePreview(opts);
  const QImage corner = svc.currentPreview(false);
  QCOMPARE(qAlpha(corner.pixel(0, 0)), 0);
  QCOMPARE(qAlpha(corner.pixel(1, 1)), 0);
  QCOMPARE(qAlpha(corner.pixel(32, 32)), 255);
  QCOMPARE(qBlue(corner.pixel(32, 32)), 255);

  // B: half transparent centre (alpha 128) -- keep brush must restore 128, not 255.
  const QString halfPath = dir.filePath(QStringLiteral("matte_half.png"));
  QVERIFY(writeImageFile(halfPath, makeMattingSource(128)));
  ImageService svcHalf;
  QVERIFY(svcHalf.loadImage(halfPath));
  QCOMPARE(qAlpha(svcHalf.currentPreview(true).pixel(32, 32)), 128);
  svcHalf.updatePreview(opts);
  QCOMPARE(qAlpha(svcHalf.currentPreview(false).pixel(32, 32)), 0);
  svcHalf.beginStroke(true, 0.5, 0.5, 0.12);
  svcHalf.updatePreview(opts);
  const QImage restored = svcHalf.currentPreview(false);
  QCOMPARE(qAlpha(restored.pixel(32, 32)), 128);
  QCOMPARE(qBlue(restored.pixel(32, 32)), 255);
  QCOMPARE(qAlpha(restored.pixel(1, 1)), 0);
}

void TestImageService::matting_regionBoxRemovesOutsideOnly() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString path = dir.filePath(QStringLiteral("matte_region.png"));
  QVERIFY(writeImageFile(path, makeMattingSource(255)));
  ImageService svc;
  QVERIFY(svc.loadImage(path));

  QVariantMap opts;
  opts["useRegionBox"] = true;
  opts["regionX"] = 0.25;
  opts["regionY"] = 0.25;
  opts["regionW"] = 0.25;
  opts["regionH"] = 0.25;

  // "Off" must be off: with no matting mode selected the region box and any
  // leftover brush strokes leave the picture completely untouched.
  opts["mattingMode"] = "none";
  svc.updatePreview(opts);
  QImage untouched = svc.currentPreview(false);
  QCOMPARE(qAlpha(untouched.pixel(1, 1)), 0);
  QCOMPARE(qAlpha(untouched.pixel(8, 40)), 0);
  QCOMPARE(qAlpha(untouched.pixel(20, 20)), 255);
  QCOMPARE(qAlpha(untouched.pixel(45, 45)), 255); // outside the box but still opaque
  svc.beginStroke(false, 0.5, 0.5, 0.4);
  svc.updatePreview(opts);
  untouched = svc.currentPreview(false);
  QCOMPARE(qAlpha(untouched.pixel(32, 32)), 255);
  QCOMPARE(qAlpha(untouched.pixel(45, 45)), 255);
  svc.clearStrokes();

  // Selecting a mode brings the box back: outside is removed, inside is kept.
  opts["mattingMode"] = "global";
  opts["keyColor"] = QStringLiteral("#ffffff");
  opts["mattingTolerance"] = 5;
  opts["mattingFeather"] = 0;
  svc.updatePreview(opts);
  const QImage out = svc.currentPreview(false);
  QCOMPARE(qAlpha(out.pixel(1, 1)), 0);
  QCOMPARE(qAlpha(out.pixel(8, 40)), 0);
  QCOMPARE(qAlpha(out.pixel(45, 45)), 0); // outside the box removed
  QCOMPARE(qAlpha(out.pixel(20, 20)), 255);
  QCOMPARE(qAlpha(out.pixel(32, 32)), 255);
}

void TestImageService::matting_exportKeepsAlpha() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString path = dir.filePath(QStringLiteral("matte_export.png"));
  QVERIFY(writeImageFile(path, makeMattingSource(255)));

  ImageService svc;
  QVERIFY(svc.loadImage(path));
  QVariantMap opts;
  opts["mattingMode"] = "global";
  opts["keyColor"] = QStringLiteral("#0000ff");
  opts["mattingTolerance"] = 100;
  opts["mattingFeather"] = 0;
  svc.updatePreview(opts);
  svc.beginStroke(true, 0.5, 0.5, 0.12); // restore centre for the export

  QVariantMap exportOpts = opts;
  exportOpts["outputPath"] = dir.filePath(QStringLiteral("matte_out.png"));
  exportOpts["format"] = "png";
  const bool ok = svc.exportImage(exportOpts);
  QVERIFY2(ok, qPrintable(svc.lastMessage()));
  const QImage exported = readImageFile(exportOpts.value("outputPath").toString());
  QVERIFY(!exported.isNull());
  QCOMPARE(qAlpha(exported.pixel(1, 1)), 0);
  QCOMPARE(qAlpha(exported.pixel(32, 32)), 255);
  QCOMPARE(qBlue(exported.pixel(32, 32)), 255);
}

void TestImageService::pickColor_bounds() {
  ImageService empty;
  QCOMPARE(empty.pickColorAt(0.5, 0.5), QColor("#ffffff"));

  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString path = dir.filePath(QStringLiteral("pick.png"));
  QVERIFY(writeImageFile(path, makeMattingSource(255)));
  ImageService svc;
  QVERIFY(svc.loadImage(path));
  const QImage base = svc.currentPreview(true);
  QCOMPARE(svc.pickColorAt(0.5, 0.5), QColor(0, 0, 255));
  QCOMPARE(svc.pickColorAt(0.0, 0.0), base.pixelColor(0, 0));
  QCOMPARE(svc.pickColorAt(-5.0, -5.0), base.pixelColor(0, 0));
  QCOMPARE(svc.pickColorAt(5.0, 5.0), base.pixelColor(base.width() - 1, base.height() - 1));
  QCOMPARE(svc.pickColorAt(1.0, 0.0), base.pixelColor(base.width() - 1, 0));
}

void TestImageService::previewProvider_requestImage() {
  ImageService svc;
  QVERIFY(svc.loadImage(fixture("sample_image.png")));
  ImagePreviewProvider provider(&svc);
  QSize declared;
  const QImage preview = provider.requestImage(QStringLiteral("preview"), &declared, QSize());
  QVERIFY(!preview.isNull());
  QCOMPARE(declared, QSize(640, 480));

  QSize scaledSize;
  const QImage scaled = provider.requestImage(QStringLiteral("original"), &scaledSize, QSize(64, 64));
  QVERIFY(!scaled.isNull());
  QCOMPARE(scaled.size(), QSize(64, 48));
  QCOMPARE(scaledSize, QSize(64, 48));
}

void TestImageService::export_png_data() {
  QTest::addColumn<QString>("mode");
  QTest::addColumn<int>("compression");
  QTest::addColumn<bool>("expectAlpha");
  QTest::newRow("auto") << "auto" << 6 << true;
  QTest::newRow("max-compression") << "auto" << 9 << true;
  QTest::newRow("indexed8") << "indexed8" << 6 << true;
  QTest::newRow("rgb24") << "rgb24" << 6 << false;
}

void TestImageService::export_png() {
  QFETCH(QString, mode);
  QFETCH(int, compression);
  QFETCH(bool, expectAlpha);

  ImageService svc;
  QVERIFY(svc.loadImage(fixture("sample_image.png")));
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString out = dir.filePath(QStringLiteral("out_%1_%2.png").arg(mode).arg(compression));
  QVariantMap opts;
  opts["outputPath"] = out;
  opts["format"] = "png";
  opts["pngColorMode"] = mode;
  opts["pngCompression"] = compression;
  const bool ok = svc.exportImage(opts);
  QVERIFY2(ok, qPrintable(QStringLiteral("PNG(%1) 导出失败: %2").arg(mode, svc.lastMessage())));
  QVERIFY(svc.lastSuccess());
  QVERIFY(!svc.lastMessage().isEmpty());
  QVERIFY(QFileInfo(out).size() > 0);

  QImage img = readImageFile(out);
  QVERIFY2(!img.isNull(), "导出的 PNG 无法被 QImageReader 读取");
  QCOMPARE(img.size(), QSize(640, 480));
  if (mode == "indexed8") {
    QVERIFY(img.colorCount() > 0);
    QVERIFY(img.colorCount() <= 256);
  } else {
    QCOMPARE(img.hasAlphaChannel(), expectAlpha);
  }
}

void TestImageService::export_jpg_baseline() {
  ImageService svc;
  QVERIFY(svc.loadImage(fixture("sample_image.png")));
  QTemporaryDir dir;
  QVERIFY(dir.isValid());

  auto exportJpg = [&](const QString &name, int quality, const QString &sub, bool progressive) -> QString {
    const QString out = dir.filePath(name);
    QVariantMap opts;
    opts["outputPath"] = out;
    opts["format"] = "jpg";
    opts["quality"] = quality;
    opts["jpgSubsampling"] = sub;
    opts["jpgProgressive"] = progressive;
    const bool ok = svc.exportImage(opts);
    if (!ok) {
      recordFailure(QStringLiteral("%1 导出失败: %2").arg(name, svc.lastMessage()));
      return out;
    }
    if (QFileInfo(out).size() <= 0) {
      recordFailure(QStringLiteral("%1 输出为空文件").arg(name));
      return out;
    }
    return out;
  };

  const QString baseline420 = exportJpg(QStringLiteral("b420.jpg"), 90, QStringLiteral("420"), false);
  const QImage img420 = readImageFile(baseline420);
  QVERIFY(!img420.isNull());
  QCOMPARE(img420.size(), QSize(640, 480));
  QVERIFY(!img420.hasAlphaChannel());
  const JpegProbe p420 = probeJpeg(baseline420);
  QVERIFY2(p420.sofMarker == 0xC0 || p420.sofMarker == 0xC1,
           qPrintable(QStringLiteral("非渐进式 JPEG 的 SOF 标记异常: 0x%1").arg(p420.sofMarker, 0, 16)));
  // 4:2:0: luma 2x2, chroma 1x1.
  QCOMPARE(p420.components, QList<int>({0x22, 0x11, 0x11}));

  const QString baseline422 = exportJpg(QStringLiteral("b422.jpg"), 90, QStringLiteral("422"), false);
  QVERIFY(!readImageFile(baseline422).isNull());
  const JpegProbe p422 = probeJpeg(baseline422);
  QCOMPARE(p422.components.size(), 3);
  QCOMPARE(p422.components.at(1), p422.components.at(2));  // chroma pair agrees
  QVERIFY(p422.components.at(0) != p422.components.at(1)); // luma != chroma -> subsampled

  const QString baseline444 = exportJpg(QStringLiteral("b444.jpg"), 90, QStringLiteral("444"), false);
  QVERIFY(!readImageFile(baseline444).isNull());
  const JpegProbe p444 = probeJpeg(baseline444);
  QCOMPARE(p444.components.size(), 3);
  // 4:4:4 means every component shares the same sampling factor (no chroma
  // subsampling); FFmpeg is free to pick 1x1 or 1x2 for all of them.
  QCOMPARE(p444.components.at(1), p444.components.at(0));
  QCOMPARE(p444.components.at(2), p444.components.at(0));

  const QString progressive420 = exportJpg(QStringLiteral("p420.jpg"), 90, QStringLiteral("420"), true);
  QVERIFY(!readImageFile(progressive420).isNull());
  const JpegProbe pProg = probeJpeg(progressive420);
  QCOMPARE(pProg.sofMarker, 0xC2); // SOF2 == progressive
  QCOMPARE(pProg.components, QList<int>({0x22, 0x11, 0x11}));

  // Quality must influence the encoded size on a detailed test image.
  const QString low = exportJpg(QStringLiteral("low.jpg"), 20, QStringLiteral("420"), false);
  const QString high = exportJpg(QStringLiteral("high.jpg"), 95, QStringLiteral("420"), false);
  QVERIFY2(QFileInfo(high).size() > QFileInfo(low).size(), "quality 参数没有影响 JPEG 文件大小");

  // Out-of-range quality is clamped, not fatal.
  QVERIFY(!exportJpg(QStringLiteral("clamped.jpg"), 999, QStringLiteral("420"), false).isEmpty());
}

void TestImageService::export_jpg_progressiveWith444_keepsProgressive() {
  ImageService svc;
  QVERIFY(svc.loadImage(fixture("sample_image.png")));
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString out = dir.filePath(QStringLiteral("progressive444.jpg"));
  QVariantMap opts;
  opts["outputPath"] = out;
  opts["format"] = "jpg";
  opts["quality"] = 90;
  opts["jpgSubsampling"] = "444";
  opts["jpgProgressive"] = true;
  const bool ok = svc.exportImage(opts);
  QVERIFY2(ok, qPrintable(svc.lastMessage()));

  const JpegProbe probe = probeJpeg(out);
  QVERIFY2(probe.sofMarker == 0xC2,
           qPrintable(QStringLiteral("progressive=true + jpgSubsampling=444 时输出不是渐进式 JPEG"
                                     "（SOF 标记 0x%1）")
                          .arg(probe.sofMarker, 0, 16)));
  QCOMPARE(probe.components.size(), 3);
  QCOMPARE(probe.components.at(1), probe.components.at(0));
  QCOMPARE(probe.components.at(2), probe.components.at(0));
}

void TestImageService::export_formats_data() {
  QTest::addColumn<QString>("format");
  QTest::addColumn<QString>("ext");
  QTest::addColumn<QString>("encoder");
  QTest::newRow("bmp") << "bmp" << "bmp" << "";
  QTest::newRow("ppm") << "ppm" << "ppm" << "";
  QTest::newRow("tiff") << "tiff" << "tiff" << "tiff";
  QTest::newRow("tga") << "tga" << "tga" << "targa";
  QTest::newRow("jp2") << "jp2" << "jp2" << "jpeg2000";
  QTest::newRow("qoi") << "qoi" << "qoi" << "qoi";
  QTest::newRow("exr") << "exr" << "exr" << "exr";
  QTest::newRow("hdr") << "hdr" << "hdr" << "hdr";
}

void TestImageService::export_formats() {
  QFETCH(QString, format);
  QFETCH(QString, ext);
  QFETCH(QString, encoder);

  if (!encoder.isEmpty() && !ffmpegHasEncoder(encoder))
    QSKIP(qPrintable(QStringLiteral("当前 FFmpeg 缺少 %1 编码器").arg(encoder)));
  if (!canReadWithQt(ext))
    QSKIP(qPrintable(QStringLiteral("当前 Qt 缺少 .%1 读取插件，无法验证输出").arg(ext)));

  ImageService svc;
  QVERIFY(svc.loadImage(fixture("sample_image.png")));
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString out = dir.filePath(QStringLiteral("out.") + ext);

  QVariantMap opts;
  opts["outputPath"] = out;
  opts["format"] = format;
  opts["width"] = 64; // small output keeps the codec matrix fast
  opts["height"] = 0;
  opts["tiffCompression"] = "deflate";
  opts["tgaRle"] = false;
  opts["exrCompression"] = "zip1";
  opts["jp2Lossless"] = false;
  const bool ok = svc.exportImage(opts);
  QVERIFY2(ok, qPrintable(QStringLiteral(".%1 导出失败: %2").arg(ext, svc.lastMessage())));
  QVERIFY(QFileInfo(out).size() > 0);

  const QImage img = readImageFile(out);
  QVERIFY2(!img.isNull(), qPrintable(QStringLiteral("导出的 .%1 无法被 QImageReader 读取").arg(ext)));
  QCOMPARE(img.size(), QSize(64, 48));
}

void TestImageService::export_tgaDefaultRle() {
  if (!ffmpegHasEncoder(QStringLiteral("targa")))
    QSKIP("当前 FFmpeg 缺少 targa 编码器");

  ImageService svc;
  QVERIFY(svc.loadImage(fixture("sample_image.png")));
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString out = dir.filePath(QStringLiteral("default_rle.tga"));
  QVariantMap opts;
  opts["outputPath"] = out;
  opts["format"] = "tga"; // tgaRle intentionally omitted -> service default (RLE on)
  const bool ok = svc.exportImage(opts);
  QVERIFY2(ok, qPrintable(svc.lastMessage()));
  QVERIFY(QFileInfo(out).size() > 0);

  // Validate the payload with an independent reader (Qt's TGA plugin only
  // supports uncompressed TGA, so QImageReader cannot be used here).
  const QByteArray probe = FFChanTest::probeJson(out);
  QVERIFY2(!probe.isEmpty(), "ffprobe 无法解析默认（RLE）TGA 输出");
  QVERIFY2(probe.contains("\"codec_name\": \"targa\"") || probe.contains("\"codec_name\":\"targa\""),
           qPrintable(QString::fromUtf8(probe.left(200))));

  // The service must still be able to re-import its own RLE TGA (FFmpeg fallback).
  ImageService reloaded;
  QVERIFY2(reloaded.loadImage(out),
           qPrintable(QStringLiteral("重新加载 RLE TGA 失败: %1").arg(reloaded.lastMessage())));
  QCOMPARE(reloaded.sourceWidth(), 640);
  QCOMPARE(reloaded.sourceHeight(), 480);
}

void TestImageService::export_webp() {
  if (!ffmpegHasEncoder(QStringLiteral("libwebp")))
    QSKIP("当前 FFmpeg 缺少 libwebp 编码器");
  if (!canReadWithQt("webp"))
    QSKIP("当前 Qt 缺少 WebP 读取插件，无法验证输出");

  ImageService svc;
  QVERIFY(svc.loadImage(fixture("sample_image.png")));
  QTemporaryDir dir;
  QVERIFY(dir.isValid());

  for (const bool lossless : {false, true}) {
    const QString out = dir.filePath(lossless ? QStringLiteral("lossless.webp") : QStringLiteral("lossy.webp"));
    QVariantMap opts;
    opts["outputPath"] = out;
    opts["format"] = "webp";
    opts["webpLossless"] = lossless;
    opts["webpMethod"] = 6;
    opts["width"] = 128;
    const bool ok = svc.exportImage(opts);
    QVERIFY2(ok, qPrintable(QStringLiteral("WebP(lossless=%1) 导出失败: %2").arg(lossless).arg(svc.lastMessage())));
    QVERIFY(QFileInfo(out).size() > 0);
    const QImage img = readImageFile(out);
    QVERIFY(!img.isNull());
    QCOMPARE(img.size(), QSize(128, 96));
  }
}

void TestImageService::export_avif() {
  if (!ffmpegHasEncoder(QStringLiteral("libaom-av1")))
    QSKIP("当前 FFmpeg 缺少 libaom-av1 编码器（AVIF 写入不可用）");
  if (!canReadWithQt("avif"))
    QSKIP("当前 Qt 缺少 AVIF 读取插件，无法验证输出");

  ImageService svc;
  QVERIFY(svc.loadImage(fixture("sample_image.png")));
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString out = dir.filePath(QStringLiteral("out.avif"));
  QVariantMap opts;
  opts["outputPath"] = out;
  opts["format"] = "avif";
  opts["quality"] = 60;
  opts["avifSpeed"] = 8;
  opts["avifBitDepth"] = 8;
  opts["width"] = 64;
  const bool ok = svc.exportImage(opts);
  QVERIFY2(ok, qPrintable(QStringLiteral("AVIF 导出失败: %1").arg(svc.lastMessage())));
  QVERIFY(QFileInfo(out).size() > 0);
  const QImage img = readImageFile(out);
  QVERIFY2(!img.isNull(), "导出的 AVIF 无法被 QImageReader 读取");
  QCOMPARE(img.size(), QSize(64, 48));
}

void TestImageService::export_animated_data() {
  QTest::addColumn<QString>("format");
  QTest::addColumn<QString>("ext");
  QTest::addColumn<QString>("encoder");
  QTest::newRow("gif") << "gif" << "gif" << "gif";
  QTest::newRow("webp") << "webp" << "webp" << "libwebp_anim";
}

void TestImageService::export_animated() {
  QFETCH(QString, format);
  QFETCH(QString, ext);
  QFETCH(QString, encoder);

  if (!ffmpegHasEncoder(encoder))
    QSKIP(qPrintable(QStringLiteral("当前 FFmpeg 缺少 %1 编码器").arg(encoder)));
  if (!canReadWithQt(ext))
    QSKIP(qPrintable(QStringLiteral("当前 Qt 缺少 .%1 读取插件").arg(ext)));

  ImageService svc;
  QVERIFY(svc.loadImage(fixture("sample_anim.gif")));
  QVERIFY(svc.isAnimated());
  svc.setAnimPlaying(false);

  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString out = dir.filePath(QStringLiteral("animated.") + ext);

  QVariantMap opts;
  opts["outputPath"] = out;
  opts["format"] = format;
  opts["exportAnimated"] = true;
  opts["width"] = 80;
  opts["height"] = 60;
  opts["gifLoop"] = 2;
  opts["gifMaxColors"] = 128;
  opts["gifStatsMode"] = "single";
  opts["gifDither"] = "bayer";
  opts["gifBayerScale"] = 3;
  opts["gifReserveTransparent"] = true;
  opts["webpLossless"] = false;
  opts["webpMethod"] = 4;
  const bool ok = svc.exportImage(opts);
  QVERIFY2(ok, qPrintable(QStringLiteral("动图 .%1 导出失败: %2").arg(ext, svc.lastMessage())));
  QVERIFY(QFileInfo(out).size() > 0);
  QVERIFY(svc.lastSuccess());

  QImageReader reader(out);
  QVERIFY(reader.canRead());
  if (!reader.supportsAnimation())
    QSKIP(qPrintable(QStringLiteral("当前 Qt .%1 读取插件不支持动图，无法验证多帧").arg(ext)));
  QVERIFY2(reader.imageCount() > 1,
           qPrintable(QStringLiteral("导出的 .%1 只有 %2 帧（应为多帧）").arg(ext).arg(reader.imageCount())));
  QCOMPARE(reader.size(), QSize(80, 60));

  if (format == "gif") {
    QCOMPARE(gifLoopCount(out), 2);
  }
}

void TestImageService::export_selectedFrameStatic() {
  ImageService svc;
  QVERIFY(svc.loadImage(fixture("sample_anim.gif")));
  svc.setAnimPlaying(false);
  svc.setCurrentFrame(4);
  QCOMPARE(svc.currentFrame(), 4);
  const QImage expected = svc.currentPreview(true);
  QCOMPARE(expected.size(), QSize(160, 120));

  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString out = dir.filePath(QStringLiteral("frame4.png"));
  QVariantMap opts;
  opts["outputPath"] = out;
  opts["format"] = "png";
  opts["exportAnimated"] = false;
  opts["selectedFrame"] = 4;
  const bool ok = svc.exportImage(opts);
  QVERIFY2(ok, qPrintable(svc.lastMessage()));

  const QImage exported = readImageFile(out);
  QVERIFY(!exported.isNull());
  QCOMPARE(exported.size(), expected.size());
  QCOMPARE(exported.pixel(0, 0), expected.pixel(0, 0));
  QCOMPARE(exported.pixel(80, 60), expected.pixel(80, 60));
}

void TestImageService::export_gifPaletteParametersHaveEffect() {
  if (!ffmpegHasEncoder(QStringLiteral("gif")))
    QSKIP("当前 FFmpeg 缺少 GIF 编码器");
  ImageService svc;
  QVERIFY(svc.loadImage(fixture("sample_image.png")));
  QTemporaryDir dir;
  QVERIFY(dir.isValid());

  auto exportGif = [&](const QString &name, const QVariantMap &extra) -> QImage {
    QString out = dir.filePath(name);
    QVariantMap opts = extra;
    opts["outputPath"] = out;
    opts["format"] = "gif";
    opts["width"] = 160;
    const bool ok = svc.exportImage(opts);
    if (!ok) {
      recordFailure(QStringLiteral("%1 导出失败: %2").arg(name, svc.lastMessage()));
      return {};
    }
    return readImageFile(out);
  };

  const QImage few = exportGif(QStringLiteral("few.gif"), QVariantMap{{"gifMaxColors", 8}, {"gifDither", "none"}});
  const QImage many = exportGif(QStringLiteral("many.gif"), QVariantMap{{"gifMaxColors", 256}, {"gifDither", "none"}});
  QVERIFY(!few.isNull());
  QVERIFY(!many.isNull());
  QCOMPARE(few.size(), many.size());
  QVERIFY2(few != many, "gifMaxColors 参数没有影响 GIF 输出");

  const QImage none =
      exportGif(QStringLiteral("dither_none.gif"), QVariantMap{{"gifMaxColors", 32}, {"gifDither", "none"}});
  const QImage bayer =
      exportGif(QStringLiteral("dither_bayer.gif"), QVariantMap{{"gifMaxColors", 32}, {"gifDither", "bayer"}});
  QVERIFY2(none != bayer, "gifDither 参数没有影响 GIF 输出");
}

void TestImageService::export_ico_multiSize() {
  ImageService svc;
  QVERIFY(svc.loadImage(fixture("sample_image.png")));
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString out = dir.filePath(QStringLiteral("multi.ico"));

  QVariantMap opts;
  opts["outputPath"] = out;
  opts["format"] = "ico";
  opts["icoSizes"] = QVariantList{16, 32, 48, 64, 128, 256};
  opts["scaleAlgo"] = "neighbor";
  const bool ok = svc.exportImage(opts);
  QVERIFY2(ok, qPrintable(svc.lastMessage()));
  QVERIFY(QFileInfo(out).size() > 0);
  QVERIFY(svc.lastSuccess());

  const QList<IcoEntry> entries = parseIco(out);
  QCOMPARE(entries.size(), 6);
  const QList<int> expectedSizes = {16, 32, 48, 64, 128, 256};
  for (int i = 0; i < entries.size() && i < expectedSizes.size(); ++i) {
    QCOMPARE(entries[i].width, expectedSizes[i]);
    QCOMPARE(entries[i].height, expectedSizes[i]);
    QVERIFY2(entries[i].payload.startsWith("\x89PNG\r\n\x1a\n"), "ICO 帧不是 PNG 负载");
    const QImage frame = readIcoFrame(entries[i]);
    QVERIFY2(!frame.isNull(), qPrintable(QStringLiteral("ICO %1px 帧无法解码").arg(expectedSizes[i])));
    QCOMPARE(frame.size(), QSize(expectedSizes[i], expectedSizes[i]));
  }
  // Non-square source is padded transparent, so the largest icon keeps corners clear.
  const QImage big = readIcoFrame(entries.last());
  QCOMPARE(qAlpha(big.pixel(0, 0)), 0);
}

void TestImageService::export_ico_defaultSizes() {
  ImageService svc;
  QVERIFY(svc.loadImage(fixture("sample_image.png")));
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString out = dir.filePath(QStringLiteral("default.ico"));
  QVariantMap opts;
  opts["outputPath"] = out;
  opts["format"] = "ico";
  const bool ok = svc.exportImage(opts);
  QVERIFY2(ok, qPrintable(svc.lastMessage()));
  const QList<IcoEntry> entries = parseIco(out);
  QCOMPARE(entries.size(), 6);
  const QList<int> expectedSizes = {16, 32, 48, 64, 128, 256};
  for (int i = 0; i < entries.size(); ++i)
    QCOMPARE(entries[i].width, expectedSizes[i]);
}

void TestImageService::export_ico_filtersInvalidSizes() {
  ImageService svc;
  QVERIFY(svc.loadImage(fixture("sample_image.png")));
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString out = dir.filePath(QStringLiteral("filtered.ico"));
  QVariantMap opts;
  opts["outputPath"] = out;
  opts["format"] = "ico";
  opts["icoSizes"] = QVariantList{8, 512, 16, 16};
  const bool ok = svc.exportImage(opts);
  QVERIFY2(ok, qPrintable(svc.lastMessage()));
  const QList<IcoEntry> entries = parseIco(out);
  QCOMPARE(entries.size(), 1);
  QCOMPARE(entries.first().width, 16);
}

void TestImageService::export_ico_roundTripsThroughLoader() {
  ImageService svc;
  QVERIFY(svc.loadImage(fixture("sample_image.png")));
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString out = dir.filePath(QStringLiteral("roundtrip.ico"));
  QVariantMap opts;
  opts["outputPath"] = out;
  opts["format"] = "ico";
  opts["icoSizes"] = QVariantList{32, 64};
  QVERIFY2(svc.exportImage(opts), qPrintable(svc.lastMessage()));

  ImageService reloaded;
  QVERIFY2(reloaded.loadImage(out), qPrintable(QStringLiteral("重新加载 ICO 失败: %1").arg(reloaded.lastMessage())));
  QVERIFY(reloaded.sourceWidth() >= 16);
  QVERIFY(reloaded.sourceHeight() >= 16);
}

void TestImageService::export_scaleAlgorithms_data() {
  QTest::addColumn<QString>("algo");
  QTest::newRow("lanczos") << "lanczos";
  QTest::newRow("bicubic") << "bicubic";
  QTest::newRow("bilinear") << "bilinear";
  QTest::newRow("neighbor") << "neighbor";
  QTest::newRow("spline") << "spline";
  QTest::newRow("area") << "area";
  QTest::newRow("single_pixel") << "single_pixel";
  QTest::newRow("box_average") << "box_average";
  QTest::newRow("unknown-falls-back") << "definitely-not-an-algorithm";
}

void TestImageService::export_scaleAlgorithms() {
  QFETCH(QString, algo);
  ImageService svc;
  QVERIFY(svc.loadImage(fixture("sample_image.png")));
  QTemporaryDir dir;
  QVERIFY(dir.isValid());

  // Width only -> aspect ratio preserved (640x480 -> 100x75).
  {
    const QString out = dir.filePath(QStringLiteral("w_") + algo + QStringLiteral(".png"));
    QVariantMap opts;
    opts["outputPath"] = out;
    opts["format"] = "png";
    opts["width"] = 100;
    opts["height"] = 0;
    opts["scaleAlgo"] = algo;
    const bool ok = svc.exportImage(opts);
    QVERIFY2(ok, qPrintable(QStringLiteral("scaleAlgo=%1 导出失败: %2").arg(algo, svc.lastMessage())));
    const QImage img = readImageFile(out);
    QVERIFY(!img.isNull());
    QCOMPARE(img.size(), QSize(100, 75));
  }

  // Both dimensions are honoured verbatim.
  {
    const QString out = dir.filePath(QStringLiteral("wh_") + algo + QStringLiteral(".png"));
    QVariantMap opts;
    opts["outputPath"] = out;
    opts["format"] = "png";
    opts["width"] = 100;
    opts["height"] = 100;
    opts["scaleAlgo"] = algo;
    QVERIFY2(svc.exportImage(opts), qPrintable(svc.lastMessage()));
    QCOMPARE(readImageFile(out).size(), QSize(100, 100));
  }

  // Height only -> aspect ratio preserved.
  {
    const QString out = dir.filePath(QStringLiteral("h_") + algo + QStringLiteral(".png"));
    QVariantMap opts;
    opts["outputPath"] = out;
    opts["format"] = "png";
    opts["width"] = 0;
    opts["height"] = 48;
    opts["scaleAlgo"] = algo;
    QVERIFY2(svc.exportImage(opts), qPrintable(svc.lastMessage()));
    QCOMPARE(readImageFile(out).size(), QSize(64, 48));
  }
}

void TestImageService::export_pipelineOrder() {
  ImageService svc;
  QVERIFY(svc.loadImage(fixture("sample_image.png")));
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString out = dir.filePath(QStringLiteral("pipeline.png"));
  QVariantMap opts;
  opts["outputPath"] = out;
  opts["format"] = "png";
  opts["cropEnabled"] = true;
  opts["cropX"] = 0.0;
  opts["cropY"] = 0.0;
  opts["cropW"] = 0.5;
  opts["cropH"] = 0.5;
  opts["rotateDeg"] = 90.0;
  opts["width"] = 100;
  opts["height"] = 0;
  opts["scaleAlgo"] = "neighbor";
  const bool ok = svc.exportImage(opts);
  QVERIFY2(ok, qPrintable(svc.lastMessage()));
  // 640x480 -> crop 320x240 -> rotate 240x320 -> width 100 -> 100x133.
  QCOMPARE(readImageFile(out).size(), QSize(100, 133));
}

void TestImageService::export_alphaFlatten() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString srcPath = dir.filePath(QStringLiteral("alpha_src.png"));
  QVERIFY(writeImageFile(srcPath, makeMattingSource(255)));
  ImageService svc;
  QVERIFY(svc.loadImage(srcPath));

  auto exportTo = [&](const QString &name, const QVariantMap &extra) -> QString {
    const QString out = dir.filePath(name);
    QVariantMap opts = extra;
    opts["outputPath"] = out;
    const bool ok = svc.exportImage(opts);
    if (!ok) {
      recordFailure(QStringLiteral("%1 导出失败: %2").arg(name, svc.lastMessage()));
      return out;
    }
    return out;
  };

  // JPG: transparent corners are flattened onto the requested colour.
  const QString jpg = exportTo(
      QStringLiteral("flat.jpg"),
      QVariantMap{{"format", "jpg"}, {"alphaFillMode", "color"}, {"alphaFillColor", "#ff0000"}, {"quality", 95}});
  const QImage jpgImg = readImageFile(jpg);
  QVERIFY(!jpgImg.isNull());
  QVERIFY2(qRed(jpgImg.pixel(0, 0)) > 200 && qGreen(jpgImg.pixel(0, 0)) < 80 && qBlue(jpgImg.pixel(0, 0)) < 80,
           qPrintable(QStringLiteral("JPG 透明填充应为红色，实际 (%1,%2,%3)")
                          .arg(qRed(jpgImg.pixel(0, 0)))
                          .arg(qGreen(jpgImg.pixel(0, 0)))
                          .arg(qBlue(jpgImg.pixel(0, 0)))));
  QVERIFY(qBlue(jpgImg.pixel(32, 32)) > 200);

  // BMP: same flattening path.
  const QString bmp =
      exportTo(QStringLiteral("flat.bmp"),
               QVariantMap{{"format", "bmp"}, {"alphaFillMode", "color"}, {"alphaFillColor", "#00ff00"}});
  const QImage bmpImg = readImageFile(bmp);
  QVERIFY(!bmpImg.isNull());
  QVERIFY(qGreen(bmpImg.pixel(0, 0)) > 200);
  QVERIFY(qRed(bmpImg.pixel(0, 0)) < 80);

  // PNG keeps the alpha channel untouched when no fill mode is requested.
  const QString png = exportTo(QStringLiteral("keep.png"), QVariantMap{{"format", "png"}});
  const QImage pngImg = readImageFile(png);
  QVERIFY(!pngImg.isNull());
  QCOMPARE(qAlpha(pngImg.pixel(0, 0)), 0);
  QCOMPARE(qAlpha(pngImg.pixel(32, 32)), 255);
}

void TestImageService::export_transparencyRetention() {
  if (!ffmpegHasEncoder(QStringLiteral("gif")))
    QSKIP("当前 FFmpeg 缺少 GIF 编码器");
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString srcPath = dir.filePath(QStringLiteral("alpha_src.png"));
  QVERIFY(writeImageFile(srcPath, makeMattingSource(255)));
  ImageService svc;
  QVERIFY(svc.loadImage(srcPath));

  // Reserve transparent -> corner alpha stays 0.
  {
    const QString out = dir.filePath(QStringLiteral("reserved.gif"));
    QVariantMap opts;
    opts["outputPath"] = out;
    opts["format"] = "gif";
    opts["gifReserveTransparent"] = true;
    const bool ok = svc.exportImage(opts);
    QVERIFY2(ok, qPrintable(svc.lastMessage()));
    const QImage gif = readImageFile(out);
    QVERIFY(!gif.isNull());
    QCOMPARE(qAlpha(gif.pixel(0, 0)), 0);
    QCOMPARE(qAlpha(gif.pixel(32, 32)), 255);
  }

  // No transparency reservation -> checkerboard fill, fully opaque.
  {
    const QString out = dir.filePath(QStringLiteral("flattened.gif"));
    QVariantMap opts;
    opts["outputPath"] = out;
    opts["format"] = "gif";
    opts["gifReserveTransparent"] = false;
    opts["alphaFillMode"] = "checker";
    const bool ok = svc.exportImage(opts);
    QVERIFY2(ok, qPrintable(svc.lastMessage()));
    const QImage gif = readImageFile(out);
    QVERIFY(!gif.isNull());
    QCOMPARE(qAlpha(gif.pixel(0, 0)), 255);
    QVERIFY(qRed(gif.pixel(0, 0)) > 190);
  }
}

void TestImageService::export_failures() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());

  // No image loaded.
  {
    ImageService svc;
    QVERIFY(!svc.exportImage(QVariantMap{{"outputPath", dir.filePath(QStringLiteral("x.png"))}, {"format", "png"}}));
    QVERIFY(!svc.lastSuccess());
    QVERIFY(!svc.lastMessage().isEmpty());
  }

  ImageService svc;
  QVERIFY(svc.loadImage(fixture("sample_image.png")));
  QSignalSpy statusSpy(&svc, &ImageService::statusChanged);

  // Empty output path.
  QVERIFY(!svc.exportImage(QVariantMap{{"format", "png"}}));
  QVERIFY(!svc.lastSuccess());
  QVERIFY(!svc.lastMessage().isEmpty());

  // Output path is an existing directory.
  QVERIFY(!svc.exportImage(QVariantMap{{"outputPath", dir.path()}, {"format", "png"}}));
  QVERIFY(!svc.lastSuccess());
  QVERIFY(!svc.lastMessage().isEmpty());

  // Missing parent directory.
  QVERIFY(!svc.exportImage(
      QVariantMap{{"outputPath", dir.filePath(QStringLiteral("no-such-dir/out.png"))}, {"format", "png"}}));
  QVERIFY(!svc.lastSuccess());

  // Unknown format: FFmpeg must fail cleanly instead of crashing.
  QVERIFY(!svc.exportImage(QVariantMap{{"outputPath", dir.filePath(QStringLiteral("out.xyz"))}, {"format", "xyz"}}));
  QVERIFY(!svc.lastSuccess());
  QVERIFY(!svc.lastMessage().isEmpty());

  // Missing image plugin for the requested extension must not succeed silently.
  QVERIFY(!svc.exportImage(QVariantMap{{"outputPath", dir.filePath(QStringLiteral("out.heic"))}, {"format", "heic"}}));
  QVERIFY(!svc.lastSuccess());

  QVERIFY(statusSpy.count() >= 5);

  // Paths containing spaces and non-ASCII characters still work.
  const QString unicodeDir = dir.filePath(QStringLiteral("子 目录"));
  QVERIFY(QDir().mkpath(unicodeDir));
  const QString unicodeOut = QDir(unicodeDir).filePath(QStringLiteral("图 像.png"));
  QVERIFY2(svc.exportImage(QVariantMap{{"outputPath", unicodeOut}, {"format", "png"}}), qPrintable(svc.lastMessage()));
  QVERIFY(QFileInfo(unicodeOut).size() > 0);
}

void TestImageService::export_batchExternalInputAndScaleModes() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());

  ImageService svc;
  // Load one image into preview state, then export a DIFFERENT image via inputPath.
  QVERIFY(svc.loadImage(fixture("sample_image.png")));
  const QString origPreviewPath = svc.sourcePath();

  const QString externalSrc = fixture("sample_image_large.png");
  const QImage extRaw(externalSrc);
  QVERIFY(!extRaw.isNull());

  // 1. maxLongEdge shrinks large image proportionally without touching preview state
  const QString outEdge = dir.filePath(QStringLiteral("batch_edge.png"));
  QVERIFY2(svc.exportImage(QVariantMap{
               {"inputPath", externalSrc},
               {"outputPath", outEdge},
               {"format", "png"},
               {"scaleMode", "maxLongEdge"},
               {"maxLongEdge", 200},
           }),
           qPrintable(svc.lastMessage()));
  const QImage edgeImg(outEdge);
  QVERIFY(!edgeImg.isNull());
  QCOMPARE(qMax(edgeImg.width(), edgeImg.height()), 200);
  QCOMPARE(svc.sourcePath(), origPreviewPath);

  // 2. maxLongEdge must NOT upscale an image smaller than the limit
  const QString outNoUp = dir.filePath(QStringLiteral("batch_noup.png"));
  QVERIFY2(svc.exportImage(QVariantMap{
               {"inputPath", fixture("sample_image.png")},
               {"outputPath", outNoUp},
               {"format", "png"},
               {"scaleMode", "maxLongEdge"},
               {"maxLongEdge", 4000},
           }),
           qPrintable(svc.lastMessage()));
  const QImage noUpImg(outNoUp);
  QCOMPARE(noUpImg.width(), svc.sourceWidth());
  QCOMPARE(noUpImg.height(), svc.sourceHeight());

  // 3. percent scaling works independently on external input
  const QString outPct = dir.filePath(QStringLiteral("batch_pct.png"));
  QVERIFY2(svc.exportImage(QVariantMap{
               {"inputPath", externalSrc},
               {"outputPath", outPct},
               {"format", "png"},
               {"scaleMode", "percent"},
               {"scalePercent", 50},
           }),
           qPrintable(svc.lastMessage()));
  const QImage pctImg(outPct);
  QCOMPARE(pctImg.width(), qRound(extRaw.width() * 0.5));
  QCOMPARE(pctImg.height(), qRound(extRaw.height() * 0.5));
}

void TestImageService::loadImage_rejectsOversizedDeclaredSource() {
  // Shrink the per-image pixel budget so the guard can be exercised with the
  // ordinary 640x480 fixture instead of a multi-hundred-MB image.
  const QByteArray savedBudget = qgetenv("FFCHAN_MAX_SOURCE_PIXELS");
  qputenv("FFCHAN_MAX_SOURCE_PIXELS", "1000");
  ImageService svc;
  const bool loaded = svc.loadImage(fixture("sample_image.png"));
  if (savedBudget.isEmpty()) {
    qunsetenv("FFCHAN_MAX_SOURCE_PIXELS");
  } else {
    qputenv("FFCHAN_MAX_SOURCE_PIXELS", savedBudget);
  }

  QVERIFY2(!loaded, "超过像素预算的图片不应加载成功");
  QVERIFY(!svc.lastSuccess());
  QVERIFY2(svc.lastMessage().contains(QStringLiteral("过大")), qPrintable(svc.lastMessage()));
  QVERIFY(svc.currentPreview(false).isNull());
  QVERIFY(svc.sourcePath().isEmpty());
}

void TestImageService::loadImage_animFrameBudgetTruncates() {
  if (!ffmpegHasEncoder(QStringLiteral("gif")))
    QSKIP("FFmpeg 缺少 GIF 编码器");
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString path = dir.filePath(QStringLiteral("long_anim.gif"));
  const auto generated = FFChanTest::runProcess(
      FFChanTest::ffmpegBin(),
      {QStringLiteral("-y"), QStringLiteral("-hide_banner"), QStringLiteral("-loglevel"), QStringLiteral("error"),
       QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
       QStringLiteral("testsrc2=size=320x240:rate=10:duration=4"), QStringLiteral("-loop"), QStringLiteral("0"), path});
  if (!generated.ok() || QFileInfo(path).size() == 0)
    QSKIP("无法生成动图 fixture");

  // Test hook: shrink the retained-frame budget to 1 MB so the 40-frame source
  // is truncated after ~3 frames instead of reserving half a gigabyte.
  const QByteArray savedBudget = qgetenv("FFCHAN_ANIM_FRAME_BUDGET_MB");
  qputenv("FFCHAN_ANIM_FRAME_BUDGET_MB", "1");
  ImageService svc;
  const bool loaded = svc.loadImage(path);
  if (savedBudget.isEmpty()) {
    qunsetenv("FFCHAN_ANIM_FRAME_BUDGET_MB");
  } else {
    qputenv("FFCHAN_ANIM_FRAME_BUDGET_MB", savedBudget);
  }
  QVERIFY2(loaded, qPrintable(svc.lastMessage()));

  QVERIFY(svc.isAnimated());
  QVERIFY2(svc.frameCount() >= 1 && svc.frameCount() <= 4,
           qPrintable(QStringLiteral("1 MB 预算下加载了 %1 帧").arg(svc.frameCount())));
  QVERIFY2(!svc.loadWarning().isEmpty(), "截断动图没有给出警告");
  QVERIFY2(svc.lastMessage().contains(QStringLiteral("仅加载")), qPrintable(svc.lastMessage()));
  // The QML banner renders the localized key; the raw string stays ASCII-safe
  // diagnostics (see ImageService::loadWarningKey).
  QCOMPARE(svc.loadWarningKey(), QStringLiteral("pictures.loadWarning.animTruncated"));
  QCOMPARE(svc.loadWarningArgs().size(), 3);

  const QVariantMap info = svc.sourceInfo();
  QCOMPARE(info.value(QStringLiteral("framesTruncated")).toBool(), true);
  QCOMPARE(info.value(QStringLiteral("loadedFrameCount")).toInt(), svc.frameCount());
  QVERIFY2(info.value(QStringLiteral("sourceFrameCount")).toInt() > svc.frameCount(), "总帧数信息丢失");
  svc.setAnimPlaying(false);
}

void TestImageService::preview_blurSlidingWindowMatchesReference() {
  const int w = 37;
  const int h = 29;
  QImage src(w, h, QImage::Format_ARGB32);
  for (int y = 0; y < h; ++y) {
    for (int x = 0; x < w; ++x) {
      src.setPixel(
          x, y,
          qRgba((x * 7 + y * 3) % 256, (x * 5 + y * 11) % 256, (x * 13 + y * 2) % 256, 255 - ((x + y) * 3) % 160));
    }
  }
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString path = dir.filePath(QStringLiteral("blur_src.png"));
  QVERIFY(writeImageFile(path, src));

  ImageService svc;
  QVERIFY(svc.loadImage(path));
  // Use the decoded source (not the pre-save buffer) so platform PNG decoders
  // cannot introduce a false mismatch.
  const QImage source = svc.currentPreview(true);
  QCOMPARE(source.size(), QSize(w, h));
  const int radius = 5;
  // The reference below reproduces one separable box pass; the default "gaussian"
  // mode is three box passes, so pin the box algorithm for this comparison.
  svc.updatePreview(QVariantMap{{QStringLiteral("blurRadius"), radius}, {QStringLiteral("blurAlgo"), QStringLiteral("box")}});
  const QImage got = svc.currentPreview(false);
  QCOMPARE(got.size(), QSize(w, h));

  // Naive reference reproducing the previous separable implementation (1D
  // running sums are replaced by explicit inner loops, including its integer
  // rounding between the horizontal and vertical pass).
  QImage horizontal(w, h, QImage::Format_ARGB32);
  for (int y = 0; y < h; ++y) {
    for (int x = 0; x < w; ++x) {
      qint64 sr = 0, sg = 0, sb = 0, sa = 0, cnt = 0;
      for (int i = qMax(0, x - radius); i <= qMin(w - 1, x + radius); ++i) {
        const QRgb px = source.pixel(i, y);
        sr += qRed(px);
        sg += qGreen(px);
        sb += qBlue(px);
        sa += qAlpha(px);
        ++cnt;
      }
      horizontal.setPixel(x, y, qRgba(sr / cnt, sg / cnt, sb / cnt, sa / cnt));
    }
  }
  QImage reference(w, h, QImage::Format_ARGB32);
  for (int y = 0; y < h; ++y) {
    for (int x = 0; x < w; ++x) {
      qint64 sr = 0, sg = 0, sb = 0, sa = 0, cnt = 0;
      for (int j = qMax(0, y - radius); j <= qMin(h - 1, y + radius); ++j) {
        const QRgb px = horizontal.pixel(x, j);
        sr += qRed(px);
        sg += qGreen(px);
        sb += qBlue(px);
        sa += qAlpha(px);
        ++cnt;
      }
      reference.setPixel(x, y, qRgba(sr / cnt, sg / cnt, sb / cnt, sa / cnt));
    }
  }
  int mismatches = 0;
  QStringList mismatchList;
  for (int y = 0; y < h; ++y) {
    for (int x = 0; x < w; ++x) {
      if (got.pixel(x, y) != reference.pixel(x, y)) {
        ++mismatches;
        if (mismatchList.size() < 12) {
          mismatchList << QStringLiteral("(%1,%2) got=%3 ref=%4")
                              .arg(x)
                              .arg(y)
                              .arg(got.pixel(x, y), 0, 16)
                              .arg(reference.pixel(x, y), 0, 16);
        }
      }
    }
  }
  const QString firstMismatch =
      QStringLiteral("%1 mismatches: %2").arg(mismatches).arg(mismatchList.join(QStringLiteral(" | ")));
  QVERIFY2(mismatches == 0, qPrintable(firstMismatch));
}

void TestImageService::matting_strokeProcessesFullResolutionBBox() {
  const QSize size(1200, 900);
  QImage src(size, QImage::Format_ARGB32);
  src.fill(Qt::transparent);
  {
    QPainter painter(&src);
    painter.fillRect(QRect(400, 300, 400, 300), QColor(0, 0, 255, 255));
  }
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString path = dir.filePath(QStringLiteral("matte_big.png"));
  QVERIFY(writeImageFile(path, src));

  ImageService svc;
  QVERIFY(svc.loadImage(path));
  QVariantMap opts;
  opts[QStringLiteral("mattingMode")] = QStringLiteral("global");
  opts[QStringLiteral("keyColor")] = QStringLiteral("#0000ff");
  opts[QStringLiteral("mattingTolerance")] = 100;
  opts[QStringLiteral("mattingFeather")] = 0;
  svc.updatePreview(opts);
  QCOMPARE(qAlpha(svc.currentPreview(false).pixel(600, 450)), 0);

  // A single small Keep dab at full resolution exercises the per-stroke bbox
  // path; the export must only restore alpha inside that bbox.
  svc.beginStroke(true, 600.0 / size.width(), 450.0 / size.height(), 0.01);
  QVariantMap exportOpts = opts;
  exportOpts[QStringLiteral("outputPath")] = dir.filePath(QStringLiteral("matte_big_out.png"));
  exportOpts[QStringLiteral("format")] = QStringLiteral("png");
  QElapsedTimer timer;
  timer.start();
  QVERIFY2(svc.exportImage(exportOpts), qPrintable(svc.lastMessage()));
  const QImage out(exportOpts.value(QStringLiteral("outputPath")).toString());
  QVERIFY(!out.isNull());
  QCOMPARE(out.size(), size);
  QCOMPARE(qAlpha(out.pixel(600, 450)), 255);
  QCOMPARE(qAlpha(out.pixel(100, 100)), 0);
  QCOMPARE(qAlpha(out.pixel(900, 700)), 0);
  QVERIFY2(timer.elapsed() < 30000, "大图单笔画抠图耗时过长");
}

void TestImageService::matting_pptMultiSeedHandlesGradientAndTransparentMargin() {
  // 160x160 image: 10px transparent outer margin, smooth blue gradient background
  // inside, a red foreground square in the centre, and a tiny dark stem touching
  // the bottom edge (which must not pollute the border background palette).
  QImage src(160, 160, QImage::Format_ARGB32);
  src.fill(Qt::transparent);
  for (int y = 10; y < 150; ++y) {
    QRgb *line = reinterpret_cast<QRgb *>(src.scanLine(y));
    const int t = y - 10;
    const int r = 135 + (t * 40) / 140;
    const int g = 185 + (t * 35) / 140;
    const int b = 250;
    for (int x = 10; x < 150; ++x) {
      line[x] = qRgb(r, g, b);
    }
  }
  {
    QPainter p(&src);
    p.fillRect(QRect(50, 50, 60, 60), QColor(220, 35, 35, 255));
    // Minor subject stem touching bottom edge of the box
    p.fillRect(QRect(76, 110, 8, 40), QColor(40, 25, 20, 255));
  }

  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString path = dir.filePath(QStringLiteral("ppt_grad.png"));
  QVERIFY(writeImageFile(path, src));

  ImageService svc;
  QVERIFY(svc.loadImage(path));
  QVariantMap opts;
  opts[QStringLiteral("mattingMode")] = QStringLiteral("ppt");
  opts[QStringLiteral("useRegionBox")] = true;
  opts[QStringLiteral("regionX")] = 0.0;
  opts[QStringLiteral("regionY")] = 0.0;
  opts[QStringLiteral("regionW")] = 1.0;
  opts[QStringLiteral("regionH")] = 1.0;
  opts[QStringLiteral("autoBorderColor")] = true;
  opts[QStringLiteral("mattingTolerance")] = 26;
  opts[QStringLiteral("mattingFeather")] = 6;
  svc.updatePreview(opts);

  const QImage out = svc.currentPreview(false);
  QCOMPARE(qAlpha(out.pixel(2, 2)), 0);     // original transparent margin
  QCOMPARE(qAlpha(out.pixel(25, 25)), 0);   // top gradient background removed
  QCOMPARE(qAlpha(out.pixel(135, 135)), 0); // bottom gradient background removed
  QCOMPARE(qAlpha(out.pixel(80, 80)), 255); // red foreground preserved
}

void TestImageService::matting_spatialFeatherSoftensCrispEdge() {
  // Crisp high-contrast red square on pure white background: color-only feathering
  // cannot soften a hard RGB jump, whereas spatial edge feathering softens it.
  QImage src(128, 128, QImage::Format_ARGB32);
  src.fill(QColor(255, 255, 255, 255));
  {
    QPainter p(&src);
    p.fillRect(QRect(32, 32, 64, 64), QColor(230, 20, 20, 255));
  }
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString path = dir.filePath(QStringLiteral("crisp_edge.png"));
  QVERIFY(writeImageFile(path, src));

  ImageService svc;
  QVERIFY(svc.loadImage(path));
  QVariantMap opts;
  opts[QStringLiteral("mattingMode")] = QStringLiteral("global");
  opts[QStringLiteral("keyColor")] = QStringLiteral("#ffffff");
  opts[QStringLiteral("mattingTolerance")] = 15;

  opts[QStringLiteral("mattingFeather")] = 0;
  svc.updatePreview(opts);
  const QImage crisp = svc.currentPreview(false);
  QCOMPARE(qAlpha(crisp.pixel(32, 64)), 255);
  QCOMPARE(qAlpha(crisp.pixel(31, 64)), 0);

  opts[QStringLiteral("mattingFeather")] = 25;
  svc.updatePreview(opts);
  const QImage feathered = svc.currentPreview(false);
  const int edgeAlpha = qAlpha(feathered.pixel(32, 64));
  QVERIFY2(edgeAlpha > 0 && edgeAlpha < 255, qPrintable(QStringLiteral("Expected feathered edge alpha, got %1").arg(edgeAlpha)));
  QCOMPARE(qAlpha(feathered.pixel(64, 64)), 255);
  QCOMPARE(qAlpha(feathered.pixel(10, 10)), 0);
}

void TestImageService::matting_smartBrushFollowsMultiColorStrokeAndStopsAtEdge() {
  // Left half blue, right half green (sharp edge at x=80), with top-right yellow
  // block inside green to test edge stopping.
  QImage src(160, 160, QImage::Format_ARGB32);
  {
    QPainter p(&src);
    p.fillRect(QRect(0, 0, 80, 160), QColor(35, 90, 210, 255));
    p.fillRect(QRect(80, 0, 80, 160), QColor(35, 190, 80, 255));
    p.fillRect(QRect(110, 40, 40, 40), QColor(245, 220, 30, 255));
  }
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString path = dir.filePath(QStringLiteral("smart_multi.png"));
  QVERIFY(writeImageFile(path, src));

  // Part A: Region box removes entire image; one smart Keep stroke drags from blue
  // to green (radiusNorm=0.08 => 12.8px radius, core radius ~3.5px). Both blue
  // start and green end must expand to the brush edge using local seeds, and
  // uniform dab geometry must stay circular (not a 45-degree diamond).
  ImageService svc;
  QVERIFY(svc.loadImage(path));
  QVariantMap opts;
  // "Off" means no matting at all: brush strokes only work with a mode selected.
  opts[QStringLiteral("mattingMode")] = QStringLiteral("global");
  opts[QStringLiteral("keyColor")] = QStringLiteral("#ffffff");
  opts[QStringLiteral("useRegionBox")] = true;
  opts[QStringLiteral("regionX")] = 0.0;
  opts[QStringLiteral("regionY")] = 0.0;
  opts[QStringLiteral("regionW")] = 0.01;
  opts[QStringLiteral("regionH")] = 0.01;
  opts[QStringLiteral("mattingTolerance")] = 22;
  svc.beginStroke(true, 0.25, 0.75, 0.08, true, 0.6);
  svc.addStrokePoint(0.60, 0.75);
  svc.updatePreview(opts);
  const QImage kept = svc.currentPreview(false);
  // Expanded inside brush radius (y=111 is 9px above stroke centerline y=120)
  QCOMPARE(qAlpha(kept.pixel(40, 111)), 255);
  QCOMPARE(qAlpha(kept.pixel(96, 111)), 255);
  // Outside the cursor circle (16px away > 12.8px radius) stays untouched
  QCOMPARE(qAlpha(kept.pixel(40, 104)), 0);

  // Part B: Smart Remove brush centered in green at x=98 with radius 19.2px
  // physically overlaps the yellow block (x>=110), yet must stop cleanly at x=110.
  ImageService svcRm;
  QVERIFY(svcRm.loadImage(path));
  QVariantMap rmOpts;
  rmOpts[QStringLiteral("mattingMode")] = QStringLiteral("global");
  rmOpts[QStringLiteral("keyColor")] = QStringLiteral("#ffffff");
  rmOpts[QStringLiteral("mattingTolerance")] = 22;
  svcRm.beginStroke(false, 98.0 / 160.0, 60.0 / 160.0, 0.12, true, 0.6);
  svcRm.updatePreview(rmOpts);
  const QImage removed = svcRm.currentPreview(false);
  QCOMPARE(qAlpha(removed.pixel(105, 60)), 0);   // green inside brush removed
  QCOMPARE(qAlpha(removed.pixel(113, 60)), 255); // yellow inside brush circle protected by edge!

  // Part C: Smart dab on a uniform region stays circular (Euclidean radius,
  // never a 45-degree Manhattan diamond or square bbox).
  QImage solid(160, 160, QImage::Format_ARGB32);
  solid.fill(QColor(40, 44, 52, 255));
  const QString solidPath = dir.filePath(QStringLiteral("smart_circle.png"));
  QVERIFY(writeImageFile(solidPath, solid));
  ImageService svcCircle;
  QVERIFY(svcCircle.loadImage(solidPath));
  svcCircle.beginStroke(false, 0.5, 0.5, 0.15, true, 0.6); // radius = 24px
  svcCircle.updatePreview(rmOpts);
  const QImage circle = svcCircle.currentPreview(false);
  QCOMPARE(qAlpha(circle.pixel(80 + 21, 80)), 0);      // L2 = 21 <= 24
  QCOMPARE(qAlpha(circle.pixel(80 + 15, 80 + 15)), 0); // L2 = 21.2 <= 24 (L1 = 30 > 24)
  QCOMPARE(qAlpha(circle.pixel(80 + 28, 80)), 255);    // outside 24px circle stays untouched
}

void TestImageService::matting_manualBrushDoesNotExpand() {
  QImage src(128, 128, QImage::Format_ARGB32);
  src.fill(QColor(40, 120, 220, 255));
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString path = dir.filePath(QStringLiteral("manual_brush.png"));
  QVERIFY(writeImageFile(path, src));

  ImageService svc;
  QVERIFY(svc.loadImage(path));
  svc.beginStroke(false, 0.5, 0.5, 0.05, false, 0.5);
  svc.updatePreview(QVariantMap{{QStringLiteral("mattingMode"), QStringLiteral("global")},
                                {QStringLiteral("keyColor"), QStringLiteral("#ffffff")}});
  const QImage out = svc.currentPreview(false);
  QCOMPARE(qAlpha(out.pixel(64, 64)), 0);
  // Same color 20 px away must remain completely untouched in manual mode.
  QCOMPARE(qAlpha(out.pixel(84, 64)), 255);
}

void TestImageService::matting_fineZoomedBrushNotOverClamped() {
  QImage src(1600, 1600, QImage::Format_ARGB32);
  src.fill(QColor(30, 140, 90, 255));
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString path = dir.filePath(QStringLiteral("fine_brush.png"));
  QVERIFY(writeImageFile(path, src));

  ImageService svc;
  QVERIFY(svc.loadImage(path));
  // radiusNorm=0.001 => 3.2px diameter on 1600px image (used to clamp to 0.005 = 16px).
  svc.beginStroke(false, 0.5, 0.5, 0.001, false, 0.5);
  QVariantMap opts{{QStringLiteral("mattingMode"), QStringLiteral("global")},
                   {QStringLiteral("keyColor"), QStringLiteral("#ffffff")}};
  opts[QStringLiteral("outputPath")] = dir.filePath(QStringLiteral("fine_brush_out.png"));
  opts[QStringLiteral("format")] = QStringLiteral("png");
  QVERIFY2(svc.exportImage(opts), qPrintable(svc.lastMessage()));
  const QImage out(opts.value(QStringLiteral("outputPath")).toString());
  QCOMPARE(qAlpha(out.pixel(800, 800)), 0);
  QCOMPARE(qAlpha(out.pixel(812, 800)), 255);
}

void TestImageService::export_atomicTempWriteLeavesNoPartials() {
  ImageService svc;
  QVERIFY(svc.loadImage(fixture("sample_image.png")));
  QTemporaryDir dir;
  QVERIFY(dir.isValid());

  QVERIFY2(svc.exportImage(QVariantMap{{QStringLiteral("outputPath"), dir.filePath(QStringLiteral("atomic.png"))},
                                       {QStringLiteral("format"), QStringLiteral("png")}}),
           qPrintable(svc.lastMessage()));
  QVERIFY(QFileInfo(dir.filePath(QStringLiteral("atomic.png"))).size() > 0);

  QVERIFY2(svc.exportImage(QVariantMap{{QStringLiteral("outputPath"), dir.filePath(QStringLiteral("atomic.ico"))},
                                       {QStringLiteral("format"), QStringLiteral("ico")},
                                       {QStringLiteral("icoSizes"), QVariantList{16, 32}}}),
           qPrintable(svc.lastMessage()));
  QVERIFY(!parseIco(dir.filePath(QStringLiteral("atomic.ico"))).isEmpty());

  QStringList expected = {QStringLiteral("atomic.png"), QStringLiteral("atomic.ico")};
  if (ffmpegHasEncoder(QStringLiteral("tiff"))) {
    QVERIFY2(svc.exportImage(QVariantMap{{QStringLiteral("outputPath"), dir.filePath(QStringLiteral("atomic.tiff"))},
                                         {QStringLiteral("format"), QStringLiteral("tiff")}}),
             qPrintable(svc.lastMessage()));
    QVERIFY(QFileInfo(dir.filePath(QStringLiteral("atomic.tiff"))).size() > 0);
    expected << QStringLiteral("atomic.tiff");
  }

  const QStringList leftovers = QDir(dir.path())
                                    .entryList(QStringList{QStringLiteral(".ffchan_*")},
                                               QDir::Files | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
  QVERIFY2(leftovers.isEmpty(), qPrintable(leftovers.join(QStringLiteral(", "))));

  const QStringList files =
      QDir(dir.path()).entryList(QDir::Files | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
  for (const QString &name : files) {
    QVERIFY2(expected.contains(name), qPrintable(QStringLiteral("意外文件: %1").arg(name)));
  }
}

void TestImageService::export_preservesTargetOnFailure() {
  ImageService svc;
  QVERIFY(svc.loadImage(fixture("sample_image.png")));
  QTemporaryDir dir;
  QVERIFY(dir.isValid());

  // A directory at the output path makes the final atomic rename fail; the
  // pre-existing user content must stay untouched and the message must be set.
  const QString blocked = dir.filePath(QStringLiteral("blocked.png"));
  QVERIFY(QDir().mkpath(blocked));
  QFile marker(QDir(blocked).filePath(QStringLiteral("marker.txt")));
  QVERIFY(marker.open(QIODevice::WriteOnly));
  marker.write("keep-me");
  marker.close();

  QVERIFY(!svc.exportImage(
      QVariantMap{{QStringLiteral("outputPath"), blocked}, {QStringLiteral("format"), QStringLiteral("png")}}));
  QVERIFY(!svc.lastSuccess());
  QVERIFY2(!svc.lastMessage().isEmpty(), "失败导出没有错误信息");
  QVERIFY(QFileInfo(blocked).isDir());
  QVERIFY(QFile::exists(QDir(blocked).filePath(QStringLiteral("marker.txt"))));

  if (ffmpegHasEncoder(QStringLiteral("tiff"))) {
    const QString blockedTiff = dir.filePath(QStringLiteral("blocked.tiff"));
    QVERIFY(QDir().mkpath(blockedTiff));
    QVERIFY(!svc.exportImage(
        QVariantMap{{QStringLiteral("outputPath"), blockedTiff}, {QStringLiteral("format"), QStringLiteral("tiff")}}));
    QVERIFY2(!svc.lastMessage().isEmpty(), "FFmpeg 导出失败没有错误信息");
    QVERIFY(QFileInfo(blockedTiff).isDir());
  }

  const QStringList leftovers = QDir(dir.path())
                                    .entryList(QStringList{QStringLiteral(".ffchan_*")},
                                               QDir::Files | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
  QVERIFY2(leftovers.isEmpty(), qPrintable(leftovers.join(QStringLiteral(", "))));
}

void TestImageService::export_rejectsAbsurdTargetDimensions() {
  ImageService svc;
  QVERIFY(svc.loadImage(fixture("sample_image.png")));
  QTemporaryDir dir;
  QVERIFY(dir.isValid());

  struct Case {
    int width;
    int height;
    bool expectOk;
  };
  const QList<Case> cases = {
      {100000, 100000, false},
      {16384, 16384, false},
      {20000, 20000, false},
      {100000, 1, true},
  };
  for (const Case &c : cases) {
    const QString out = dir.filePath(QStringLiteral("dim_%1x%2.png").arg(c.width).arg(c.height));
    QVariantMap opts;
    opts[QStringLiteral("outputPath")] = out;
    opts[QStringLiteral("format")] = QStringLiteral("png");
    opts[QStringLiteral("width")] = c.width;
    opts[QStringLiteral("height")] = c.height;
    QElapsedTimer timer;
    timer.start();
    const bool ok = svc.exportImage(opts);
    const qint64 elapsed = timer.elapsed();
    if (c.expectOk) {
      QVERIFY2(ok,
               qPrintable(QStringLiteral("%1x%2 应允许导出: %3").arg(c.width).arg(c.height).arg(svc.lastMessage())));
      QVERIFY(svc.lastSuccess());
      const QImage image(out);
      QVERIFY(!image.isNull());
      QCOMPARE(image.size(), QSize(c.width, c.height));
    } else {
      QVERIFY2(!ok, qPrintable(QStringLiteral("%1x%2 荒谬尺寸不应导出成功").arg(c.width).arg(c.height)));
      QVERIFY(!svc.lastSuccess());
      QVERIFY2(!svc.lastMessage().isEmpty(), "尺寸拒绝没有错误信息");
      QVERIFY2(svc.lastMessage().contains(QStringLiteral("尺寸")), qPrintable(svc.lastMessage()));
      QVERIFY(!QFileInfo::exists(out));
      QVERIFY2(elapsed < 5000, "荒谬尺寸在分配巨图后才被拒绝");
    }
  }
}

QTEST_MAIN(TestImageService)
#include "tst_image_service.moc"
