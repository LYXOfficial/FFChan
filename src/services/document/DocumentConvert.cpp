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
#include <QElapsedTimer>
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
#include "services/document/DocumentPdfMetadata.h"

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

  if (!validateInputDocument(inputPath, inExt, err)) {
    res["message"] = err;
    return res;
  }

  const int overrideTimeoutSec = m_conversionTimeoutSec.load();
  const qint64 overrideTimeoutMs = overrideTimeoutSec > 0 ? static_cast<qint64>(overrideTimeoutSec) * 1000 : 0;
  QElapsedTimer conversionTimer;
  conversionTimer.start();
  ScopedConversionAbort abortScope([this, &conversionTimer, overrideTimeoutMs]() {
    return m_shuttingDown.load() || m_abortConversion.load() ||
           (overrideTimeoutMs > 0 && conversionTimer.elapsed() >= overrideTimeoutMs);
  });

  // Snapshot all engine state under the mutex once; conversion runs on worker threads while
  // detectEngines() may commit on the GUI thread (review P1-2/R3-P1-21).
  const QString enginePriority = this->enginePriority();
  const QString officeComName = this->officeComName();
  const QString wineOfficeName = this->wineOfficeName();
  QString pdftoppmPath;
  {
    QMutexLocker locker(&m_engineMutex);
    pdftoppmPath = m_pdftoppmPath;
  }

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
    const int stitchMargin = opts.value("stitchMargin", 0).toInt();
    const int stitchGap = opts.value("stitchGap", 16).toInt();
    const QString stitchPaper = opts.value(QStringLiteral("stitchPaper"), QStringLiteral("auto")).toString();
    const QString stitchOrientation =
        opts.value(QStringLiteral("stitchOrientation"), QStringLiteral("auto")).toString();
    // Optional indexed page naming shared with batch/code-shot: "output/index-regex" +
    // "output/index-replace" semantics. Empty options keep the legacy "<base>_pNN" names.
    const QString pageIndexRegex = opts.value(QStringLiteral("pageIndexRegex")).toString();
    const QString pageIndexReplace = opts.value(QStringLiteral("pageIndexReplace")).toString();

    if (inExt == "pdf") {
      if (tryRenderPdfToImages(inputPath, outputPath, outExt, dpi, stitch, err, stitchCols, stitchRows, pageIndexRegex,
                               pageIndexReplace, stitchMargin, stitchGap, stitchPaper, stitchOrientation)) {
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
                               pageIndexReplace, stitchMargin, stitchGap, stitchPaper, stitchOrientation)) {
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
                                 pageIndexReplace, stitchMargin, stitchGap, stitchPaper, stitchOrientation)) {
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

  // Scanned / image-only PDFs contain no text layer: Word/WPS "PDF Reflow" stalls until the
  // COM timeout, and LibreOffice imports page images slowly. Probe once: refuse pure-text
  // targets (txt/md) immediately, and route image-capable document targets directly to the
  // native PDF-page image embedder instead of burning minutes in external engines.
  const bool pdfPlainTextTarget = inExt == QLatin1String("pdf") && (outExt == "txt" || outExt == "md");
  const bool pdfImageEmbedTarget = inExt == QLatin1String("pdf") && isPdfImageEmbedTarget(outExt);
  bool scannedPdfImageExport = false;
  if (pdfPlainTextTarget || pdfImageEmbedTarget) {
    const PdfTextLayerState textLayer = probePdfTextLayer(inputPath);
    if (textLayer == PdfTextLayerState::Encrypted) {
      res["message"] = localizeText(QStringLiteral(
          "该 PDF 已加密或受权限保护，无法读取内容；请先用 PDF 阅读器解除保护并「另存为」无密码文件后重试"));
      return res;
    }
    if (textLayer == PdfTextLayerState::NoText) {
      if (pdfPlainTextTarget) {
        res["message"] = localizeText(QStringLiteral(
            "该 PDF 没有文本层（扫描件或纯图片），无法直接提取为纯文本。可先把目标格式改为图片（PNG/JPG）导出"
            "页面，再用 OCR 工具识别，或改用 DOCX/HTML/ODT 等支持图片的格式导出"));
        return res;
      }
      scannedPdfImageExport = true;
    }
  }

  // DRM-protected Kindle containers: no engine can read them, but LibreOffice imports the raw
  // PalmDB records as text and reports success with garbage (verified on libmobi's DRM fixtures).
  // Refuse before the engine chain with the same message the native reader would give.
  if (isMobiExt(inExt)) {
    bool mobiEncrypted = false;
    if (probeMobiEncryption(inputPath, mobiEncrypted) && mobiEncrypted) {
      res["message"] = mobiDrmBlockedMessage();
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
  auto publishWithBackend = [&](const QString &backendName) -> bool {
    const QString pdfMetaMode = opts.value(QStringLiteral("pdfMetadataMode"), QStringLiteral("preserve")).toString();
    if (outExt == QLatin1String("pdf")) {
      const QString effectiveBackend =
          (backendName.isEmpty() || backendName == QLatin1String("Native")) ? QStringLiteral("Qt") : backendName;
      const QString defaultProducer =
          QStringLiteral("FFChan " FFCHAN_VERSION_STRING " with %1").arg(effectiveBackend);
      if (pdfMetaMode == QLatin1String("edit") || pdfMetaMode == QLatin1String("clear")) {
        QVariantMap pdfFields = opts.value(QStringLiteral("pdfMetadataFields")).toMap();
        // When actually converting a non-PDF document to PDF and the user edited
        // metadata without specifying Producer, stamp `FFChan <ver> with <backend>`.
        if (pdfMetaMode == QLatin1String("edit") && inExt != QLatin1String("pdf") &&
            pdfFields.value(QStringLiteral("producer")).toString().trimmed().isEmpty()) {
          pdfFields[QStringLiteral("producer")] = defaultProducer;
        }
        QString metaErr;
        if (!applyPdfMetadataToFile(workPath, workPath, pdfMetaMode, pdfFields, &metaErr)) {
          err = metaErr.isEmpty() ? localizeText(QStringLiteral("PDF 元数据写入失败")) : metaErr;
          res["message"] = err;
          return false;
        }
      } else if (inExt != QLatin1String("pdf")) {
        applyPdfMetadataToFile(workPath, workPath, QStringLiteral("edit"),
                               QVariantMap{{QStringLiteral("producer"), defaultProducer}}, nullptr);
      }
    }
    QString publishError;
    if (!publishStagedOutput(workPath, outputPath, outExt, publishError)) {
      publishError.replace(workPath, outputPath);
      err = publishError;
      res["message"] = publishError;
      return false;
    }
    staging.published = true;
    return true;
  };
  auto publish = [&]() -> bool { return publishWithBackend(QStringLiteral("Qt")); };

  // Lossless PDF -> PDF metadata update / clear / stream copy via ISO 32000-1
  // incremental update (zero page re-rendering, no external engine required).
  if (inExt == QLatin1String("pdf") && outExt == QLatin1String("pdf")) {
    const QString pdfMetaMode = opts.value(QStringLiteral("pdfMetadataMode"), QStringLiteral("preserve")).toString();
    QString metaErr;
    if (!applyPdfMetadataToFile(inputPath, workPath, pdfMetaMode,
                                opts.value(QStringLiteral("pdfMetadataFields")).toMap(), &metaErr)) {
      res["message"] = metaErr.isEmpty() ? localizeText(QStringLiteral("PDF 元数据写入失败")) : metaErr;
      return res;
    }
    QString publishError;
    if (!publishStagedOutput(workPath, outputPath, outExt, publishError)) {
      publishError.replace(workPath, outputPath);
      res["message"] = publishError;
      return res;
    }
    staging.published = true;
    res["ok"] = true;
    res["engine"] = QStringLiteral("PDF Metadata");
    if (pdfMetaMode == QLatin1String("clear"))
      res["message"] = localizeText(QStringLiteral("已无损清除 PDF 元数据"));
    else if (pdfMetaMode == QLatin1String("edit"))
      res["message"] = localizeText(QStringLiteral("已无损写入 PDF 元数据"));
    else
      res["message"] = localizeText(QStringLiteral("已无损复制 PDF"));
    return res;
  }

  if (scannedPdfImageExport) {
    PdfImageEmbedOptions embedOpts;
    embedOpts.requestedDpi = opts.value(QStringLiteral("dpi"), 150).toInt();
    embedOpts.pdftoppmPath = std::move(pdftoppmPath);
    embedOpts.displayOutputPath = outputPath;
    embedOpts.shouldAbort = []() { return isConversionAborted(); };
    QString renderErr;
    if (exportScannedPdfWithImages(inputPath, workPath, outExt, embedOpts, renderErr)) {
      if (publish()) {
        res["ok"] = true;
        res["engine"] = QStringLiteral("PDF Image Embed");
        QString msg =
            localizeText(QStringLiteral("转换完成 · 已将扫描页作为图片嵌入（原 PDF 无文本层，不含可编辑文字）"));
        if (embedOpts.pageDownsampled) {
          msg += QStringLiteral(" · ") +
                 localizeText(QStringLiteral("部分页面受单页 16 MP 上限限制，实际降至 %1 DPI")).arg(embedOpts.minEffectiveDpi);
        } else if (embedOpts.dpiClamped) {
          msg += QStringLiteral(" · ") +
                 localizeText(QStringLiteral("请求 DPI 超出范围，已调整为 %1 DPI")).arg(embedOpts.appliedDpi);
        }
        res["message"] = msg;
        return res;
      }
    } else {
      err = renderErr.isEmpty() ? localizeText(QStringLiteral("无法将 PDF 渲染为图片")) : renderErr;
    }
    if (!err.isEmpty()) {
      err.replace(workPath, outputPath);
      res["message"] = err;
    }
    return res;
  }

  static const QStringList dataFormats = {"csv", "tsv", "json", "yaml", "yml"};
  const bool pureDataPair = dataFormats.contains(inExt) && dataFormats.contains(outExt);
  // Kindle containers are readable only by the native reader. No Office/WPS/LibreOffice/Pandoc
  // filter understands PalmDB, and LibreOffice silently imports the raw records as text and
  // reports success with binary garbage, so the engine chain must never see the .mobi path.
  // The HTML -> Word bridge below is unaffected: it re-enters with a .html input.
  const bool kindleContainer = isMobiExt(inExt);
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
    if (!publishWithBackend(engineLabel)) {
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
    if (isConversionAborted())
      return false;
    QFile::remove(workPath); // never let a previous engine's leftovers count as success
    QString e;
    if (tryNativeConvert(inputPath, inExt, workPath, outExt, e)) {
      // The native Word writers only emit paragraphs: when a structured input had to fall back
      // to them (no Pandoc / Office / LibreOffice installed), say so instead of reporting a
      // silent success. Plain-text and table inputs are expected to lose layout.
      const bool wordFlowOut = outExt == QLatin1String("docx") || outExt == QLatin1String("doc") ||
                               outExt == QLatin1String("rtf") || outExt == QLatin1String("odt");
      const bool plainSource = inExt == QLatin1String("txt") || inExt == QLatin1String("csv") ||
                               inExt == QLatin1String("tsv") || inExt == QLatin1String("json") ||
                               inExt == QLatin1String("yaml") || inExt == QLatin1String("yml") ||
                               inExt == QLatin1String("xml") || isSpreadsheetExt(inExt);
      const QString doneMsg =
          (wordFlowOut && !plainSource)
              ? localizeText(QStringLiteral("转换完成 · 内置引擎（仅提取文字，版式不保留）"))
              : localizeText(QStringLiteral("转换完成 · 内置引擎"));
      return finalizeSuccess(QStringLiteral("Native"), doneMsg);
    }
    if (!e.isEmpty()) {
      err = e;
      traceLog << QStringLiteral("[Native] %1").arg(e);
    }
    return false;
  };
  auto runWinOffice = [&]() -> bool {
    if (isConversionAborted() || kindleContainer || !hasOfficeCom())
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
    if (isConversionAborted() || kindleContainer || !hasLinuxWps())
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
    if (isConversionAborted() || kindleContainer || !hasWineOffice())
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
    if (isConversionAborted() || kindleContainer)
      return false;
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
    if (isConversionAborted() || kindleContainer || !(forceAny ? hasLibreOffice() : loPreferredPair))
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

  document::ConvertEnginePhase phase;
  phase.inputPath = inputPath;
  phase.outputPath = outputPath;
  phase.inExt = inExt;
  phase.outExt = outExt;
  phase.enginePriority = enginePriority;
  phase.workPath = workPath;
  phase.pureDataPair = pureDataPair;
  phase.pandocFriendly = &pandocFriendly;
  phase.publish = publish;
  phase.runNative = runNative;
  phase.runAllOffice = runAllOffice;
  phase.runLinuxWps = runLinuxWps;
  phase.runWineOffice = runWineOffice;
  phase.runPandoc = runPandoc;
  phase.runLibre = runLibre;
  QVariantMap result = convertEnginePhase(phase, res, err, traceLog);
  // Engine errors quote the staging file (e.g. "cannot write target: out/.x.ffchan-1.pdf");
  // redact it from both the message and every log line so queue history/details
  // never expose the temporary name.
  if (result.contains(QStringLiteral("log"))) {
    result[QStringLiteral("log")] =
        redactStagingPath(result.value(QStringLiteral("log")).toString(), workPath, outputPath);
  }
  if (result.contains(QStringLiteral("message"))) {
    result[QStringLiteral("message")] =
        redactStagingPath(result.value(QStringLiteral("message")).toString(), workPath, outputPath);
  }
  return result;
}

} // namespace FFChan
