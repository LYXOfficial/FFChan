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
#include <QElapsedTimer>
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

QString DocumentService::readTextPreview(const QString &filePath, int maxChars) const {
  static const QStringList textLike = {"txt",  "md",  "markdown", "csv", "tsv", "json", "yaml", "yml",
                                       "html", "htm", "xml",      "rst", "tex", "org",  "adoc", "rtf"};
  const QString ext = QFileInfo(filePath).suffix().toLower();
  if (!textLike.contains(ext))
    return QString();

  QFile f(filePath);
  if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
    return QString();
  QTextStream ts(&f);
  QString content = ts.read(maxChars);
  if (!ts.atEnd())
    content += localizeText(QStringLiteral("\n\n... (已截断预览)"));
  return content;
}
QVariantMap DocumentService::previewDocument(const QString &filePath, int pageIndex, int maxChars) const {
  QVariantMap res;
  res["mode"] = QStringLiteral("none");
  res["text"] = QString();
  res["imageUrl"] = QString();
  res["pageCount"] = 0;
  res["pageIndex"] = 0;

  if (filePath.isEmpty() || !QFileInfo::exists(filePath))
    return res;
  const QString ext = QFileInfo(filePath).suffix().toLower();

  auto truncateText = [maxChars](QString t) {
    if (t.size() > maxChars) {
      t = t.left(maxChars) + localizeText(QStringLiteral("\n\n... (已截断预览)"));
    }
    return t;
  };

  if (ext == QStringLiteral("pdf")) {
#ifdef FFCHAN_HAS_QT_PDF
    QPdfDocument pdf;
    if (pdf.load(filePath) == QPdfDocument::Error::None && pdf.pageCount() > 0) {
      const int count = pdf.pageCount();
      const int idx = qBound(0, pageIndex, count - 1);
      const QSizeF ptSize = pdf.pagePointSize(idx);
      const double maxSide = qMax(ptSize.width(), ptSize.height());
      const double scale = (maxSide > 0.0) ? qBound(1.0, 1800.0 / maxSide, 3.0) : 2.0;
      const QSize pxSize(qMax(1, qRound(ptSize.width() * scale)), qMax(1, qRound(ptSize.height() * scale)));
      QImage rendered = pdf.render(idx, pxSize);
      if (!rendered.isNull()) {
        QImage pageImg(rendered.size(), QImage::Format_RGB32);
        pageImg.fill(Qt::white);
        QPainter p(&pageImg);
        p.drawImage(0, 0, rendered);
        p.end();
        const QString previewDir =
            (m_previewTempDir && m_previewTempDir->isValid()) ? m_previewTempDir->path() : QDir::tempPath();
        const QString previewPath = QDir(previewDir)
                                        .filePath(QStringLiteral("pdf_preview_%1_%2.png")
                                                      .arg(QString::number(static_cast<qulonglong>(qHash(filePath))))
                                                      .arg(idx));
        if (pageImg.save(previewPath, "PNG")) {
          res["mode"] = QStringLiteral("image");
          res["imageUrl"] = QUrl::fromLocalFile(previewPath).toString();
          res["pageCount"] = count;
          res["pageIndex"] = idx;
          res["pageText"] = pdf.getAllText(idx).text().trimmed();
          return res;
        }
      }
    }
#endif
    const QString pdftotextBin = QStandardPaths::findExecutable(QStringLiteral("pdftotext"));
    if (!pdftotextBin.isEmpty()) {
      QProcess proc;
      proc.start(pdftotextBin,
                 QStringList() << QStringLiteral("-enc") << QStringLiteral("UTF-8") << filePath << QStringLiteral("-"));
      bool pdfTextDone = false;
      QElapsedTimer pdfTextTimer;
      pdfTextTimer.start();
      while (!proc.waitForFinished(100)) {
        if (m_shuttingDown.load() || pdfTextTimer.elapsed() >= 8000) {
          proc.kill();
          proc.waitForFinished(200);
          break;
        }
      }
      pdfTextDone = (proc.exitCode() == 0);
      if (pdfTextDone) {
        const QString txt = QString::fromUtf8(proc.readAllStandardOutput()).trimmed();
        if (!txt.isEmpty()) {
          res["mode"] = QStringLiteral("plain");
          res["text"] = truncateText(txt);
          return res;
        }
      }
    }
    return res;
  }

  if (isWordOoxml(ext) || isPptOoxml(ext) || ext == QStringLiteral("odt") || ext == QStringLiteral("odp") ||
      ext == QStringLiteral("epub") || isMobiExt(ext)) {
    QString html, plain;
    bool ok = false;
    // Preview caps inline images off for huge docs so QML Text renders instantaneously
    if (isWordOoxml(ext))
      ok = extractDocxToHtmlAndText(filePath, html, plain, false);
    else if (isPptOoxml(ext))
      ok = extractPptxToHtmlAndText(filePath, html, plain);
    else if (ext == QStringLiteral("epub"))
      ok = extractEpubToHtmlAndText(filePath, html, plain, false);
    else if (isMobiExt(ext))
      ok = (extractMobiToHtmlAndText(filePath, html, plain, false) == MobiReadResult::Ok);
    else
      ok = extractOdfToHtmlAndText(filePath, html, plain);
    if (ok && !plain.trimmed().isEmpty()) {
      const int richLimit = qMin(maxChars, 12000);
      if (html.size() <= richLimit) {
        res["mode"] = QStringLiteral("richtext");
        res["text"] = html;
        res["plainText"] = truncateText(plain);
      } else {
        res["mode"] = QStringLiteral("plain");
        res["text"] = truncateText(plain);
      }
      return res;
    }
    return res;
  }

  if (ext == QLatin1String("ofd")) {
    const QString previewDir =
        (m_previewTempDir && m_previewTempDir->isValid()) ? m_previewTempDir->path() : QDir::tempPath();
    const QString previewPath = QDir(previewDir)
                                    .filePath(QStringLiteral("ofd_preview_%1_%2.png")
                                                  .arg(QString::number(static_cast<qulonglong>(qHash(filePath))))
                                                  .arg(qMax(0, pageIndex)));
    int pageCount = 0;
    int actualPage = 0;
    QString pageText;
    QString allPlain;
    if (renderOfdPreviewPage(filePath, pageIndex, previewPath, pageCount, actualPage, pageText, allPlain)) {
      res["mode"] = QStringLiteral("image");
      res["imageUrl"] = QUrl::fromLocalFile(previewPath).toString();
      res["pageCount"] = pageCount;
      res["pageIndex"] = actualPage;
      res["pageText"] = pageText;
      if (!allPlain.isEmpty())
        res["text"] = truncateText(allPlain);
      return res;
    }
    return res;
  }

  if (ext == QLatin1String("xps") || ext == QLatin1String("oxps")) {
    QString html, plain;
    if (extractXpsToHtmlAndText(filePath, html, plain) && !plain.trimmed().isEmpty()) {
      res["mode"] = QStringLiteral("plain");
      res["text"] = truncateText(plain);
      return res;
    }
    return res;
  }

  if (isLegacyOffice(ext) && ext != QLatin1String("xls") && ext != QLatin1String("xlt") && ext != QLatin1String("et") &&
      ext != QLatin1String("ett")) {
    QString html, plain;
    if (extractLegacyOfficeText(filePath, ext, html, plain) && !plain.trimmed().isEmpty()) {
      res["mode"] = QStringLiteral("plain");
      res["text"] = truncateText(plain);
      return res;
    }
    return res;
  }

  auto attachTablePreview = [&](const QList<QStringList> &rows, bool clipped) {
    QVariantList tableRows;
    int maxCols = 0;
    const int rowCap = qMin(rows.size(), 150);
    for (int r = 0; r < rowCap; ++r) {
      const int colCap = qMin(rows[r].size(), 32);
      maxCols = qMax(maxCols, colCap);
      tableRows.append(QVariant::fromValue(rows[r].mid(0, colCap)));
    }
    QString md = rowsToMarkdownTable(rows.mid(0, qMin(rows.size(), 100)));
    if (clipped)
      md += localizeText(QStringLiteral("\n... (仅预览前 100 行)\n"));
    res["mode"] = QStringLiteral("markdown");
    res["text"] = truncateText(md);
    res["plainText"] = serializeDelimited(rows.mid(0, rowCap), '\t');
    res["tableRows"] = tableRows;
    res["tableCols"] = maxCols;
  };

  if (isExcelOoxml(ext)) {
    QList<QStringList> rows;
    if (extractXlsxToRows(filePath, rows) && !rows.isEmpty()) {
      attachTablePreview(rows, rows.size() > 100);
      return res;
    }
    return res;
  }

  if (ext == QLatin1String("xls") || ext == QLatin1String("xlt") || ext == QLatin1String("xlsb") || isOdfExcel(ext) ||
      ext == QLatin1String("et") || ext == QLatin1String("ett")) {
    QString csvRaw;
    if (ext == QLatin1String("xls") || ext == QLatin1String("xlt") || ext == QLatin1String("et")) {
      const QString xls2csv = QStandardPaths::findExecutable(QStringLiteral("xls2csv"));
      if (!xls2csv.isEmpty()) {
        QProcess p;
        p.start(xls2csv, QStringList() << QStringLiteral("-d") << QStringLiteral("utf-8") << filePath);
        if (p.waitForFinished(8000) && p.exitCode() == 0) {
          csvRaw = QString::fromUtf8(p.readAllStandardOutput());
        }
      }
    }
    if (csvRaw.trimmed().isEmpty() && hasLibreOffice()) {
      QTemporaryFile tmpCsv(QDir::tempPath() + QStringLiteral("/ffchan_xlsprev_XXXXXX.csv"));
      if (tmpCsv.open()) {
        const QString csvPath = tmpCsv.fileName();
        tmpCsv.close();
        QString loErr;
        if (tryLibreOfficeConvert(filePath, ext, csvPath, QStringLiteral("csv"), loErr)) {
          QFile cf(csvPath);
          if (cf.open(QIODevice::ReadOnly | QIODevice::Text)) {
            csvRaw = QString::fromUtf8(cf.read(static_cast<qint64>(maxChars) * 4));
          }
        }
      }
    }
    if (!csvRaw.trimmed().isEmpty()) {
      const QList<QStringList> rows = parseDelimited(csvRaw, ',');
      if (!rows.isEmpty()) {
        attachTablePreview(rows, rows.size() > 100);
        return res;
      }
    }
    return res;
  }

  if (ext == QStringLiteral("csv") || ext == QStringLiteral("tsv")) {
    QFile f(filePath);
    if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
      QTextStream ts(&f);
      const QString raw = ts.read(maxChars * 2);
      QList<QStringList> rows = parseDelimited(raw, ext == QStringLiteral("tsv") ? '\t' : ',');
      if (!rows.isEmpty()) {
        attachTablePreview(rows, rows.size() > 100 || !ts.atEnd());
        return res;
      }
    }
    return res;
  }

  if (ext == QStringLiteral("md") || ext == QStringLiteral("markdown")) {
    const QString content = readTextPreview(filePath, maxChars);
    if (!content.isEmpty()) {
      res["mode"] = QStringLiteral("markdown");
      res["text"] = content;
    }
    return res;
  }

  if (ext == QStringLiteral("html") || ext == QStringLiteral("htm")) {
    QFile f(filePath);
    if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
      QTextStream ts(&f);
      const QString content = ts.read(maxChars * 2);
      if (!content.isEmpty()) {
        res["mode"] = QStringLiteral("richtext");
        res["text"] = content;
      }
    }
    return res;
  }

  if (ext == QStringLiteral("rtf")) {
    QFile f(filePath);
    if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
      const QString raw = QString::fromUtf8(f.read(static_cast<qint64>(maxChars) * 4));
      const QString plain = stripRtfToPlainText(raw);
      if (!plain.trimmed().isEmpty()) {
        res["mode"] = QStringLiteral("plain");
        res["text"] = truncateText(plain);
      }
    }
    return res;
  }

  const QString content = readTextPreview(filePath, maxChars);
  if (!content.isEmpty()) {
    res["mode"] = QStringLiteral("code");
    res["text"] = content;
  }
  return res;
}
void DocumentService::requestRichPreview(const QString &filePath, int pageIndex, bool force) {
  if (filePath.isEmpty() || !QFileInfo::exists(filePath))
    return;
  if (!hasPdfRender())
    return;

  const QFileInfo fi(filePath);
  const QString ext = fi.suffix().toLower();
  const bool isXps = (ext == QLatin1String("xps") || ext == QLatin1String("oxps"));
  // Excel OOXML (.xlsx/.xlsm/.xltx) renders natively in our white Excel-style grid (no slow PDF round-trip needed)
  const bool isOfficeDoc = isWordOoxml(ext) || isPptOoxml(ext) || isLegacyOffice(ext) || isOdfWord(ext) ||
                           isOdfPpt(ext) || isOdfExcel(ext) || ext == QLatin1String("rtf") ||
                           ext == QLatin1String("xlsb");
  if (!isXps && (!isOfficeDoc || !hasAnyOfficeEngine()))
    return;

  const QString cacheKey = QStringLiteral("%1_%2_%3")
                               .arg(qHash(fi.absoluteFilePath()))
                               .arg(fi.size())
                               .arg(fi.lastModified().toMSecsSinceEpoch());
  const QString previewBaseDir =
      (m_previewTempDir && m_previewTempDir->isValid()) ? m_previewTempDir->path() : QDir::tempPath();
  const QString cachedPdf = QDir(previewBaseDir).filePath(QStringLiteral("office_prev_%1.pdf").arg(cacheKey));

  const quint64 reqId = ++m_previewReqId;

  // Instant path: cached PDF already exists -> render requested page immediately!
  if (QFileInfo::exists(cachedPdf) && QFileInfo(cachedPdf).size() > 0) {
    if (m_previewLoading) {
      m_previewLoading = false;
      emit previewLoadingChanged();
    }
    const QVariantMap rendered = previewDocument(cachedPdf, pageIndex);
    if (rendered.value(QStringLiteral("mode")).toString() == QLatin1String("image")) {
      emit richPreviewReady(filePath, rendered);
    }
    return;
  }

  // A huge Office/RTF input needs a full engine → PDF pass before the first page
  // exists. Blocking the preview pool for minutes on load makes the whole page
  // look hung, so the first pass is skipped: QML shows the native text preview
  // plus a "preview anyway" affordance that calls back with force=true.
  if (!force && isPreviewTooLarge(filePath)) {
    if (m_previewLoading) {
      m_previewLoading = false;
      emit previewLoadingChanged();
    }
    emit richPreviewSkipped(filePath);
    return;
  }

  if (!m_previewLoading) {
    m_previewLoading = true;
    emit previewLoadingChanged();
  }

  const QString tmpPdf =
      QDir(previewBaseDir).filePath(QStringLiteral("office_prev_%1_%2.tmp.pdf").arg(cacheKey).arg(reqId));
  const bool preferLibre = hasLibreOffice();

  // Dedicated single-thread pool + QPointer guard: the destructor waits for this pool, so a
  // rich preview that is still running LibreOffice/Pandoc can never touch a destroyed object
  // (docs review D5/R3-P1-09).
  QPointer<DocumentService> guard(this);
  QThreadPool *pool = m_previewPool ? m_previewPool : QThreadPool::globalInstance();
  pool->start([guard, reqId, filePath, ext, pageIndex, cachedPdf, tmpPdf, preferLibre, isXps]() {
    if (!guard)
      return;
    if (guard->m_shuttingDown.load() || guard->m_previewReqId.load() != reqId)
      return;

    bool ok = false;
    QString err;
    if (isXps) {
      ok = tryXpsToPdf(filePath, tmpPdf, err);
    } else if (preferLibre) {
      ok = guard->tryLibreOfficeConvert(filePath, ext, tmpPdf, QStringLiteral("pdf"), err);
    }
    if (!ok && guard && !guard->m_shuttingDown.load() && guard->m_previewReqId.load() == reqId) {
      const QVariantMap conv = guard->convertDocument(filePath, tmpPdf, {});
      ok = conv.value(QStringLiteral("ok")).toBool();
    }

    QVariantMap rendered;
    if (ok && QFileInfo::exists(tmpPdf) && QFileInfo(tmpPdf).size() > 0) {
      QFile::remove(cachedPdf);
      if (QFile::rename(tmpPdf, cachedPdf)) {
        rendered = guard->previewDocument(cachedPdf, pageIndex);
      } else {
        rendered = guard->previewDocument(tmpPdf, pageIndex);
        QFile::remove(tmpPdf);
      }
    } else {
      QFile::remove(tmpPdf);
    }

    if (!guard || guard->m_shuttingDown.load())
      return;
    QMetaObject::invokeMethod(
        guard.data(),
        [guard, reqId, filePath, cachedPdf, rendered]() {
          if (!guard)
            return;
          if (QFileInfo::exists(cachedPdf) && !guard->m_previewTempPdfs.contains(cachedPdf)) {
            guard->m_previewTempPdfs.append(cachedPdf);
          }
          if (guard->m_previewReqId.load() != reqId)
            return;
          if (guard->m_previewLoading) {
            guard->m_previewLoading = false;
            emit guard->previewLoadingChanged();
          }
          if (rendered.value(QStringLiteral("mode")).toString() == QLatin1String("image")) {
            emit guard->richPreviewReady(filePath, rendered);
          }
        },
        Qt::QueuedConnection);
  });
}

void DocumentService::requestTextPreview(const QString &filePath, int pageIndex, int maxChars) {
  if (filePath.isEmpty() || !QFileInfo::exists(filePath))
    return;
  // Same single-thread preview pool as the rich preview; the QPointer guard
  // keeps a late task from touching a destroyed service (P2-10).
  QPointer<DocumentService> guard(this);
  QThreadPool *pool = m_previewPool ? m_previewPool : QThreadPool::globalInstance();
  pool->start([guard, filePath, pageIndex, maxChars]() {
    if (!guard || guard->m_shuttingDown.load())
      return;
    const QVariantMap result = guard->previewDocument(filePath, pageIndex, maxChars);
    if (!guard || guard->m_shuttingDown.load())
      return;
    QMetaObject::invokeMethod(
        guard.data(),
        [guard, filePath, pageIndex, result]() {
          if (!guard)
            return;
          emit guard->textPreviewReady(filePath, pageIndex, result);
        },
        Qt::QueuedConnection);
  });
}

} // namespace FFChan
