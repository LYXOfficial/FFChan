// Conversion-only mode for >144 MP sources.
//
// The editable budget is overridden to a tiny value so the mode can be tested
// with 640x480 fixtures instead of allocating a real 144 MP bitmap. The
// contract is:
//   * large sources load only a bounded preview and report largeSource;
//   * edit parameters are ignored (no crop/rotate/matting/filters/color);
//   * export runs through FFmpeg and honours the output-size controls;
//   * the absolute pixel ceiling still rejects absurd headers.
#include "services/ImageService.h"
#include "support/ffchan_test.h"

#include <QFile>
#include <QImage>
#include <QImageReader>
#include <QPainter>
#include <QTemporaryDir>
#include <QtTest>

using namespace FFChan;

namespace {

QString writeFixturePng(const QString &path, const QSize &size) {
  QImage img(size, QImage::Format_ARGB32);
  img.fill(QColor(40, 120, 200));
  QPainter painter(&img);
  painter.fillRect(QRect(0, 0, size.width() / 2, size.height() / 2), QColor(220, 90, 40));
  painter.fillRect(QRect(size.width() / 2, 0, size.width() / 2, size.height() / 2), QColor(60, 190, 100));
  painter.end();
  return img.save(path, "PNG") ? path : QString();
}

} // namespace

class TestImageLarge : public QObject {
  Q_OBJECT

private slots:
  void cleanup() {
    qunsetenv("FFCHAN_MAX_EDITABLE_PIXELS");
    qunsetenv("FFCHAN_MAX_SOURCE_PIXELS");
  }

  void largeSourceRetainsOnlyBoundedPreview() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString src = writeFixturePng(dir.filePath(QStringLiteral("large.png")), QSize(640, 480));
    QVERIFY(!src.isEmpty());

    qputenv("FFCHAN_MAX_EDITABLE_PIXELS", "1000");
    ImageService svc;
    QVERIFY2(svc.loadImage(src), qPrintable(svc.lastMessage()));
    QVERIFY(svc.largeSource());
    QCOMPARE(svc.sourceWidth(), 640);
    QCOMPARE(svc.sourceHeight(), 480);
    QCOMPARE(svc.currentPreview(true).size(), QSize(640, 480));
    QVERIFY(svc.sourceInfo().value(QStringLiteral("largeSource")).toBool());
    QVERIFY(!svc.loadWarning().isEmpty());
    QVERIFY(svc.isLargeImage(src));

    // updatePreview ignores crop/color/free-angle edits, while quarter-turn
    // ±90°/180° rotation and H/V flip update the bounded preview cleanly.
    const QSize before = svc.currentPreview(false).size();
    svc.updatePreview(QVariantMap{{QStringLiteral("rotateDeg"), 45.0},
                                  {QStringLiteral("cropEnabled"), true},
                                  {QStringLiteral("cropW"), 0.5},
                                  {QStringLiteral("brightness"), 80}});
    QCOMPARE(svc.currentPreview(false).size(), before);

