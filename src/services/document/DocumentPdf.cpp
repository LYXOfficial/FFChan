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

} // namespace document

bool DocumentService::tryRenderPdfToImages(const QString &pdfPath, const QString &outPath, const QString &imgFormat,
                                           int dpi, bool stitchLongImage, QString &errorOut, int stitchCols,
                                           int stitchRows, const QString &pageIndexRegex,
                                           const QString &pageIndexReplace, int stitchMargin, int stitchGap,
                                           const QString &stitchPaper, const QString &stitchOrientation) const {
  const int safeDpi = qBound(36, dpi, 1200);
  const int safeMargin = qBound(0, stitchMargin, 400);
  QString pdftoppmPath;
  {
    QMutexLocker locker(&m_engineMutex);
    pdftoppmPath = m_pdftoppmPath;
  }

  const bool stitch = stitchLongImage;
  auto saveSinglePage = [&](const QImage &rawPage, int pageNum, int totalPages) -> bool {
    QImage outImg = rawPage;
    if (!stitchPaper.isEmpty() && stitchPaper.compare(QLatin1String("auto"), Qt::CaseInsensitive) != 0) {
      if (!fitPageOnPaper(rawPage, safeDpi, stitchPaper, stitchOrientation, safeMargin, outImg, errorOut))
        return false;
    }
    const QString target =
        (totalPages == 1) ? outPath
                          : formatIndexedPageOutputPath(outPath, imgFormat, pageNum, pageIndexRegex, pageIndexReplace);
    return saveImageWithFormat(outImg, target, imgFormat);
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
        if (saveSinglePage(toPaper(rendered), i + 1, count))
          savedAny = true;
        else if (!errorOut.isEmpty())
          return false;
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
            if (saveSinglePage(img, i + 1, files.size()))
              savedAny = true;
            else if (!errorOut.isEmpty())
              return false;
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

  ImageStitchOptions stitchOpts;
  stitchOpts.cols = stitchCols;
  stitchOpts.rows = stitchRows;
  stitchOpts.margin = stitchMargin;
  stitchOpts.gap = stitchGap;
  stitchOpts.dpi = safeDpi;
  stitchOpts.paperId = stitchPaper;
  stitchOpts.orientation = stitchOrientation;
  return exportStitchedImages(pages, outPath, imgFormat, stitchOpts, pageIndexRegex, pageIndexReplace, errorOut);
}

} // namespace FFChan
