#include "core/Localization.h"
#include "services/document/DocumentCompose.h"
#include "services/document/DocumentInternals.h"
#include "services/document/DocumentPdfMetadata.h"
#include "services/image/ImageContainer.h"
#include "services/image/ImageInternal.h"

#include <QDir>
#include <QFileInfo>
#include <QFont>
#include <QImageReader>
#include <QMarginsF>
#include <QPageLayout>
#include <QPaintDevice>
#include <QPainter>
#include <QPdfWriter>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QTransform>
#include <QtMath>

#include <cmath>
#include <memory>

#ifdef FFCHAN_HAS_QT_PDF
#include <QPdfDocument>
#endif

namespace FFChan {
namespace document {

namespace {

constexpr double kPtPerMm = 72.0 / 25.4;

double clampOr(double value, double lo, double hi, double fallback) {
  if (!std::isfinite(value))
    return fallback;
  return qBound(lo, value, hi);
}

int clampIntOr(double value, int lo, int hi, int fallback) {
  if (!std::isfinite(value))
    return fallback;
  return qBound(lo, static_cast<int>(qRound(value)), hi);
}

QString optString(const QVariantMap &opts, const char *key, const QString &fallback) {
  const QVariant value = opts.value(QLatin1String(key));
  if (!value.isValid())
    return fallback;
  const QString text = value.toString().trimmed().toLower();
  return text.isEmpty() ? fallback : text;
}

int normalizedRotation(double degrees) {
  const int d = static_cast<int>(qRound(degrees)) % 360;
  const int positive = (d + 360) % 360;
  // Snap to the four right angles so a stray value can never shear the page.
  return ((positive + 45) / 90 * 90) % 360;
}

} // namespace

double composeMmToPt(double mm) { return mm * kPtPerMm; }

ComposeOptions parseComposeOptions(const QVariantMap &opts) {
  ComposeOptions o;
  o.paperId = optString(opts, "paper", o.paperId);
  o.orientation = optString(opts, "orientation", o.orientation);
  o.fit = optString(opts, "fit", o.fit);
  o.order = optString(opts, "order", o.order);
  o.labels = optString(opts, "labels", o.labels);
  o.customWidthMm = clampOr(opts.value(QStringLiteral("customWidthMm"), o.customWidthMm).toDouble(), 20.0, 5000.0,
                            o.customWidthMm);
  o.customHeightMm = clampOr(opts.value(QStringLiteral("customHeightMm"), o.customHeightMm).toDouble(), 20.0, 5000.0,
                             o.customHeightMm);
  o.marginMm = clampOr(opts.value(QStringLiteral("marginMm"), o.marginMm).toDouble(), 0.0, 120.0, o.marginMm);
  o.gapMm = clampOr(opts.value(QStringLiteral("gapMm"), o.gapMm).toDouble(), 0.0, 60.0, o.gapMm);
  o.dpi = clampOr(opts.value(QStringLiteral("dpi"), o.dpi).toDouble(), 36.0, 1200.0, o.dpi);
  o.maxDpi = clampOr(opts.value(QStringLiteral("maxDpi"), o.maxDpi).toDouble(), 0.0, 1200.0, o.maxDpi);
  o.trimThreshold = clampIntOr(opts.value(QStringLiteral("trimThreshold"), o.trimThreshold).toDouble(), 16, 255,
                               o.trimThreshold);
  o.rotation = normalizedRotation(opts.value(QStringLiteral("rotation"), o.rotation).toDouble());
  o.cols = clampIntOr(opts.value(QStringLiteral("cols"), o.cols).toDouble(), 1, 12, o.cols);
  o.rows = clampIntOr(opts.value(QStringLiteral("rows"), o.rows).toDouble(), 0, 12, o.rows);
  o.upscale = opts.value(QStringLiteral("upscale"), o.upscale).toBool();
  o.uniformScale = opts.value(QStringLiteral("uniformScale"), o.uniformScale).toBool();
  o.autoRotate = opts.value(QStringLiteral("autoRotate"), o.autoRotate).toBool();
  o.trimWhite = opts.value(QStringLiteral("trimWhite"), o.trimWhite).toBool();
  o.pageNumbers = opts.value(QStringLiteral("pageNumbers"), o.pageNumbers).toBool();
  o.cellBorder = opts.value(QStringLiteral("cellBorder"), o.cellBorder).toBool();
  o.headerText = opts.value(QStringLiteral("headerText")).toString().trimmed().left(200);

  const QVariant rotations = opts.value(QStringLiteral("rotations"));
  if (rotations.canConvert<QVariantList>()) {
    const QVariantList list = rotations.toList();
    o.rotations.reserve(list.size());
    for (const QVariant &item : list)
      o.rotations.append(normalizedRotation(item.toDouble()));
  }
  return o;
}

bool isComposeImageExt(const QString &ext) {
  static const QStringList images = composeImageExtensions();
  return images.contains(ext.toLower());
}

int composeRotationForInput(const ComposeOptions &opts, int index) {
  const int extra = (index >= 0 && index < opts.rotations.size()) ? opts.rotations.at(index) : 0;
  return opts.rotation + extra;
}

QSize composeDeclaredImageSize(const QString &path) {
  QImageReader reader(path);
  reader.setAutoTransform(false);
  QSize declared = reader.size();
  if (declared.isValid() && declared.width() > 0 && declared.height() > 0) {
    if (reader.transformation().testFlag(QImageIOHandler::TransformationRotate90))
      declared.transpose();
    return declared;
  }
  QImage img;
  QString err;
  return decodeComposeImage(path, img, err) ? img.size() : QSize();
}

QStringList composeImageExtensions() {
  static const QStringList images = {
      "png",  "jpg", "jpeg", "jpe", "jfif", "webp", "bmp",  "gif",  "tif",  "tiff", "ico", "tga",  "ppm",
      "pgm",  "pbm", "xbm",  "xpm", "svg",  "svgz", "avif", "heic", "heif", "hif", "livp", "pvt", "jxl",  "jp2", "j2k",  "qoi",
      "exr",  "hdr", "psd",  "dds", "pnm",  "pfm",  "apng", "mng",  "jng",  "sgi",  "ras",  "im1",  "im8"};
  return images;
}

QPageSize composePageSize(const ComposeOptions &opts, QString &errorOut) {
  struct NamedPaper {
    const char *id;
    QPageSize::PageSizeId size;
  };
  static const NamedPaper named[] = {
      {"a3", QPageSize::A3},           {"a4", QPageSize::A4},       {"a5", QPageSize::A5},
      {"a6", QPageSize::A6},           {"b4", QPageSize::B4},       {"b5", QPageSize::B5},
      {"letter", QPageSize::Letter},   {"legal", QPageSize::Legal}, {"tabloid", QPageSize::Tabloid},
      {"executive", QPageSize::Executive},
  };
  for (const NamedPaper &paper : named) {
    if (opts.paperId == QLatin1String(paper.id))
      return QPageSize(paper.size);
  }
  if (opts.paperId == QLatin1String("custom") || opts.paperId == QLatin1String("image")) {
    // ExactMatch: a custom sheet must keep the millimetres the user typed
    // instead of being snapped to the closest standard size.
    return QPageSize(QSizeF(opts.customWidthMm, opts.customHeightMm), QPageSize::Millimeter,
                     QStringLiteral("Custom"), QPageSize::ExactMatch);
  }
  errorOut = localizeText(QStringLiteral("不支持的纸张尺寸: %1")).arg(opts.paperId);
  return QPageSize(QPageSize::A4);
}

QSizeF composePagePt(const QPageSize &size, bool landscape) {
  QSizeF pt = size.size(QPageSize::Point);
  if (landscape)
    pt.transpose();
  if (pt.width() < 1.0 || pt.height() < 1.0)
    pt = QSizeF(595.0, 842.0);
  return pt;
}

QImage composeFlattenOnWhite(const QImage &img) {
  if (img.isNull())
    return img;
  if (!img.hasAlphaChannel())
    return img.format() == QImage::Format_RGB32 ? img : img.convertToFormat(QImage::Format_RGB32);
  QImage flat(img.size(), QImage::Format_RGB32);
  if (flat.isNull())
    return img.convertToFormat(QImage::Format_RGB32);
  flat.fill(Qt::white);
  QPainter painter(&flat);
  painter.drawImage(0, 0, img);
  painter.end();
  return flat;
}

bool decodeComposeImage(const QString &path, QImage &out, QString &errorOut) {
  out = QImage();
  if (path.isEmpty() || !QFileInfo::exists(path)) {
    errorOut = localizeText(QStringLiteral("图片文件不存在"));
    return false;
  }

  // Qt's default 256 MiB allocation limit rejects valid 72-160 MP inputs even
  // though they are inside kComposeMaxSourcePixels. The image page raises the
  // same process-wide limit on load; compose has to do it too, otherwise the
  // accepted size drifts with whether the user opened the Pictures page first.
  image_detail::ensureProcessImageAllocationLimit();

  std::unique_ptr<QTemporaryFile> liveTemp;
  const QString effectivePath = image_detail::resolveImageInputFile(path, liveTemp, nullptr, &errorOut);
  if (effectivePath.isEmpty())
    return false;

  QImageReader reader(effectivePath);
  reader.setAutoTransform(true); // EXIF orientation
  const QSize declared = reader.size();
  const bool declaredValid = declared.isValid() && declared.width() > 0 && declared.height() > 0;
  if (declaredValid && static_cast<qint64>(declared.width()) * declared.height() > kComposeMaxSourcePixels) {
    errorOut = localizeText(QStringLiteral("图片尺寸过大（%1×%2），超过 %3的处理上限"))
                   .arg(declared.width())
                   .arg(declared.height())
                   .arg(image_detail::formatPixelLabel(kComposeMaxSourcePixels));
    return false;
  }

  QImage img = reader.read();
  if (img.isNull()) {
    // Formats Qt cannot decode (AVIF / HEIC / EXR / QOI / JP2 ...) go through FFmpeg.
    QTemporaryFile tmp(QDir::tempPath() + QStringLiteral("/ffchan_compose_XXXXXX.png"));
    if (tmp.open()) {
      const QString tmpName = tmp.fileName();
      tmp.close();
      QProcess proc;
      proc.start(resolvedFFmpegPath(),
                 QStringList() << QStringLiteral("-y") << QStringLiteral("-i") << effectivePath
                               << QStringLiteral("-frames:v") << QStringLiteral("1") << tmpName);
      if (proc.waitForFinished(20000) && proc.exitCode() == 0)
        img.load(tmpName);
    }
  }
  if (img.isNull()) {
    errorOut = localizeText(QStringLiteral("无法解码该图片文件"));
    return false;
  }
  if (static_cast<qint64>(img.width()) * img.height() > kComposeMaxSourcePixels) {
    errorOut = localizeText(QStringLiteral("图片尺寸过大（%1×%2），超过 %3的处理上限"))
                   .arg(img.width())
                   .arg(img.height())
                   .arg(image_detail::formatPixelLabel(kComposeMaxSourcePixels));
    return false;
  }
  out = composeFlattenOnWhite(img);
  return !out.isNull();
}

bool composeOutputCollidesWithInput(const QStringList &inputPaths, const QString &outputPath) {
  if (outputPath.isEmpty())
    return false;
  const auto normalized = [](const QString &path) {
    if (path.isEmpty())
      return QString();
    const QFileInfo info(path);
    QString resolved = info.exists() ? info.canonicalFilePath() : QString();
    if (resolved.isEmpty())
      resolved = QDir::cleanPath(info.absoluteFilePath());
    if (resolved.isEmpty())
      resolved = QDir::cleanPath(path);
#if defined(Q_OS_WIN)
    resolved = resolved.toLower();
#endif
    return resolved;
  };
  const QString out = normalized(outputPath);
  if (out.isEmpty())
    return false;
  for (const QString &input : inputPaths) {
    if (normalized(input) == out)
      return true;
  }
  return false;
}

QImage composeRotate(const QImage &img, int degrees) {
  const int d = ((degrees % 360) + 360) % 360;
  if (d == 0 || img.isNull())
    return img;
  QTransform transform;
  transform.rotate(d);
  // transformed() grows the bounding box, so a 90/270 turn swaps the axes.
  QImage out = img.transformed(transform, Qt::SmoothTransformation);
  return out.format() == QImage::Format_RGB32 ? out : out.convertToFormat(QImage::Format_RGB32);
}

QRect composeTrimRect(const QImage &img, int threshold) {
  if (img.isNull())
    return QRect();
  const QImage src = img.format() == QImage::Format_RGB32 ? img : img.convertToFormat(QImage::Format_RGB32);
  if (src.isNull())
    return QRect();
  const int w = src.width();
  const int h = src.height();
  const int th = qBound(1, threshold, 255);
  auto isInk = [th](QRgb c) { return qRed(c) < th || qGreen(c) < th || qBlue(c) < th; };
  auto rowHasInk = [&](int y) {
    const QRgb *line = reinterpret_cast<const QRgb *>(src.constScanLine(y));
    for (int x = 0; x < w; ++x) {
      if (isInk(line[x]))
        return true;
    }
    return false;
  };
  auto colHasInk = [&](int x, int y0, int y1) {
    for (int y = y0; y <= y1; ++y) {
      const QRgb *line = reinterpret_cast<const QRgb *>(src.constScanLine(y));
      if (isInk(line[x]))
        return true;
    }
    return false;
  };

  int top = 0;
  while (top < h && !rowHasInk(top))
    ++top;
  if (top >= h)
    return QRect(0, 0, w, h); // blank page: keep it whole instead of collapsing to nothing
  int bottom = h - 1;
  while (bottom > top && !rowHasInk(bottom))
    --bottom;
  int left = 0;
  while (left < w && !colHasInk(left, top, bottom))
    ++left;
  int right = w - 1;
  while (right > left && !colHasInk(right, top, bottom))
    --right;

  // A couple of pixels of padding keeps anti-aliased edges from being shaved off.
  const int pad = 2;
  const QRect ink(left, top, right - left + 1, bottom - top + 1);
  return ink.adjusted(-pad, -pad, pad, pad).intersected(QRect(0, 0, w, h));
}

QImage composeDownscale(const QImage &img, const QSize &maxPx) {
  if (img.isNull() || maxPx.width() <= 0 || maxPx.height() <= 0)
    return img;
  if (img.width() <= maxPx.width() && img.height() <= maxPx.height())
    return img;
  return img.scaled(maxPx, Qt::KeepAspectRatio, Qt::SmoothTransformation);
}

bool composeRotateFitsBetter(const QSizeF &naturalPt, const QSizeF &boxPt) {
  if (naturalPt.width() <= 0.0 || naturalPt.height() <= 0.0 || boxPt.width() <= 0.0 || boxPt.height() <= 0.0)
    return false;
  const double straight = qMin(boxPt.width() / naturalPt.width(), boxPt.height() / naturalPt.height());
  const double turned = qMin(boxPt.width() / naturalPt.height(), boxPt.height() / naturalPt.width());
  return turned > straight * 1.0001;
}

QRectF composeFitRect(const QRectF &box, const QSizeF &naturalPt, const QString &fit, bool upscale) {
  if (naturalPt.width() <= 0.0 || naturalPt.height() <= 0.0)
    return box;
  if (fit == QLatin1String("stretch"))
    return box;
  double scale = 1.0;
  if (fit != QLatin1String("actual")) {
    const double sx = box.width() / naturalPt.width();
    const double sy = box.height() / naturalPt.height();
    scale = (fit == QLatin1String("cover")) ? qMax(sx, sy) : qMin(sx, sy);
    if (!upscale && scale > 1.0)
      scale = 1.0;
  }
  const double w = naturalPt.width() * scale;
  const double h = naturalPt.height() * scale;
  return QRectF(box.center().x() - w / 2.0, box.center().y() - h / 2.0, w, h);
}

QSize composePlacedPixels(const QSizeF &placedPt, double dpi) {
  if (placedPt.width() <= 0.0 || placedPt.height() <= 0.0 || dpi <= 0.0)
    return QSize();
  double w = placedPt.width() / 72.0 * dpi;
  double h = placedPt.height() / 72.0 * dpi;
  const double total = w * h;
  if (total > static_cast<double>(kComposeMaxPlacedPixels)) {
    const double factor = std::sqrt(static_cast<double>(kComposeMaxPlacedPixels) / total);
    w *= factor;
    h *= factor;
  }
  return QSize(qMax(1, qRound(w)), qMax(1, qRound(h)));
}

void composeDrawBandText(QPainter *painter, const QRectF &band, const QString &text, double pointSize,
                         const QColor &color) {
  if (!painter || text.isEmpty() || band.width() <= 1.0 || band.height() <= 1.0)
    return;
  const int devDpi = painter->device() ? painter->device()->logicalDpiY() : 72;
  const double adjustedPt = (devDpi > 0) ? (pointSize * 72.0 / devDpi) : pointSize;
  QFont font = painter->font();
  font.setPointSizeF(adjustedPt);
  painter->save();
  painter->setFont(font);
  painter->setPen(color);
  const QFontMetricsF metrics(font);
  QString shown = text;
  if (metrics.horizontalAdvance(shown) > band.width())
    shown = metrics.elidedText(shown, Qt::ElideMiddle, band.width());
  painter->drawText(band, Qt::AlignCenter, shown);
  painter->restore();
}

// ===== ComposePdfWriter ====================================================

ComposePdfWriter::ComposePdfWriter() = default;

ComposePdfWriter::~ComposePdfWriter() {
  if (m_painter && m_painter->isActive())
    m_painter->end();
  m_painter.reset();
  m_writer.reset();
}

bool ComposePdfWriter::startPage(const QPageSize &size, bool landscape, QString &errorOut) {
  if (!m_writer) {
    // The first page is created when painting begins, so its layout must be set
    // before the painter starts; later pages pick up the layout set here.
    m_writer = std::make_unique<QPdfWriter>(m_path);
    m_writer->setResolution(72); // painter unit = point
    m_writer->setPageMargins(QMarginsF(0, 0, 0, 0), QPageLayout::Point);
    m_writer->setCreator(QStringLiteral("FFChan " FFCHAN_VERSION_STRING));
    if (!m_title.isEmpty())
      m_writer->setTitle(m_title);
    m_writer->setPageSize(size);
    m_writer->setPageOrientation(landscape ? QPageLayout::Landscape : QPageLayout::Portrait);
    m_painter = std::make_unique<QPainter>(m_writer.get());
    if (!m_painter->isActive()) {
      errorOut = localizeText(QStringLiteral("无法创建 PDF 输出（目录不存在或没有权限）"));
      m_painter.reset();
      m_writer.reset();
      return false;
    }
    m_painter->setRenderHint(QPainter::SmoothPixmapTransform, true);
    m_painter->setRenderHint(QPainter::Antialiasing, true);
    m_painter->setRenderHint(QPainter::TextAntialiasing, true);
    return true;
  }
  m_writer->setPageSize(size);
  m_writer->setPageOrientation(landscape ? QPageLayout::Landscape : QPageLayout::Portrait);
  if (!m_writer->newPage()) {
    errorOut = localizeText(QStringLiteral("无法新增 PDF 页面"));
    return false;
  }
  return true;
}

bool ComposePdfWriter::finish(QString &errorOut) {
  if (m_painter && m_painter->isActive())
    m_painter->end();
  m_painter.reset();
  m_writer.reset(); // finalizes the document
  const QFileInfo info(m_path);
  if (!info.exists() || info.size() <= 0) {
    errorOut = localizeText(QStringLiteral("PDF 写入失败（文件为空）"));
    return false;
  }
  applyPdfMetadataToFile(
      m_path, m_path, QStringLiteral("edit"),
      QVariantMap{{QStringLiteral("producer"), QStringLiteral("FFChan " FFCHAN_VERSION_STRING " with Qt")}}, nullptr);
  return true;
}

// ===== ComposePdfSource ====================================================

ComposePdfSource::ComposePdfSource() = default;

ComposePdfSource::~ComposePdfSource() = default;

bool ComposePdfSource::open(const QString &pdfPath, const QString &pdftoppmPath, QString &errorOut) {
  m_path = pdfPath;
  m_ppmBin = pdftoppmPath.isEmpty() ? QStandardPaths::findExecutable(QStringLiteral("pdftoppm")) : pdftoppmPath;

#ifdef FFCHAN_HAS_QT_PDF
  m_doc = std::make_unique<QPdfDocument>();
  const QPdfDocument::Error loadError = m_doc->load(pdfPath);
  if (loadError == QPdfDocument::Error::IncorrectPassword ||
      loadError == QPdfDocument::Error::UnsupportedSecurityScheme) {
    errorOut = localizeText(QStringLiteral(
        "该 PDF 已加密或受权限保护，无法读取内容；请先用 PDF 阅读器解除保护并「另存为」无密码文件后重试"));
    return false;
  }
  if (loadError == QPdfDocument::Error::None && m_doc->pageCount() > 0) {
    m_pageCount = m_doc->pageCount();
    return true;
  }
  m_doc.reset();
#endif

  if (m_ppmBin.isEmpty()) {
    errorOut = localizeText(QStringLiteral("无法将 PDF 渲染为图片"));
    return false;
  }
  // poppler fallback: pdfinfo gives the page count and the first page size, so
  // the handout can be planned before anything is rasterized.
  const QString infoBin = QStandardPaths::findExecutable(QStringLiteral("pdfinfo"));
  if (infoBin.isEmpty()) {
    errorOut = localizeText(QStringLiteral("无法将 PDF 渲染为图片"));
    return false;
  }
  QProcess proc;
  proc.start(infoBin, QStringList() << pdfPath);
  if (!proc.waitForStarted(10000) || !proc.waitForFinished(15000) || proc.exitCode() != 0) {
    errorOut = localizeText(QStringLiteral("无法读取 PDF 页面信息"));
    return false;
  }
  const QString info = QString::fromUtf8(proc.readAllStandardOutput());
  static const QRegularExpression pagesRe(QStringLiteral("^Pages:\\s+(\\d+)"), QRegularExpression::MultilineOption);
  static const QRegularExpression sizeRe(
      QStringLiteral("^Page size:\\s+([\\d.]+) x ([\\d.]+) pts"), QRegularExpression::MultilineOption);
  const QRegularExpressionMatch pagesMatch = pagesRe.match(info);
  if (!pagesMatch.hasMatch() || pagesMatch.captured(1).toInt() <= 0) {
    errorOut = localizeText(QStringLiteral("无法读取 PDF 页面信息"));
    return false;
  }
  m_pageCount = pagesMatch.captured(1).toInt();
  const QRegularExpressionMatch sizeMatch = sizeRe.match(info);
  if (sizeMatch.hasMatch())
    m_ppmPagePt = QSizeF(sizeMatch.captured(1).toDouble(), sizeMatch.captured(2).toDouble());
  if (m_ppmPagePt.width() < 1.0 || m_ppmPagePt.height() < 1.0)
    m_ppmPagePt = QSizeF(595.0, 842.0);
  return true;
}

QSizeF ComposePdfSource::pagePointSize(int page) const {
#ifdef FFCHAN_HAS_QT_PDF
  if (m_doc && page >= 0 && page < m_doc->pageCount()) {
    const QSizeF pt = m_doc->pagePointSize(page);
    if (pt.width() > 1.0 && pt.height() > 1.0)
      return pt;
  }
#endif
  return m_ppmPagePt.isValid() && m_ppmPagePt.width() > 1.0 ? m_ppmPagePt : QSizeF(595.0, 842.0);
}

bool ComposePdfSource::ensurePpmPages(double dpi, QString &errorOut) {
  if (!m_ppmFiles.isEmpty())
    return true;
  m_tmpDir = std::make_unique<QTemporaryDir>();
  if (!m_tmpDir->isValid()) {
    errorOut = localizeText(QStringLiteral("无法创建 PDF 渲染临时目录"));
    return false;
  }
  const QString prefix = QDir(m_tmpDir->path()).filePath(QStringLiteral("page"));
  QProcess proc;
  proc.start(m_ppmBin, QStringList() << QStringLiteral("-png") << QStringLiteral("-r")
                                     << QString::number(qRound(qBound(36.0, dpi, 1200.0))) << m_path << prefix);
  if (!proc.waitForStarted(10000) || !proc.waitForFinished(180000) || proc.exitCode() != 0) {
    errorOut = localizeText(QStringLiteral("无法将 PDF 渲染为图片"));
    return false;
  }
  m_ppmFiles = QDir(m_tmpDir->path()).entryList(QStringList() << QStringLiteral("page-*.png"), QDir::Files, QDir::Name);
  if (m_ppmFiles.isEmpty()) {
    errorOut = localizeText(QStringLiteral("无法将 PDF 渲染为图片"));
    return false;
  }
  return true;
}

QImage ComposePdfSource::renderPage(int page, const QSize &pxSize, QString &errorOut) {
  if (page < 0 || page >= m_pageCount || pxSize.width() <= 0 || pxSize.height() <= 0) {
    errorOut = localizeText(QStringLiteral("PDF 第 %1 页渲染失败，无法完整导出")).arg(page + 1);
    return QImage();
  }
#ifdef FFCHAN_HAS_QT_PDF
  if (m_doc) {
    const QImage rendered = m_doc->render(page, pxSize);
    if (rendered.isNull()) {
      errorOut = localizeText(QStringLiteral("PDF 第 %1 页渲染失败，无法完整导出")).arg(page + 1);
      return QImage();
    }
    return composeFlattenOnWhite(rendered);
  }
#endif
  const QSizeF natural = pagePointSize(page);
  const double dpi = pxSize.height() / qMax(1.0, natural.height() / 72.0);
  if (!ensurePpmPages(dpi, errorOut))
    return QImage();
  const QString file = QDir(m_tmpDir->path()).filePath(m_ppmFiles.value(page));
  QImage img(file);
  if (img.isNull()) {
    errorOut = localizeText(QStringLiteral("PDF 第 %1 页渲染失败，无法完整导出")).arg(page + 1);
    return QImage();
  }
  return composeFlattenOnWhite(composeDownscale(img, pxSize));
}

} // namespace document
} // namespace FFChan
