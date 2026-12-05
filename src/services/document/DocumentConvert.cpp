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

QVariantMap DocumentService::convertDocument(const QString &inputPath, const QString &outputPath,
                                             const QVariantMap &opts) const {
  QVariantMap res;
  res["ok"] = false;

  if (inputPath.isEmpty() || !QFileInfo::exists(inputPath)) {
    res["message"] = localizeText(QStringLiteral("输入文档不存在"));
    return res;
  }
  if (outputPath.isEmpty()) {
    res["message"] = localizeText(QStringLiteral("输出路径不能为空"));
    return res;
  }

  const QString inExt = QFileInfo(inputPath).suffix().toLower();
  const QString outExt = QFileInfo(outputPath).suffix().toLower();
  QString err;

  // Snapshot all engine state under the mutex once; conversion runs on worker threads while
  // detectEngines() may commit on the GUI thread (review P1-2/R3-P1-21).
  const QString enginePriority = this->enginePriority();
  const QString officeComName = this->officeComName();
  const QString wineOfficeName = this->wineOfficeName();

  // Never convert a file onto itself: engines (and the atomic writer) would replace the source
  // (DOCE3-16).
  const QString canonicalIn = QFileInfo(inputPath).canonicalFilePath();
  const QString canonicalOut = QFileInfo(outputPath).canonicalFilePath();
  if (!canonicalIn.isEmpty() && canonicalIn == canonicalOut) {
    res["message"] = localizeText(QStringLiteral("输出路径不能与输入文件相同，请选择其他文件名"));
    return res;
  }

  // Special pipeline: Export ANY Document / PDF -> Image (PNG / JPG / WebP)
  if (isImageTarget(outExt)) {
    const int dpi = opts.value("dpi", 150).toInt();
    const bool stitch = opts.value("stitchLongImage", true).toBool();
    const int stitchCols = opts.value("stitchCols", 1).toInt();
    const int stitchRows = opts.value("stitchRows", 0).toInt();
    // Optional indexed page naming shared with batch/code-shot: "output/index-regex" +
    // "output/index-replace" semantics. Empty options keep the legacy "<base>_pNN" names.
    const QString pageIndexRegex = opts.value(QStringLiteral("pageIndexRegex")).toString();
    const QString pageIndexReplace = opts.value(QStringLiteral("pageIndexReplace")).toString();

    if (inExt == "pdf") {
      if (tryRenderPdfToImages(inputPath, outputPath, outExt, dpi, stitch, err, stitchCols, stitchRows, pageIndexRegex,
                               pageIndexReplace)) {
        res["ok"] = true;
        res["engine"] = QStringLiteral("PDF Render");
        res["message"] = stitch ? localizeText(QStringLiteral("已导出为长图 · PDF Render"))
                                : localizeText(QStringLiteral("已按页导出为图片 · PDF Render"));
        return res;
      }
      res["message"] = err;
      return res;
    }

    if (inExt == "ofd") {
      if (tryRenderOfdToImages(inputPath, outputPath, outExt, dpi, stitch, err, stitchCols, stitchRows, pageIndexRegex,
                               pageIndexReplace)) {
        res["ok"] = true;
        res["engine"] = QStringLiteral("OFD Render");
        res["message"] = stitch ? localizeText(QStringLiteral("已导出为长图 · OFD Render"))
                                : localizeText(QStringLiteral("已按页导出为图片 · OFD Render"));
        return res;
      }
      res["message"] = err;
      return res;
    }

    // For non-PDF docs: convert to intermediate temp PDF first, then render to images!
    QTemporaryFile tmpPdf(QDir::tempPath() + "/ffchan_doc2img_XXXXXX.pdf");
    if (tmpPdf.open()) {
      const QString pdfPath = tmpPdf.fileName();
      tmpPdf.close();

      QVariantMap pdfRes = convertDocument(inputPath, pdfPath, {});
      const QString pdfLog = pdfRes.value(QStringLiteral("log")).toString();
      if (!pdfLog.isEmpty())
        res["log"] = pdfLog;
      if (pdfRes.value("ok").toBool()) {
        if (tryRenderPdfToImages(pdfPath, outputPath, outExt, dpi, stitch, err, stitchCols, stitchRows, pageIndexRegex,
                                 pageIndexReplace)) {
          const QString eng = pdfRes.value("engine").toString() + QStringLiteral(" + Render");
          res["ok"] = true;
          res["engine"] = eng;
          res["message"] = QStringLiteral("%1 · %2").arg(stitch ? localizeText(QStringLiteral("已导出为长图"))
                                                                : localizeText(QStringLiteral("已按页导出为图片")),
                                                         eng);
          return res;
        }
      } else {
        err = pdfRes.value("message").toString();
      }
    }
    res["message"] = err.isEmpty() ? localizeText(QStringLiteral("文档导出图片失败")) : err;
    return res;
  }

  // Scanned / image-only PDFs contain no text layer: Word/WPS "PDF Reflow" then stalls until the
  // 60 s COM timeout and LibreOffice imports hundreds of page images for nothing. Probe once and
  // fail fast with an actionable message instead of burning minutes in the queue.
  const bool pdfTextTarget = inExt == QLatin1String("pdf") && (outExt == "txt" || outExt == "md" || outExt == "html" ||
                                                               outExt == "docx" || outExt == "doc" || outExt == "rtf");
  if (pdfTextTarget) {
    const PdfTextLayerState textLayer = probePdfTextLayer(inputPath);
    if (textLayer == PdfTextLayerState::Encrypted) {
      res["message"] = localizeText(QStringLiteral(
          "该 PDF 已加密或受权限保护，无法读取内容；请先用 PDF 阅读器解除保护并「另存为」无密码文件后重试"));
      return res;
    }
    if (textLayer == PdfTextLayerState::NoText) {
      res["message"] = localizeText(QStringLiteral(
          "该 PDF 没有文本层（扫描件或纯图片），Word/WPS 也提取不到文字。可先把目标格式改为图片（PNG/JPG）导出"
          "页面，再用 OCR 工具识别；或使用带 OCR 的 PDF 软件处理后重试"));
      return res;
    }
  }

  // Every document engine writes to a staging file next to the target; it is validated (magic /
  // minimum structure) and only then atomically renamed over the target. A failed or garbage
  // conversion therefore never truncates an existing user file (docs review D6/D16/R3-P1-04).
  const QString workPath = stagingPathForOutput(outputPath);
  struct StagingGuard {
    QString path;
    bool published = false;
    ~StagingGuard() {
      if (!published)
        QFile::remove(path);
    }
  } staging{workPath};
  auto publish = [&]() -> bool {
    QString publishError;
    if (!publishStagedOutput(workPath, outputPath, outExt, publishError)) {
      err = publishError;
      res["message"] = publishError;
      return false;
    }
    staging.published = true;
    return true;
  };

  static const QStringList dataFormats = {"csv", "tsv", "json", "yaml", "yml"};
  const bool pureDataPair = dataFormats.contains(inExt) && dataFormats.contains(outExt);
  static const QStringList pandocFriendly = {"md",  "markdown", "html", "htm",  "docx", "odt", "epub",
                                             "rst", "tex",      "org",  "adoc", "rtf",  "txt"};
  const bool pandocRichPair =
      hasPandoc() && inExt != outExt && pandocFriendly.contains(inExt) && pandocFriendly.contains(outExt) &&
      outExt != QLatin1String("txt") &&
      !((inExt == QLatin1String("md") || inExt == QLatin1String("markdown")) && outExt == QLatin1String("html"));
  static const QStringList loFriendlyIn = {"docx", "docm", "dotx", "dotm", "doc",  "dot",  "odt",  "ott",  "fodt",
                                           "rtf",  "wps",  "wpt",  "pptx", "pptm", "ppsx", "ppsm", "potx", "potm",
                                           "ppam", "sldx", "sldm", "ppt",  "pps",  "pot",  "odp",  "otp",  "fodp",
                                           "dps",  "dpt",  "xlsx", "xlsm", "xltx", "xltm", "xlam", "xlsb", "xls",
                                           "xlt",  "ods",  "ots",  "fods", "et",   "ett",  "pdf",  "html", "htm"};
  const bool loPreferredPair = hasLibreOffice() && loFriendlyIn.contains(inExt) && outExt != QLatin1String("md") &&
                               outExt != QLatin1String("json") && outExt != QLatin1String("yaml") &&
                               outExt != QLatin1String("ofd");

  QStringList traceLog;
  QString preferredFailNote;

  auto finalizeSuccess = [&](const QString &engineLabel, const QString &msgBase) -> bool {
    if (!publish()) {
      traceLog << QStringLiteral("[%1] %2").arg(engineLabel, err);
      return false;
    }
    res["ok"] = true;
    res["engine"] = engineLabel;
    res["message"] = preferredFailNote.isEmpty() ? msgBase : QStringLiteral("%1（%2）").arg(msgBase, preferredFailNote);
    if (!traceLog.isEmpty())
      res["log"] = traceLog.join(QLatin1Char('\n'));
    return true;
  };

  auto runNative = [&]() -> bool {
    QFile::remove(workPath); // never let a previous engine's leftovers count as success
    QString e;
    if (tryNativeConvert(inputPath, inExt, workPath, outExt, e)) {
      return finalizeSuccess(QStringLiteral("Native"), localizeText(QStringLiteral("转换完成 · 内置引擎")));
    }
    if (!e.isEmpty()) {
      err = e;
      traceLog << QStringLiteral("[Native] %1").arg(e);
    }
    return false;
  };
  auto runWinOffice = [&]() -> bool {
    if (!hasOfficeCom())
      return false;
    QFile::remove(workPath);
    QString e;
    if (tryWindowsOfficeComConvert(inputPath, inExt, workPath, outExt, e)) {
      return finalizeSuccess(officeComName, localizeText(QStringLiteral("转换完成 · %1")).arg(officeComName));
    }
    if (!e.isEmpty()) {
      err = e;
      traceLog << QStringLiteral("[%1] %2").arg(officeComName, e);
      if (enginePriority == QLatin1String("office"))
        preferredFailNote = localizeText(QStringLiteral("本机 Office 回退，详见日志"));
    }
    return false;
  };
  auto runLinuxWps = [&]() -> bool {
    if (!hasLinuxWps())
      return false;
    QFile::remove(workPath);
    QString e;
    if (tryLinuxWpsConvert(inputPath, inExt, workPath, outExt, e)) {
      return finalizeSuccess(QStringLiteral("Linux WPS"), localizeText(QStringLiteral("转换完成 · Linux WPS")));
    }
    if (!e.isEmpty()) {
      err = e;
      traceLog << QStringLiteral("[Linux WPS] %1").arg(e);
      if (enginePriority == QLatin1String("linux-wps"))
        preferredFailNote = localizeText(QStringLiteral("Linux WPS 失败已回退，详见日志"));
    }
    return false;
  };
  auto runWineOffice = [&]() -> bool {
    if (!hasWineOffice())
      return false;
    QFile::remove(workPath);
    QString e;
    if (tryWineOfficeConvert(inputPath, inExt, workPath, outExt, e)) {
      return finalizeSuccess(wineOfficeName, localizeText(QStringLiteral("转换完成 · %1")).arg(wineOfficeName));
    }
    if (!e.isEmpty()) {
      err = e;
      traceLog << QStringLiteral("[%1] %2").arg(wineOfficeName, e);
      if (enginePriority == QLatin1String("wine-office") || enginePriority == QLatin1String("office")) {
        preferredFailNote = localizeText(QStringLiteral("Wine Office 失败已回退，详见日志"));
      }
    }
    return false;
  };
  auto runAllOffice = [&]() -> bool {
    if (runWinOffice())
      return true;
    if (runLinuxWps())
      return true;
    if (runWineOffice())
      return true;
    return false;
  };
  auto runPandoc = [&](bool forceAllFriendly) -> bool {
    const bool allow = forceAllFriendly
                           ? (hasPandoc() && pandocFriendly.contains(inExt) && pandocFriendly.contains(outExt))
                           : pandocRichPair;
    if (!allow)
      return false;
    QFile::remove(workPath);
    QString e;
    if (tryPandocConvert(inputPath, workPath, e)) {
      return finalizeSuccess(QStringLiteral("Pandoc"), localizeText(QStringLiteral("转换完成 · Pandoc")));
    }
    if (!e.isEmpty()) {
      err = e;
      traceLog << QStringLiteral("[Pandoc] %1").arg(e);
    }
    return false;
  };
  auto runLibre = [&](bool forceAny) -> bool {
    if (!(forceAny ? hasLibreOffice() : loPreferredPair))
      return false;
    QFile::remove(workPath);
    QString e;
    if (tryLibreOfficeConvert(inputPath, inExt, workPath, outExt, e)) {
      return finalizeSuccess(QStringLiteral("LibreOffice"), localizeText(QStringLiteral("转换完成 · LibreOffice")));
    }
    if (!e.isEmpty()) {
      err = e;
      traceLog << QStringLiteral("[LibreOffice] %1").arg(e);
    }
    return false;
  };

  // OFD is a fixed-layout package handled by our native OFD parser + vector/raster renderer:
  // Word/WPS COM cannot open it and LibreOffice cannot read it, so handle it natively without
  // burning 60 s on Office COM timeouts.
  if (inExt == QLatin1String("ofd")) {
    if (outExt == QLatin1String("xps")) {
      QTemporaryFile tmpPdf(QDir::tempPath() + QStringLiteral("/ffchan_ofd2xps_XXXXXX.pdf"));
      if (tmpPdf.open()) {
        const QString pdfPath = tmpPdf.fileName();
        tmpPdf.close();
        if (tryOfdToPdf(inputPath, pdfPath, err) && writePdfToXps(pdfPath, workPath, err) && publish()) {
          res["ok"] = true;
          res["engine"] = QStringLiteral("Native OFD + XPS");
          res["message"] = localizeText(QStringLiteral("转换完成 · Native OFD + XPS"));
          return res;
        }
      }
      res["message"] = err.isEmpty() ? localizeText(QStringLiteral("OFD 转换失败")) : err;
      return res;
    }
    if (runNative()) {
      if (outExt != QLatin1String("pdf")) {
        res["message"] = localizeText(QStringLiteral("转换完成 · 内置引擎（仅提取文字，版式不保留）"));
      }
      return res;
    }
    if (!traceLog.isEmpty())
      res["log"] = traceLog.join(QLatin1Char('\n'));
    res["message"] = err.isEmpty() ? localizeText(QStringLiteral("OFD 转换失败")) : err;
    return res;
  }

  // Honor user-selected engine priority when not in pure structured-data fast path
  if (pureDataPair && runNative())
    return res;
  if (outExt == QLatin1String("ofd") && runNative())
    return res;

  if (enginePriority == QLatin1String("native")) {
    if (runNative())
      return res;
    if (runAllOffice())
      return res;
    if (runPandoc(false))
      return res;
    if (runLibre(false))
      return res;
  } else if (enginePriority == QLatin1String("libreoffice")) {
    if (runLibre(false))
      return res;
    if (runAllOffice())
      return res;
    if (runPandoc(false))
      return res;
    if (runNative())
      return res;
  } else if (enginePriority == QLatin1String("pandoc")) {
    if (runPandoc(true))
      return res;
    if (runAllOffice())
      return res;
    if (runLibre(false))
      return res;
    if (runNative())
      return res;
  } else if (enginePriority == QLatin1String("linux-wps")) {
    if (runLinuxWps())
      return res;
    if (runWineOffice())
      return res;
    if (runLibre(false))
      return res;
    if (runPandoc(false))
      return res;
    if (runNative())
      return res;
  } else if (enginePriority == QLatin1String("wine-office")) {
    if (runWineOffice())
      return res;
    if (runLinuxWps())
      return res;
    if (runLibre(false))
      return res;
    if (runPandoc(false))
      return res;
    if (runNative())
      return res;
  } else if (enginePriority == QLatin1String("office")) {
    if (runAllOffice())
      return res;
    if (runLibre(false))
      return res;
    if (runPandoc(false))
      return res;
    if (runNative())
      return res;
  } else {
    // Default "auto": Office/WPS -> Pandoc rich pairs -> LibreOffice -> Enhanced Native.
    // Plain text/table extraction is more faithful (and far faster) in the native readers:
    // LibreOffice's CSV export only keeps the first worksheet and docx/pdf->txt can wait 60 s
    // (docs review R3-P1-05, D11, DOCE3-07).
    const bool spreadsheetInput = isSpreadsheetExt(inExt);
    const bool plainDataTarget = outExt == QLatin1String("csv") || outExt == QLatin1String("tsv") ||
                                 outExt == QLatin1String("txt") || outExt == QLatin1String("md") ||
                                 outExt == QLatin1String("html") || outExt == QLatin1String("json") ||
                                 outExt == QLatin1String("yaml");
    const bool officeTextTarget =
        (outExt == QLatin1String("txt") || outExt == QLatin1String("md") || outExt == QLatin1String("html")) &&
        (isWordOoxml(inExt) || isPptOoxml(inExt) || isExcelOoxml(inExt) || isOdfWord(inExt) || isOdfExcel(inExt) ||
         isOdfPpt(inExt) || inExt == QLatin1String("pdf"));
    const bool preferNativeFirst =
        (spreadsheetInput && plainDataTarget) || officeTextTarget || outExt == QLatin1String("txt");
    // The full engine chain always runs, even for huge bodies: which engine can
    // actually lay out a pathological document is not predictable (WPS may win
    // where LibreOffice crawls), and the per-engine timeouts are already scaled
    // by size, so silently dropping engines only removes chances. The native
    // reader still fails fast with the accurate "content too large" message.
    if (runAllOffice())
      return res;
    if (runPandoc(false))
      return res;
    if (preferNativeFirst && runNative())
      return res;
    if (runLibre(false))
      return res;
    if (runNative())
      return res;
  }

  // Pandoc -> HTML -> Native PDF fallback (for rst/org/tex/adoc -> pdf without LibreOffice)
  if (outExt == "pdf" && hasPandoc() && pandocFriendly.contains(inExt)) {
    QTemporaryFile tmpHtml(QDir::tempPath() + "/ffchan_pd_XXXXXX.html");
    if (tmpHtml.open()) {
      const QString htmlPath = tmpHtml.fileName();
      tmpHtml.close();
      if (tryPandocConvert(inputPath, htmlPath, err)) {
        QFile hf(htmlPath);
        if (hf.open(QIODevice::ReadOnly | QIODevice::Text)) {
          QTextDocument doc;
          doc.setHtml(QString::fromUtf8(hf.readAll()));
          if (renderTextDocToPdf(doc, workPath) && publish()) {
            res["ok"] = true;
            res["engine"] = QStringLiteral("Pandoc + PDF");
            res["message"] = localizeText(QStringLiteral("转换完成 · Pandoc + PDF"));
            return res;
          }
        }
      }
    }
  }

  // Final LibreOffice catch-all
  if (runLibre(true))
    return res;

  // Native PDF -> OFD or Any Document -> temp PDF -> OFD pipeline
  if (outExt == QLatin1String("ofd")) {
    if (inExt == QLatin1String("pdf")) {
      if (writePdfToOfd(inputPath, workPath, err) && publish()) {
        res["ok"] = true;
        res["engine"] = QStringLiteral("Native OFD");
        res["message"] = localizeText(QStringLiteral("转换完成 · Native OFD"));
        return res;
      }
    } else {
      QTemporaryFile tmpPdf(QDir::tempPath() + QStringLiteral("/ffchan_doc2ofd_XXXXXX.pdf"));
      if (tmpPdf.open()) {
        const QString pdfPath = tmpPdf.fileName();
        tmpPdf.close();
        const QVariantMap pdfRes = convertDocument(inputPath, pdfPath, {});
        if (pdfRes.value(QStringLiteral("ok")).toBool() && writePdfToOfd(pdfPath, workPath, err) && publish()) {
          const QString eng = pdfRes.value(QStringLiteral("engine")).toString() + QStringLiteral(" + OFD");
          res["ok"] = true;
          res["engine"] = eng;
          res["message"] = localizeText(QStringLiteral("转换完成 · %1")).arg(eng);
          return res;
        }
      }
    }
  }

  // Native PDF -> XPS or Any Document -> temp PDF -> XPS pipeline (works on Linux & Windows without Office!)
  if (outExt == QLatin1String("xps")) {
    if (inExt == QLatin1String("pdf")) {
      if (writePdfToXps(inputPath, workPath, err) && publish()) {
        res["ok"] = true;
        res["engine"] = QStringLiteral("Native XPS");
        res["message"] = localizeText(QStringLiteral("转换完成 · Native XPS"));
        return res;
      }
    } else {
      QTemporaryFile tmpPdf(QDir::tempPath() + QStringLiteral("/ffchan_doc2xps_XXXXXX.pdf"));
      if (tmpPdf.open()) {
        const QString pdfPath = tmpPdf.fileName();
        tmpPdf.close();
        const QVariantMap pdfRes = convertDocument(inputPath, pdfPath, {});
        if (pdfRes.value(QStringLiteral("ok")).toBool() && writePdfToXps(pdfPath, workPath, err) && publish()) {
          const QString eng = pdfRes.value(QStringLiteral("engine")).toString() + QStringLiteral(" + XPS");
          res["ok"] = true;
          res["engine"] = eng;
          res["message"] = localizeText(QStringLiteral("转换完成 · %1")).arg(eng);
          return res;
        }
      }
    }
  }

  if (!traceLog.isEmpty())
    res["log"] = traceLog.join(QLatin1Char('\n'));
  QString message;
  if (!err.isEmpty()) {
    message = std::move(err);
  } else if (inExt == "ppt" || inExt == "pptx" || inExt == "odp" || inExt == "xls" || inExt == "xlsx" ||
             inExt == "ods" || inExt == "doc" || inExt == "pdf" || outExt == "pptx" || outExt == "xlsx") {
    message = localizeText(QStringLiteral("该办公二进制格式需要 LibreOffice 或 Office/WPS 支持"));
  } else {
    message = localizeText(QStringLiteral("暂不支持从 .%1 直接转换到 .%2")).arg(inExt, outExt);
  }
  res["message"] = message;
  return res;
}

} // namespace FFChan
