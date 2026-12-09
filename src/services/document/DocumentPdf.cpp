#include "core/Localization.h"
#include "services/DocumentService.h"
#include "app/Settings.h"
#include "core/AppPaths.h"
#include "core/ToolOutputCleanup.h"
#include "core/ZipMini.h"

#include <QBuffer>
#include <QClipboard>
#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPageLayout>
#include <QPageSize>
#include <QPointer>
#include <QStringConverter>
#include <QPainter>
#include <QPdfWriter>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QSysInfo>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QTextDocument>
#include <QTextStream>
#include <QThreadPool>
#include <QTimer>
#include <QUrl>
#include <QXmlStreamReader>
#include <QtMath>
#include <algorithm>
#include <atomic>
#include <utility>
#include <yaml-cpp/yaml.h>

#ifdef FFCHAN_HAS_QT_PDF
#include <QPdfDocument>
#include <QPdfSelection>
#endif
#include "services/document/DocumentInternals.h"

namespace FFChan {

using namespace document;

namespace document {

// Distinguishes a real text layer from an image-only (scanned) PDF before the expensive
// Office/LibreOffice engines are launched. Returns Unknown when no probe is available so
// callers keep the previous behaviour instead of blocking a convertible file.
PdfTextLayerState probePdfTextLayer(const QString &filePath) {
  bool qtLoadedWithoutText = false;
#ifdef FFCHAN_HAS_QT_PDF
  {
    QPdfDocument pdf;
    const QPdfDocument::Error loadError = pdf.load(filePath);
    if (loadError == QPdfDocument::Error::IncorrectPassword ||
        loadError == QPdfDocument::Error::UnsupportedSecurityScheme) {
      return PdfTextLayerState::Encrypted;
    }
    if (loadError == QPdfDocument::Error::None && pdf.pageCount() > 0) {
      const int totalPages = pdf.pageCount();
      // Scan every page up to 500 pages (strided sampling beyond that) so PDFs
      // whose text layer starts after page 3 are never misclassified as scans.
      const int step = (totalPages <= 500) ? 1 : qMax(1, totalPages / 200);
      for (int i = 0; i < totalPages; i += step) {
        if (!pdf.getAllText(i).text().trimmed().isEmpty())
          return PdfTextLayerState::HasText;
      }
      if (step > 1 && !pdf.getAllText(totalPages - 1).text().trimmed().isEmpty())
        return PdfTextLayerState::HasText;
      qtLoadedWithoutText = true;
    }
  }
#endif

  const QString pdftotext = QStandardPaths::findExecutable(QStringLiteral("pdftotext"));
  if (!pdftotext.isEmpty()) {
    QProcess proc;
    proc.start(pdftotext, QStringList() << QStringLiteral("-enc") << QStringLiteral("UTF-8") << filePath
                                        << QStringLiteral("-"));
    if (proc.waitForFinished(10000) && proc.exitCode() == 0) {
      const QString text = QString::fromUtf8(proc.readAllStandardOutput()).trimmed();
      return text.isEmpty() ? PdfTextLayerState::NoText : PdfTextLayerState::HasText;
    }
  }
  // PDFium opened the file and found no text at all on the sampled pages: treat that as a
  // scanned document even when pdftotext is not installed (the Windows builds have none).
  if (qtLoadedWithoutText)
    return PdfTextLayerState::NoText;
  return PdfTextLayerState::Unknown;
}
QString expandPageIndexToken(const QString &replacement, int index) {
  static const QRegularExpression tokenRe(QStringLiteral("\\{n(?::0([0-9]+)d)?\\}"));
  QString out;
  int last = 0;
  QRegularExpressionMatchIterator it = tokenRe.globalMatch(replacement);
  while (it.hasNext()) {
    const QRegularExpressionMatch m = it.next();
    out += replacement.mid(last, m.capturedStart() - last);
    if (m.captured(1).isEmpty()) {
      out += QString::number(index);
    } else {
      const int width = qBound(1, m.captured(1).toInt(), 12);
      out += QString::number(index).rightJustified(width, QLatin1Char('0'));
    }
    last = m.capturedEnd();
  }
  out += replacement.mid(last);
  return out;
}
QString indexedPageStem(const QString &baseStem, int index, const QString &pattern, const QString &replacement) {
  if (pattern.isEmpty() || replacement.isEmpty())
    return QString();
  const QRegularExpression re(pattern);
  if (!re.isValid())
    return QString();
  const int safeIndex = index > 0 ? index : 1;
  QString out = baseStem;
  out.replace(re, expandPageIndexToken(replacement, safeIndex));
  out.remove(QLatin1Char('/'));
  out.remove(QLatin1Char('\\'));
  out = out.trimmed();
  return out;
}
bool saveImageWithFormat(const QImage &img, const QString &outPath, const QString &fmt) {
  const QString low = fmt.toLower();
  if (low == "png" || low == "bmp") {
    return img.save(outPath, low.toUpper().toLatin1().constData());
  }
  if (low == "jpg" || low == "jpeg") {
    return img.save(outPath, "JPG", 92);
  }
  if (low == "webp") {
    if (img.save(outPath, "WEBP", 90))
      return true;
    // Fallback to FFmpeg libwebp if Qt WebP plugin isn't installed
    QTemporaryFile tmp(QDir::tempPath() + "/ffchan_docimg_XXXXXX.png");
    if (tmp.open()) {
      const QString tmpName = tmp.fileName();
      tmp.close();
      if (img.save(tmpName, "PNG")) {
        QProcess proc;
        proc.start(resolvedFFmpegPath(),
                   QStringList() << "-y" << "-i" << tmpName << "-c:v" << "libwebp" << "-quality" << "90" << outPath);
        if (proc.waitForStarted(10000) && proc.waitForFinished(15000) && proc.exitCode() == 0 &&
            QFileInfo(outPath).size() > 0) {
          return true;
        }
        QFile::remove(outPath); // never leave a truncated/partial image behind
      }
    }
  }
  return img.save(outPath);
}
QImage stitchPagesGrid(const QList<QImage> &pages, int cols) {
  if (pages.isEmpty())
    return {};
  if (pages.size() == 1)
    return pages.first();

  const int safeCols = qBound(1, cols, pages.size());
  const int rows = (pages.size() + safeCols - 1) / safeCols;
  const int gap = 16;

  QList<int> colWidths(safeCols, 0);
  QList<int> rowHeights(rows, 0);
  for (int i = 0; i < pages.size(); ++i) {
    const int r = i / safeCols;
    const int c = i % safeCols;
    colWidths[c] = qMax(colWidths[c], pages[i].width());
    rowHeights[r] = qMax(rowHeights[r], pages[i].height());
  }

  qint64 totalW64 = static_cast<qint64>(gap) * (safeCols - 1);
  for (int w : colWidths)
    totalW64 += w;
  qint64 totalH64 = static_cast<qint64>(gap) * (rows - 1);
  for (int h : rowHeights)
    totalH64 += h;
  if (totalW64 <= 0 || totalH64 <= 0 || totalW64 > 32768 || totalH64 > 32768 ||
      totalW64 * totalH64 > kMaxStitchPixels) {
    return {};
  }

  const int totalW = static_cast<int>(totalW64);
  const int totalH = static_cast<int>(totalH64);
  QImage combined(totalW, totalH, QImage::Format_RGB32);
  if (combined.isNull())
    return {};
  combined.fill(QColor("#E8ECF4"));
  QPainter painter(&combined);
  int y = 0;
  for (int r = 0; r < rows; ++r) {
    int x = 0;
    for (int c = 0; c < safeCols; ++c) {
      const int idx = r * safeCols + c;
      if (idx < pages.size()) {
        const QImage &p = pages[idx];
        painter.drawImage(x + (colWidths[c] - p.width()) / 2, y + (rowHeights[r] - p.height()) / 2, p);
      }
      x += colWidths[c] + gap;
    }
    y += rowHeights[r] + gap;
  }
  painter.end();
  return combined;
}

} // namespace document

bool DocumentService::tryRenderPdfToImages(const QString &pdfPath, const QString &outPath, const QString &imgFormat,
                                           int dpi, bool stitchLongImage, QString &errorOut, int stitchCols,
                                           int stitchRows, const QString &pageIndexRegex,
                                           const QString &pageIndexReplace) const {
  const int safeDpi = qBound(36, dpi, 1200);
  QString pdftoppmPath;
  {
    QMutexLocker locker(&m_engineMutex);
    pdftoppmPath = m_pdftoppmPath;
  }

  const QFileInfo outInfo(outPath);
  const QDir dir = outInfo.dir();
  const QString base = outInfo.completeBaseName();
  const QString ext = imgFormat.toLower();
  const bool stitch = stitchLongImage;

  auto pageStem = [&](int pageIndex) -> QString {
    QString custom = indexedPageStem(base, pageIndex, pageIndexRegex, pageIndexReplace);
    if (!custom.isEmpty())
      return custom;
    return QStringLiteral("%1_p%2").arg(base).arg(pageIndex, 2, 10, QLatin1Char('0'));
  };
  auto pageOutputPath = [&](int pageIndex) -> QString {
    return dir.filePath(pageStem(pageIndex) + QLatin1Char('.') + ext);
  };
  auto toPaper = [](const QImage &rendered) {
    QImage pageImg(rendered.size(), QImage::Format_RGB32);
    pageImg.fill(Qt::white);
    QPainter p(&pageImg);
    p.drawImage(0, 0, rendered);
    p.end();
    return pageImg;
  };

  QList<QImage> pages;
  bool savedAny = false;

#ifdef FFCHAN_HAS_QT_PDF
  QPdfDocument pdf;
  if (pdf.load(pdfPath) == QPdfDocument::Error::None && pdf.pageCount() > 0) {
    const int count = pdf.pageCount();
    const double scale = safeDpi / 72.0;

    // D9: a plain multi-page export must not keep the whole document in memory.
    // Render one page, write it, drop it. Only stitched output accumulates pages.
    if (!stitch) {
      for (int i = 0; i < count; ++i) {
        const QSizeF ptSize = pdf.pagePointSize(i);
        const QSize pxSize(qMax(1, qRound(ptSize.width() * scale)), qMax(1, qRound(ptSize.height() * scale)));
        if (static_cast<qint64>(pxSize.width()) * pxSize.height() > kMaxStitchPixels) {
          errorOut = localizeText(QStringLiteral("PDF 单页像素超出导出上限，请降低 DPI"));
          return false;
        }
        const QImage rendered = pdf.render(i, pxSize);
        if (rendered.isNull())
          continue;
        const QString target = (count == 1) ? outPath : pageOutputPath(i + 1);
        if (saveImageWithFormat(toPaper(rendered), target, imgFormat))
          savedAny = true;
      }
      if (!savedAny) {
        errorOut = localizeText(QStringLiteral("分页图片保存失败"));
        return false;
      }
      return true;
    }

    // Stitched exports genuinely need every page; keep the pre-computed budget.
    qint64 estimatedPixels = 0;
    for (int i = 0; i < count; ++i) {
      const QSizeF ptSize = pdf.pagePointSize(i);
      const qint64 w = qMax<qint64>(1, qRound(ptSize.width() * scale));
      const qint64 h = qMax<qint64>(1, qRound(ptSize.height() * scale));
      estimatedPixels += w * h;
    }
    if (estimatedPixels > kMaxStitchPixels) {
      errorOut =
          localizeText(QStringLiteral("PDF 页面总像素超出导出上限（约 1 亿像素），请降低 DPI、减少页数或分批导出"));
      return false;
    }
    for (int i = 0; i < count; ++i) {
      const QSizeF ptSize = pdf.pagePointSize(i);
      const QSize pxSize(qMax(1, qRound(ptSize.width() * scale)), qMax(1, qRound(ptSize.height() * scale)));
      const QImage rendered = pdf.render(i, pxSize);
      if (!rendered.isNull())
        pages << toPaper(rendered);
    }
  }
#endif

  if (pages.isEmpty() && !pdftoppmPath.isEmpty()) {
    QTemporaryDir tmpDir;
    if (tmpDir.isValid()) {
      const QString prefix = QDir(tmpDir.path()).filePath(QStringLiteral("page"));
      QProcess proc;
      proc.start(pdftoppmPath, QStringList() << QStringLiteral("-png") << QStringLiteral("-r")
                                             << QString::number(safeDpi) << pdfPath << prefix);
      if (proc.waitForStarted(10000) && proc.waitForFinished(45000) && proc.exitCode() == 0) {
        const QStringList files = QDir(tmpDir.path()).entryList(QStringList() << "page-*.png", QDir::Files, QDir::Name);

        if (!stitch) {
          for (int i = 0; i < files.size(); ++i) {
            const QImage img(QDir(tmpDir.path()).filePath(files.at(i)));
            if (img.isNull())
              continue;
            const QString target = (files.size() == 1) ? outPath : pageOutputPath(i + 1);
            if (saveImageWithFormat(img, target, imgFormat))
              savedAny = true;
          }
          if (!savedAny) {
            errorOut = localizeText(QStringLiteral("分页图片保存失败"));
            return false;
          }
          return true;
        }

        qint64 totalPixels = 0;
        for (const QString &fn : files) {
          const QImage img(QDir(tmpDir.path()).filePath(fn));
          if (img.isNull())
            continue;
          totalPixels += static_cast<qint64>(img.width()) * img.height();
          if (totalPixels > kMaxStitchPixels) {
            errorOut = localizeText(
                QStringLiteral("PDF 页面总像素超出导出上限（约 1 亿像素），请降低 DPI、减少页数或分批导出"));
            return false;
          }
          pages << img;
        }
      }
    }
  }

  if (pages.isEmpty()) {
    errorOut = localizeText(QStringLiteral("无法将 PDF 渲染为图片"));
    return false;
  }

  if (pages.size() == 1) {
    if (!saveImageWithFormat(pages.first(), outPath, imgFormat)) {
      errorOut = localizeText(QStringLiteral("图片写入失败"));
      return false;
    }
    return true;
  }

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
    const QList<QImage> slice = pages.mid(start, perSheet);
    const QImage sheetImg = stitchPagesGrid(slice, cols);
    if (sheetImg.isNull()) {
      errorOut = localizeText(QStringLiteral("长图拼接失败：所需画布尺寸超出可分配范围或像素上限"));
      return false;
    }
    const QString sheetPath = pageOutputPath(++sheetIdx);
    if (saveImageWithFormat(sheetImg, sheetPath, ext))
      firstSaved = true;
  }
  if (!firstSaved) {
    errorOut = localizeText(QStringLiteral("拼图分页保存失败"));
    return false;
  }
  return true;
}

} // namespace FFChan
