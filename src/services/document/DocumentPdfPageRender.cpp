#include "services/document/DocumentPdfPageRender.h"

#include "core/Localization.h"
#include "core/ZipMini.h"
#include "services/document/DocumentInternals.h"

#include <QBuffer>
#include <QDir>
#include <QImage>
#include <QPainter>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtMath>

#include <cmath>
#include <utility>

#ifdef FFCHAN_HAS_QT_PDF
#include <QPdfDocument>
#endif

namespace FFChan {
namespace document {
namespace {

constexpr qint64 kMaxPagePixels = 16LL * 1000 * 1000;

QSizeF sanitizePagePt(const QSizeF &raw) {
  return QSizeF(raw.width() > 1.0 ? raw.width() : 595.0, raw.height() > 1.0 ? raw.height() : 842.0);
}

bool encodePageImage(const QImage &rendered, QByteArray &bytesOut, bool &isJpegOut) {
  if (rendered.isNull())
    return false;
  QImage paper(rendered.size(), QImage::Format_RGB32);
  if (paper.isNull())
    return false;
  paper.fill(Qt::white);
  QPainter p(&paper);
  p.drawImage(0, 0, rendered);
  p.end();

  bytesOut.clear();
  QBuffer buf(&bytesOut);
  if (!buf.open(QIODevice::WriteOnly))
    return false;
  if (paper.save(&buf, "JPG", 88) && !bytesOut.isEmpty()) {
    isJpegOut = true;
    return true;
  }
  bytesOut.clear();
  buf.seek(0);
  if (paper.save(&buf, "PNG") && !bytesOut.isEmpty()) {
    isJpegOut = false;
    return true;
  }
  return false;
}

} // namespace

QSizeF fitImageOnPagePt(const QSizeF &pagePt, const QSize &imgPx, double marginXPt, double marginYPt) {
  const double availW = qMax(36.0, pagePt.width() - 2.0 * marginXPt);
  const double availH = qMax(36.0, pagePt.height() - 2.0 * marginYPt);
  const double imgW = imgPx.width() > 0 ? static_cast<double>(imgPx.width()) : pagePt.width();
  const double imgH = imgPx.height() > 0 ? static_cast<double>(imgPx.height()) : pagePt.height();
  const double factor = qMin(availW / imgW, availH / imgH);
  return QSizeF(imgW * factor, imgH * factor);
}

bool forEachRenderedPdfPage(const QString &pdfPath, PdfImageEmbedOptions &options, qint64 maxMediaBytes,
                            const std::function<bool(const RenderedPdfPage &, QString &)> &onPage, QString &errorOut) {
  const int safeDpi = qBound(36, options.requestedDpi, 600);
  options.dpiClamped = (safeDpi != options.requestedDpi);
  options.appliedDpi = safeDpi;
  qint64 totalBytes = 0;

  auto emitPage = [&](int pageNum, const QSizeF &ptSize, const QImage &img) -> bool {
    if (options.shouldAbort && options.shouldAbort()) {
      errorOut = localizeText(QStringLiteral("已取消"));
      return false;
    }
    QByteArray encoded;
    bool isJpeg = true;
    if (!encodePageImage(img, encoded, isJpeg)) {
      errorOut = localizeText(QStringLiteral("PDF 页面图像编码失败"));
      return false;
    }
    totalBytes += encoded.size();
    if (totalBytes > maxMediaBytes) {
      errorOut = localizeText(QStringLiteral("PDF 渲染后图片总大小超出导出上限，请降低 DPI 或分批导出"));
      return false;
    }
    RenderedPdfPage page;
    page.pageNumber = pageNum;
    page.ptSize = sanitizePagePt(ptSize);
    page.pxSize = img.size();
    page.imageBytes = std::move(encoded);
    page.isJpeg = isJpeg;
    return onPage(page, errorOut);
  };

#ifdef FFCHAN_HAS_QT_PDF
  {
    QPdfDocument pdf;
    const QPdfDocument::Error loadErr = pdf.load(pdfPath);
    if (loadErr == QPdfDocument::Error::IncorrectPassword ||
        loadErr == QPdfDocument::Error::UnsupportedSecurityScheme) {
      errorOut = localizeText(QStringLiteral(
          "该 PDF 已加密或受权限保护，无法读取内容；请先用 PDF 阅读器解除保护并「另存为」无密码文件后重试"));
      return false;
    }
    if (loadErr == QPdfDocument::Error::None && pdf.pageCount() > 0) {
      const int count = pdf.pageCount();
      if (count > ZipMini::kMaxEntryCount - 16) {
        errorOut = localizeText(QStringLiteral("PDF 页数超出单文档打包上限，请拆分后导出"));
        return false;
      }
      for (int i = 0; i < count; ++i) {
        if (options.shouldAbort && options.shouldAbort()) {
          errorOut = localizeText(QStringLiteral("已取消"));
          return false;
        }
        const QSizeF ptSize = sanitizePagePt(pdf.pagePointSize(i));
        double scale = safeDpi / 72.0;
        const double estPixels = (ptSize.width() * scale) * (ptSize.height() * scale);
        if (estPixels > static_cast<double>(kMaxPagePixels)) {
          const double factor = std::sqrt(static_cast<double>(kMaxPagePixels) / estPixels);
          scale *= factor;
          options.pageDownsampled = true;
          const int effDpi = qMax(1, qRound(safeDpi * factor));
          options.minEffectiveDpi =
              (options.minEffectiveDpi == 0) ? effDpi : qMin(options.minEffectiveDpi, effDpi);
        }
        const QSize pxSize(qMax(1, qRound(ptSize.width() * scale)), qMax(1, qRound(ptSize.height() * scale)));
        const QImage rendered = pdf.render(i, pxSize);
        if (rendered.isNull()) {
          errorOut = localizeText(QStringLiteral("PDF 第 %1 页渲染失败，无法完整导出")).arg(i + 1);
          return false;
        }
        if (!emitPage(i + 1, ptSize, rendered))
          return false;
      }
      return true;
    }
  }
#endif

  const QString ppmBin = !options.pdftoppmPath.isEmpty() ? options.pdftoppmPath
                                                        : QStandardPaths::findExecutable(QStringLiteral("pdftoppm"));
  if (!ppmBin.isEmpty()) {
    QTemporaryDir tmpDir;
    if (tmpDir.isValid()) {
      const QString prefix = QDir(tmpDir.path()).filePath(QStringLiteral("page"));
      QProcess proc;
      proc.start(ppmBin, QStringList() << QStringLiteral("-png") << QStringLiteral("-r") << QString::number(safeDpi)
                                       << pdfPath << prefix);
      if (proc.waitForStarted(10000) && proc.waitForFinished(60000) && proc.exitCode() == 0) {
        const QStringList files =
            QDir(tmpDir.path()).entryList(QStringList() << QStringLiteral("page-*.png"), QDir::Files, QDir::Name);
        if (files.size() > ZipMini::kMaxEntryCount - 16) {
          errorOut = localizeText(QStringLiteral("PDF 页数超出单文档打包上限，请拆分后导出"));
          return false;
        }
        if (files.isEmpty()) {
          errorOut = localizeText(QStringLiteral("无法将 PDF 渲染为图片"));
          return false;
        }
        for (int i = 0; i < files.size(); ++i) {
          if (options.shouldAbort && options.shouldAbort()) {
            errorOut = localizeText(QStringLiteral("已取消"));
            return false;
          }
          const QImage img(QDir(tmpDir.path()).filePath(files.at(i)));
          if (img.isNull()) {
            errorOut = localizeText(QStringLiteral("PDF 第 %1 页渲染失败，无法完整导出")).arg(i + 1);
            return false;
          }
          const QSizeF ptSize((img.width() * 72.0) / safeDpi, (img.height() * 72.0) / safeDpi);
          if (!emitPage(i + 1, ptSize, img))
            return false;
        }
        return true;
      }
    }
  }

  errorOut = localizeText(QStringLiteral("无法将 PDF 渲染为图片"));
  return false;
}

} // namespace document
} // namespace FFChan
