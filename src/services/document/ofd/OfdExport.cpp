#include "services/document/ofd/OfdRenderer.h"

#include "core/Localization.h"
#include "services/document/DocumentInternals.h"
#include "services/document/ofd/OfdPackage.h"

#include <QDir>
#include <QFileInfo>
#include <QPageLayout>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>

namespace FFChan {
namespace document {
namespace ofd {

namespace {

QString errorForPackageStatus(OfdReadResult status) {
  switch (status) {
  case OfdReadResult::Encrypted:
    return localizeText(
        QStringLiteral("该 OFD 已加密（口令/证书保护），无法读取内容；请先用 OFD 阅读器打开并另存为未加密文件"));
  case OfdReadResult::NotOfd:
    return localizeText(QStringLiteral("不是有效的 OFD 文件（ZIP 容器损坏、被截断或缺少 OFD.xml）"));
  case OfdReadResult::Corrupt:
    return localizeText(QStringLiteral("无法解析 OFD 结构（Document.xml/页面部件缺失或 XML 损坏）"));
  case OfdReadResult::GlyphOnly:
  case OfdReadResult::NoText:
  case OfdReadResult::Ok:
    return QString();
  }
  return QString();
}

} // namespace

QImage renderOfdPageToImage(const OfdPackageData &pkg, int globalPageIndex, int dpi, QString &errorOut) {
  int docIdx = 0;
  int localPageIdx = 0;
  QSizeF pageMm;
  if (!locateOfdPage(pkg, globalPageIndex, docIdx, localPageIdx, pageMm)) {
    errorOut = localizeText(QStringLiteral("OFD 页面索引无效或文档为空"));
    return {};
  }
  const double scale = dpi / 25.4;
  const qint64 w = qMax<qint64>(1, qRound(pageMm.width() * scale));
  const qint64 h = qMax<qint64>(1, qRound(pageMm.height() * scale));
  if (w > 32768 || h > 32768 || w * h > kMaxStitchPixels) {
    errorOut = localizeText(QStringLiteral("OFD 页面尺寸过大，超出渲染像素上限"));
    return {};
  }

  QImage img(static_cast<int>(w), static_cast<int>(h), QImage::Format_RGB32);
  if (img.isNull()) {
    errorOut = localizeText(QStringLiteral("OFD 页面图像分配失败（内存不足）"));
    return {};
  }
  img.fill(Qt::white);
  QPainter painter(&img);
  if (!renderOfdPageToPainter(pkg, docIdx, localPageIdx, painter, QSizeF(w, h), false)) {
    errorOut = localizeText(QStringLiteral("OFD 页面渲染失败"));
    return {};
  }
  painter.end();
  return img;
}

bool exportOfdToPdf(const QString &ofdPath, const QString &outPdfPath, QString &errorOut) {
  const OfdPackageData pkg = loadOfdPackage(ofdPath);
  if (pkg.status != OfdReadResult::Ok) {
    errorOut = errorForPackageStatus(pkg.status);
    return false;
  }
  const int total = pkg.totalPages();
  if (total <= 0) {
    errorOut = localizeText(QStringLiteral("无法解析 OFD 结构（Document.xml/页面部件缺失或 XML 损坏）"));
    return false;
  }

  int doc0 = 0, pg0 = 0;
  QSizeF firstMm;
  if (!locateOfdPage(pkg, 0, doc0, pg0, firstMm)) {
    errorOut = localizeText(QStringLiteral("无法解析 OFD 结构（Document.xml/页面部件缺失或 XML 损坏）"));
    return false;
  }

  QPdfWriter writer(outPdfPath);
  writer.setResolution(300);
  writer.setPageMargins(QMarginsF(0.0, 0.0, 0.0, 0.0), QPageLayout::Millimeter);
  writer.setPageSize(QPageSize(firstMm, QPageSize::Millimeter));
  if (!pkg.docs.first().info.title.isEmpty())
    writer.setTitle(pkg.docs.first().info.title);
  writer.setCreator(pkg.docs.first().info.creator.isEmpty() ? QStringLiteral("FFChan")
                                                            : pkg.docs.first().info.creator);

  QPainter painter(&writer);
  if (!painter.isActive()) {
    errorOut = localizeText(QStringLiteral("无法初始化 PDF 输出设备"));
    return false;
  }

  for (int i = 0; i < total; ++i) {
    int docIdx = 0;
    int localPageIdx = 0;
    QSizeF pageMm;
    if (!locateOfdPage(pkg, i, docIdx, localPageIdx, pageMm))
      continue;
    if (i > 0) {
      writer.setPageSize(QPageSize(pageMm, QPageSize::Millimeter));
      writer.newPage();
    }
    renderOfdPageToPainter(pkg, docIdx, localPageIdx, painter, QSizeF(writer.width(), writer.height()), true);
  }
  painter.end();

  if (!QFileInfo::exists(outPdfPath) || QFileInfo(outPdfPath).size() <= 0) {
    errorOut = localizeText(QStringLiteral("OFD 导出 PDF 失败"));
    return false;
  }
  return true;
}

bool exportOfdToImages(const QString &ofdPath, const QString &outPath, const QString &imgFormat, int dpi,
                       bool stitchLongImage, QString &errorOut, int stitchCols, int stitchRows,
                       const QString &pageIndexRegex, const QString &pageIndexReplace) {
  const OfdPackageData pkg = loadOfdPackage(ofdPath);
  if (pkg.status != OfdReadResult::Ok) {
    errorOut = errorForPackageStatus(pkg.status);
    return false;
  }
  const int total = pkg.totalPages();
  if (total <= 0) {
    errorOut = localizeText(QStringLiteral("无法解析 OFD 结构（Document.xml/页面部件缺失或 XML 损坏）"));
    return false;
  }

  const int safeDpi = qBound(72, dpi, 1200);
  const double scale = safeDpi / 25.4;
  qint64 estimatedPixels = 0;
  for (int i = 0; i < total; ++i) {
    int d = 0, p = 0;
    QSizeF mm;
    if (!locateOfdPage(pkg, i, d, p, mm))
      continue;
    const qint64 w = qMax<qint64>(1, qRound(mm.width() * scale));
    const qint64 h = qMax<qint64>(1, qRound(mm.height() * scale));
    estimatedPixels += w * h;
  }
  if (estimatedPixels > kMaxStitchPixels) {
    errorOut = localizeText(QStringLiteral("OFD 页面总像素超出导出上限（约 2 亿像素），请降低 DPI、减少页数或分批导出"));
    return false;
  }

  QList<QImage> pages;
  pages.reserve(total);
  for (int i = 0; i < total; ++i) {
    QImage pageImg = renderOfdPageToImage(pkg, i, safeDpi, errorOut);
    if (pageImg.isNull())
      return false;
    pages << pageImg;
  }

  const QFileInfo outInfo(outPath);
  const QDir dir = outInfo.dir();
  const QString base = outInfo.completeBaseName();
  const QString ext = imgFormat.toLower();
  auto pageStem = [&](int pageIndex) -> QString {
    QString custom = indexedPageStem(base, pageIndex, pageIndexRegex, pageIndexReplace);
    if (!custom.isEmpty())
      return custom;
    return QStringLiteral("%1_p%2").arg(base).arg(pageIndex, 2, 10, QLatin1Char('0'));
  };
  auto pageOutputPath = [&](int pageIndex) -> QString {
    return dir.filePath(pageStem(pageIndex) + QLatin1Char('.') + ext);
  };

  if (stitchLongImage || pages.size() == 1) {
    const int cols = qBound(1, stitchCols, 10);
    const int rows = qBound(0, stitchRows, 50);
    const int perSheet = (rows > 0) ? (cols * rows) : pages.size();
    if (pages.size() <= perSheet) {
      QImage finalImg = stitchPagesGrid(pages, cols);
      if (finalImg.isNull()) {
        errorOut = localizeText(QStringLiteral("长图拼接失败：所需画布尺寸超出可分配范围或像素上限"));
        return false;
      }
      if (!saveImageWithFormat(finalImg, outPath, imgFormat)) {
        errorOut = localizeText(QStringLiteral("图片写入失败"));
        return false;
      }
      return true;
    }
    bool firstSaved = false;
    int sheetIdx = 0;
    for (int start = 0; start < pages.size(); start += perSheet) {
      const QImage sheetImg = stitchPagesGrid(pages.mid(start, perSheet), cols);
      if (sheetImg.isNull()) {
        errorOut = localizeText(QStringLiteral("长图拼接失败：所需画布尺寸超出可分配范围或像素上限"));
        return false;
      }
      if (saveImageWithFormat(sheetImg, pageOutputPath(++sheetIdx), ext))
        firstSaved = true;
    }
    if (!firstSaved) {
      errorOut = localizeText(QStringLiteral("拼图分页保存失败"));
      return false;
    }
    return true;
  }

  bool firstSaved = false;
  for (int i = 0; i < pages.size(); ++i) {
    if (saveImageWithFormat(pages.at(i), pageOutputPath(i + 1), ext))
      firstSaved = true;
  }
  if (!firstSaved) {
    errorOut = localizeText(QStringLiteral("分页图片保存失败"));
    return false;
  }
  return true;
}

} // namespace ofd
} // namespace document
} // namespace FFChan