    svc.updatePreview(QVariantMap{{QStringLiteral("rotateDeg"), 90.0},
                                  {QStringLiteral("flipH"), true},
                                  {QStringLiteral("cropEnabled"), true},
                                  {QStringLiteral("cropW"), 0.5}});
    QCOMPARE(svc.currentPreview(false).size(), QSize(480, 640));
  }

  void largeExportIgnoresEditsAndResizes() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString src = writeFixturePng(dir.filePath(QStringLiteral("large.png")), QSize(640, 480));
    const QString out = dir.filePath(QStringLiteral("resized.png"));

    qputenv("FFCHAN_MAX_EDITABLE_PIXELS", "1000");
    ImageService svc;
    QVERIFY2(svc.loadImage(src), qPrintable(svc.lastMessage()));
    QVERIFY(svc.largeSource());

    QVariantMap opts;
    opts[QStringLiteral("inputPath")] = src;
    opts[QStringLiteral("outputPath")] = out;
    opts[QStringLiteral("format")] = QStringLiteral("png");
    opts[QStringLiteral("scaleMode")] = QStringLiteral("exact");
    opts[QStringLiteral("width")] = 320;
    opts[QStringLiteral("height")] = 0;
    opts[QStringLiteral("scaleAlgo")] = QStringLiteral("lanczos");
    // Deliberately hostile edit parameters (including non-90 free angle): they must be ignored.
    opts[QStringLiteral("cropEnabled")] = true;
    opts[QStringLiteral("cropW")] = 0.25;
    opts[QStringLiteral("cropH")] = 0.25;
    opts[QStringLiteral("rotateDeg")] = 45.0;
    opts[QStringLiteral("mattingMode")] = QStringLiteral("global");
    opts[QStringLiteral("filterPreset")] = QStringLiteral("invert");

    const QStringList args = svc.largeExportArguments(opts);
    QVERIFY(!args.isEmpty());
    const QString joined = args.join(QLatin1Char(' '));
    QVERIFY2(joined.contains(QStringLiteral("scale=320:240")), qPrintable(joined));
    QVERIFY2(joined.contains(QStringLiteral("flags=lanczos")), qPrintable(joined));
    QVERIFY(!joined.contains(QStringLiteral("transpose")));
    QVERIFY(!joined.contains(QStringLiteral("crop")));

    QVERIFY2(svc.exportImage(opts), qPrintable(svc.lastMessage()));
    QImageReader reader(out);
    QCOMPARE(reader.size(), QSize(320, 240));
    QVERIFY(!reader.read().isNull());
  }

  void largeExportSupportsQuarterRotateAndFlip() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString src = writeFixturePng(dir.filePath(QStringLiteral("large.png")), QSize(640, 480));

    qputenv("FFCHAN_MAX_EDITABLE_PIXELS", "1000");
    ImageService svc;
    QVERIFY2(svc.loadImage(src), qPrintable(svc.lastMessage()));

    // +90deg with width=240, height=0 must orient to 480x640 first, then scale to 240x320.
    const QString out90 = dir.filePath(QStringLiteral("rot90.png"));
    QVariantMap opts90;
    opts90[QStringLiteral("inputPath")] = src;
    opts90[QStringLiteral("outputPath")] = out90;
    opts90[QStringLiteral("format")] = QStringLiteral("png");
    opts90[QStringLiteral("rotateDeg")] = 90.0;
    opts90[QStringLiteral("width")] = 240;
    opts90[QStringLiteral("height")] = 0;
    const QStringList args90 = svc.largeExportArguments(opts90);
    const QString joined90 = args90.join(QLatin1Char(' '));
    QVERIFY2(joined90.contains(QStringLiteral("transpose=1")), qPrintable(joined90));
    QVERIFY2(joined90.contains(QStringLiteral("scale=240:320")), qPrintable(joined90));
    QVERIFY2(svc.exportImage(opts90), qPrintable(svc.lastMessage()));
    const QImage img90(out90);
    QCOMPARE(img90.size(), QSize(240, 320));
    // Source TL (red-orange) moves to TR after +90deg.
    QVERIFY(img90.pixelColor(200, 30).red() > 180 && img90.pixelColor(200, 30).green() < 130);

    // -90deg swaps dimensions to 480x640 and moves source TR (green) to TL.
    const QString outM90 = dir.filePath(QStringLiteral("rotm90.png"));
    QVariantMap optsM90;
    optsM90[QStringLiteral("inputPath")] = src;
    optsM90[QStringLiteral("outputPath")] = outM90;
    optsM90[QStringLiteral("format")] = QStringLiteral("png");
    optsM90[QStringLiteral("rotateDeg")] = -90.0;
    QVERIFY2(svc.exportImage(optsM90), qPrintable(svc.lastMessage()));
    const QImage imgM90(outM90);
    QCOMPARE(imgM90.size(), QSize(480, 640));
    QVERIFY(imgM90.pixelColor(40, 40).green() > 150);

    // 180deg keeps 640x480 and moves source TL (red-orange) to BR.
    const QString out180 = dir.filePath(QStringLiteral("rot180.png"));
    QVariantMap opts180;
    opts180[QStringLiteral("inputPath")] = src;
    opts180[QStringLiteral("outputPath")] = out180;
    opts180[QStringLiteral("format")] = QStringLiteral("png");
    opts180[QStringLiteral("rotateDeg")] = 180.0;
    QVERIFY2(svc.exportImage(opts180), qPrintable(svc.lastMessage()));
    const QImage img180(out180);
    QCOMPARE(img180.size(), QSize(640, 480));
    QVERIFY(img180.pixelColor(600, 440).red() > 180);

    // flipH swaps source TL (red-orange) and TR (green).
    const QString outFlip = dir.filePath(QStringLiteral("fliph.png"));
    QVariantMap optsFlip;
    optsFlip[QStringLiteral("inputPath")] = src;
    optsFlip[QStringLiteral("outputPath")] = outFlip;
    optsFlip[QStringLiteral("format")] = QStringLiteral("png");
    optsFlip[QStringLiteral("flipH")] = true;
    QVERIFY2(svc.exportImage(optsFlip), qPrintable(svc.lastMessage()));
    const QImage imgFlip(outFlip);
    QCOMPARE(imgFlip.size(), QSize(640, 480));
    QVERIFY(imgFlip.pixelColor(40, 40).green() > 150);
  }

  void largeTransparentSourceFlattensOntoFillColor() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString src = dir.filePath(QStringLiteral("transparent.png"));
    const QString out = dir.filePath(QStringLiteral("flattened.jpg"));
    {
      QImage img(640, 480, QImage::Format_ARGB32);
      img.fill(Qt::transparent);
      QPainter painter(&img);
      painter.fillRect(QRect(240, 160, 160, 160), QColor(220, 30, 30));
      painter.end();
      QVERIFY(img.save(src, "PNG"));
    }

    qputenv("FFCHAN_MAX_EDITABLE_PIXELS", "1000");
    ImageService svc;
    QVERIFY2(svc.loadImage(src), qPrintable(svc.lastMessage()));

    QVariantMap opts;
    opts[QStringLiteral("inputPath")] = src;
    opts[QStringLiteral("outputPath")] = out;
    opts[QStringLiteral("format")] = QStringLiteral("jpg");
    opts[QStringLiteral("quality")] = 95;
    opts[QStringLiteral("flattenAlpha")] = true;
    opts[QStringLiteral("alphaFillMode")] = QStringLiteral("color");
    opts[QStringLiteral("alphaFillColor")] = QStringLiteral("#00ff00");

    QVERIFY2(svc.exportImage(opts), qPrintable(svc.lastMessage()));
    const QImage jpg = QImage(out);
    QVERIFY(!jpg.isNull());
    const QColor corner = jpg.pixelColor(4, 4);
    QVERIFY2(corner.green() > 180 && corner.red() < 90 && corner.blue() < 90,
             qPrintable(QStringLiteral("alpha fill not applied: %1,%2,%3")
                            .arg(corner.red())
                            .arg(corner.green())
                            .arg(corner.blue())));
  }

  void largeTransparentSourceFlattensCheckerboard() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString src = dir.filePath(QStringLiteral("transparent.png"));
    const QString out = dir.filePath(QStringLiteral("checker.png"));
    {
      QImage img(640, 480, QImage::Format_ARGB32);
      img.fill(Qt::transparent);
      QVERIFY(img.save(src, "PNG"));
    }

    qputenv("FFCHAN_MAX_EDITABLE_PIXELS", "1000");
    ImageService svc;
    QVERIFY2(svc.loadImage(src), qPrintable(svc.lastMessage()));

    QVariantMap opts;
    opts[QStringLiteral("inputPath")] = src;
    opts[QStringLiteral("outputPath")] = out;
    opts[QStringLiteral("format")] = QStringLiteral("png");
    opts[QStringLiteral("pngColorMode")] = QStringLiteral("rgb24");
    opts[QStringLiteral("flattenAlpha")] = true;
    opts[QStringLiteral("alphaFillMode")] = QStringLiteral("checker");

    QVERIFY2(svc.exportImage(opts), qPrintable(svc.lastMessage()));
    const QImage png = QImage(out);
    QVERIFY(!png.isNull());
    // 640x480 -> step = max(8, 480/40) = 12. Sample two adjacent cells.
    const QColor a = png.pixelColor(2, 2);
    const QColor b = png.pixelColor(14, 2);
    const QColor light = a.red() >= b.red() ? a : b;
    const QColor grey = a.red() >= b.red() ? b : a;
    QVERIFY2(light.red() > 240 && light.green() > 240 && light.blue() > 240,
             qPrintable(QStringLiteral("checker light cell: %1,%2,%3")
                            .arg(light.red())
                            .arg(light.green())
                            .arg(light.blue())));
    QVERIFY2(grey.red() < 245 && grey.red() > 195 && grey.blue() > 205 && grey.blue() < 245,
             qPrintable(QStringLiteral("checker grey cell: %1,%2,%3")
                            .arg(grey.red())
                            .arg(grey.green())
                            .arg(grey.blue())));
  }

  void largeExportJpegUsesFfmpeg() {    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString src = writeFixturePng(dir.filePath(QStringLiteral("large.png")), QSize(640, 480));
    const QString out = dir.filePath(QStringLiteral("converted.jpg"));

    qputenv("FFCHAN_MAX_EDITABLE_PIXELS", "1000");
    ImageService svc;
    QVERIFY2(svc.loadImage(src), qPrintable(svc.lastMessage()));

    QVariantMap opts;
    opts[QStringLiteral("inputPath")] = src;
    opts[QStringLiteral("outputPath")] = out;
    opts[QStringLiteral("format")] = QStringLiteral("jpg");
    opts[QStringLiteral("quality")] = 88;
    opts[QStringLiteral("scaleMode")] = QStringLiteral("maxLongEdge");
    opts[QStringLiteral("maxLongEdge")] = 320;

    QVERIFY2(svc.exportImage(opts), qPrintable(svc.lastMessage()));
    QImageReader reader(out);
    QCOMPARE(reader.size(), QSize(320, 240));
    QVERIFY(!reader.read().isNull());
  }

  void largeIcoUsesBoundedPreview() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString src = writeFixturePng(dir.filePath(QStringLiteral("large.png")), QSize(640, 480));
    const QString out = dir.filePath(QStringLiteral("icon.ico"));

    qputenv("FFCHAN_MAX_EDITABLE_PIXELS", "1000");
    ImageService svc;
    QVERIFY2(svc.loadImage(src), qPrintable(svc.lastMessage()));

    QVariantMap opts;
    opts[QStringLiteral("inputPath")] = src;
    opts[QStringLiteral("outputPath")] = out;
    opts[QStringLiteral("format")] = QStringLiteral("ico");
    opts[QStringLiteral("icoSizes")] = QVariantList{16, 32, 48};
    opts[QStringLiteral("scaleAlgo")] = QStringLiteral("lanczos");

    QVERIFY2(svc.exportImage(opts), qPrintable(svc.lastMessage()));
    QFile file(out);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QByteArray header = file.read(6);
    QCOMPARE(header.size(), 6);
    QCOMPARE(static_cast<quint8>(header.at(0)), quint8(0));
    QCOMPARE(static_cast<quint8>(header.at(1)), quint8(0));
    QCOMPARE(static_cast<quint8>(header.at(2)), quint8(1));
    const int count = static_cast<quint8>(header.at(4)) | (static_cast<quint8>(header.at(5)) << 8);
    QCOMPARE(count, 3);
  }

  void absoluteBudgetStillRejectsHugeHeaders() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString src = writeFixturePng(dir.filePath(QStringLiteral("huge.png")), QSize(640, 480));

    qputenv("FFCHAN_MAX_SOURCE_PIXELS", "1000");
    ImageService svc;
    QVERIFY(!svc.loadImage(src));
    QVERIFY(!svc.largeSource());
    QVERIFY2(svc.lastMessage().contains(QStringLiteral("超过")), qPrintable(svc.lastMessage()));
  }

  void normalSourceKeepsFullEditingPath() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString src = writeFixturePng(dir.filePath(QStringLiteral("normal.png")), QSize(640, 480));
    const QString out = dir.filePath(QStringLiteral("rotated.png"));

    ImageService svc;
    QVERIFY2(svc.loadImage(src), qPrintable(svc.lastMessage()));
    QVERIFY(!svc.largeSource());
    QCOMPARE(svc.sourceWidth(), 640);
    QVERIFY(!svc.loadWarning().contains(QStringLiteral("超大图片")));

    QVariantMap opts;
    opts[QStringLiteral("inputPath")] = src;
    opts[QStringLiteral("outputPath")] = out;
    opts[QStringLiteral("format")] = QStringLiteral("png");
    opts[QStringLiteral("rotateDeg")] = 90.0;
    opts[QStringLiteral("scaleMode")] = QStringLiteral("exact");

    QVERIFY2(svc.exportImage(opts), qPrintable(svc.lastMessage()));
    QImageReader reader(out);
    QCOMPARE(reader.size(), QSize(480, 640));
  }
};

QTEST_MAIN(TestImageLarge)
#include "tst_image_large.moc"
