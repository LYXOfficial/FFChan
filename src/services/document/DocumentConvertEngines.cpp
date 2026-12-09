#include "core/Localization.h"
#include "services/DocumentService.h"
#include "services/document/DocumentInternals.h"

#include <QDir>
#include <QFile>
#include <QStringList>
#include <QTemporaryFile>
#include <QTextDocument>
#include <QVariantMap>

#include <utility>

namespace FFChan {

using namespace document;

QVariantMap DocumentService::convertEnginePhase(const document::ConvertEnginePhase &phase, QVariantMap &res,
                                                QString &err, QStringList &traceLog) const {
  const QString &inputPath = phase.inputPath;
  const QString &outputPath = phase.outputPath;
  const QString &inExt = phase.inExt;
  const QString &outExt = phase.outExt;
  const QString &enginePriority = phase.enginePriority;
  const QString &workPath = phase.workPath;
  const bool pureDataPair = phase.pureDataPair;
  const QStringList &pandocFriendly = *phase.pandocFriendly;
  const auto &publish = phase.publish;
  const auto &runNative = phase.runNative;
  const auto &runAllOffice = phase.runAllOffice;
  const auto &runLinuxWps = phase.runLinuxWps;
  const auto &runWineOffice = phase.runWineOffice;
  const auto &runPandoc = phase.runPandoc;
  const auto &runLibre = phase.runLibre;

  // OFD is a fixed-layout package handled by our native OFD parser + vector/raster renderer.
  // Office/WPS COM and LibreOffice cannot open .ofd directly, so it never enters the normal
  // engine chain. Editable Word targets still need a *flow* document, which no native writer
  // produces: render once to a lossless vector PDF, then re-enter the ordinary PDF -> Word
  // chain (Word "PDF Reflow", WPS, or LibreOffice writer_pdf_import) to rebuild layout.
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

    // Fixed-layout -> flow bridge for editable Word targets. With no reflow engine installed
    // the render below would only waste time and land on the same plain-text writer, so it is
    // gated on an actual engine being available (and on the user not forcing "native only").
    const bool flowWordTarget =
        outExt == QLatin1String("docx") || outExt == QLatin1String("doc") || outExt == QLatin1String("rtf");
    const bool reflowEngineAvailable = enginePriority != QLatin1String("native") &&
                                       (hasOfficeCom() || hasWineOffice() || hasLinuxWps() || hasLibreOffice());
    if (flowWordTarget && reflowEngineAvailable) {
      // Only bridge documents that actually carry Unicode text: a scanned/image OFD would
      // render into a PDF with no text layer, wasting a full render and producing an empty
      // Word file. Falling through to runNative() reports the precise reason instead
      // (encrypted / glyph-only / no text).
      QString probeHtml;
      QString probePlain;
      if (extractOfdToHtmlAndText(inputPath, probeHtml, probePlain) == OfdReadResult::Ok) {
        QTemporaryFile tmpPdf(QDir::tempPath() + QStringLiteral("/ffchan_ofd2word_XXXXXX.pdf"));
        if (tmpPdf.open()) {
          const QString pdfPath = tmpPdf.fileName();
          tmpPdf.close();
          QString pdfErr;
          if (tryOfdToPdf(inputPath, pdfPath, pdfErr)) {
            // Reuse the whole PDF -> Word chain (engine priority, text-layer probe, 180 s COM
            // timeout, staging + atomic publish) instead of duplicating it here.
            const QVariantMap bridged = convertDocument(pdfPath, outputPath, {});
            if (bridged.value(QStringLiteral("ok")).toBool()) {
              const QString eng =
                  QStringLiteral("Native OFD + %1").arg(bridged.value(QStringLiteral("engine")).toString());
              res["ok"] = true;
              res["engine"] = eng;
              res["message"] = localizeText(QStringLiteral("转换完成 · %1")).arg(eng);
              const QString bridgeLog = bridged.value(QStringLiteral("log")).toString();
              if (!bridgeLog.isEmpty())
                res["log"] = bridgeLog;
              return res;
            }
            const QString bridgeErr = bridged.value(QStringLiteral("message")).toString();
            if (!bridgeErr.isEmpty()) {
              err = bridgeErr;
              traceLog << QStringLiteral("[OFD → PDF → Word] %1").arg(bridgeErr);
            }
          } else {
            err = std::move(pdfErr);
          }
        }
      }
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

  // XPS/OXPS is fixed-layout too: no office engine can open it and the native reader only
  // extracts text (one flat paragraph per page). For editable Word targets, go through a real
  // PDF first (xpstopdf/mutool/gxps) and re-enter the PDF -> Word chain, exactly like OFD.
  // The native XPS branch also has a LibreOffice bridge, but its text extraction returns
  // first, so it never runs for text-bearing XPS.
  if ((inExt == QLatin1String("xps") || inExt == QLatin1String("oxps")) &&
      (outExt == QLatin1String("docx") || outExt == QLatin1String("doc") || outExt == QLatin1String("rtf"))) {
    // Probe once: a text-bearing XPS is the only case where the bridge can help (an image-only
    // XPS renders into a PDF without a text layer, which the PDF -> Word chain rejects anyway).
    QString probeHtml;
    QString probePlain;
    const bool hasTextLayer = extractXpsToHtmlAndText(inputPath, probeHtml, probePlain);
    const bool reflowEngineAvailable = enginePriority != QLatin1String("native") &&
                                       (hasOfficeCom() || hasWineOffice() || hasLinuxWps() || hasLibreOffice());
    if (hasTextLayer && reflowEngineAvailable) {
      QTemporaryFile tmpPdf(QDir::tempPath() + QStringLiteral("/ffchan_xps2word_XXXXXX.pdf"));
      if (tmpPdf.open()) {
        const QString pdfPath = tmpPdf.fileName();
        tmpPdf.close();
        QString pdfErr;
        if (tryXpsToPdf(inputPath, pdfPath, pdfErr)) {
          const QVariantMap bridged = convertDocument(pdfPath, outputPath, {});
          if (bridged.value(QStringLiteral("ok")).toBool()) {
            const QString eng =
                QStringLiteral("Native XPS + %1").arg(bridged.value(QStringLiteral("engine")).toString());
            res["ok"] = true;
            res["engine"] = eng;
            res["message"] = localizeText(QStringLiteral("转换完成 · %1")).arg(eng);
            const QString bridgeLog = bridged.value(QStringLiteral("log")).toString();
            if (!bridgeLog.isEmpty())
              res["log"] = bridgeLog;
            return res;
          }
          const QString bridgeErr = bridged.value(QStringLiteral("message")).toString();
          if (!bridgeErr.isEmpty()) {
            err = bridgeErr;
            traceLog << QStringLiteral("[XPS → PDF → Word] %1").arg(bridgeErr);
          }
        } else {
          err = pdfErr;
          traceLog << QStringLiteral("[XPS → PDF] %1").arg(pdfErr);
        }
      }
    }
    // No xpstopdf/mutool/gxps or no reflow engine: text extraction is the only route left for a
    // text-bearing XPS, so say so instead of silently returning a flat paragraph. Image-only XPS
    // still keeps its layout through the LibreOffice page-image bridge inside the native reader,
    // so drop the warning runNative() would add for that case.
    if (runNative()) {
      res["message"] = hasTextLayer ? localizeText(QStringLiteral("转换完成 · 内置引擎（仅提取文字，版式不保留）"))
                                    : localizeText(QStringLiteral("转换完成 · 内置引擎"));
      return res;
    }
    if (!traceLog.isEmpty())
      res["log"] = traceLog.join(QLatin1Char('\n'));
    res["message"] = err.isEmpty() ? localizeText(QStringLiteral("XPS 转换失败")) : err;
    return res;
  }

  // Markdown, EPUB and Kindle containers: no engine opens them directly except Pandoc, and
  // every native reader flattens to plain text. Every Word-class engine can import HTML
  // (LibreOffice through its Writer HTML filter, Word/WPS through their HTML importer), so hand
  // them the structured HTML the native extractor already produces and let the normal engine
  // priority pick the winner. Targets Pandoc cannot write come here too.
  const bool htmlBridgeTarget = outExt == QLatin1String("docx") || outExt == QLatin1String("docm") ||
                                outExt == QLatin1String("dotx") || outExt == QLatin1String("doc") ||
                                outExt == QLatin1String("rtf") || outExt == QLatin1String("odt");
  const bool htmlBridgeInput = inExt == QLatin1String("md") || inExt == QLatin1String("markdown") ||
                               inExt == QLatin1String("epub") || isMobiExt(inExt);
  // Skip the bridge only when Pandoc can handle the whole pair: it must be able to read the
  // source as well as write the target. Kindle containers are not a Pandoc input format, so
  // they always take the bridge even when Pandoc is installed (otherwise mobi->docx would
  // silently degrade to the built-in plain-text Word writer).
  const bool pandocCoversPair = hasPandoc() && pandocFriendly.contains(inExt) && pandocFriendly.contains(outExt);
  if (htmlBridgeTarget && htmlBridgeInput && !pandocCoversPair && enginePriority != QLatin1String("native") &&
      (hasLibreOffice() || hasOfficeCom() || hasWineOffice() || hasLinuxWps())) {
    QTemporaryFile tmpHtml(QDir::tempPath() + QStringLiteral("/ffchan_markup2word_XXXXXX.html"));
    if (tmpHtml.open()) {
      const QString htmlPath = tmpHtml.fileName();
      tmpHtml.close();
      QString nativeErr;
      if (tryNativeConvert(inputPath, inExt, htmlPath, QStringLiteral("html"), nativeErr)) {
        const QVariantMap bridged = convertDocument(htmlPath, outputPath, {});
        if (bridged.value(QStringLiteral("ok")).toBool()) {
          const QString eng =
              QStringLiteral("Native HTML + %1").arg(bridged.value(QStringLiteral("engine")).toString());
          res["ok"] = true;
          res["engine"] = eng;
          res["message"] = localizeText(QStringLiteral("转换完成 · %1")).arg(eng);
          const QString bridgeLog = bridged.value(QStringLiteral("log")).toString();
          if (!bridgeLog.isEmpty())
            res["log"] = bridgeLog;
          return res;
        }
        const QString bridgeErr = bridged.value(QStringLiteral("message")).toString();
        if (!bridgeErr.isEmpty()) {
          err = bridgeErr;
          traceLog << QStringLiteral("[Markup → HTML → Word] %1").arg(bridgeErr);
        }
      } else if (!nativeErr.isEmpty()) {
        err = std::move(nativeErr);
      }
    }
  }

  // Kindle -> markup targets that only Pandoc can write (epub/rst/tex/org/adoc): Pandoc cannot
  // read PalmDB either, so feed it the structured HTML from the native reader. Without this the
  // .mobi -> .epub target advertised by compatibleTargets() would always fail.
  const bool pandocMarkupTarget = outExt == QLatin1String("epub") || outExt == QLatin1String("rst") ||
                                  outExt == QLatin1String("tex") || outExt == QLatin1String("org") ||
                                  outExt == QLatin1String("adoc");
  if (isMobiExt(inExt) && pandocMarkupTarget && hasPandoc() && enginePriority != QLatin1String("native")) {
    QTemporaryFile tmpHtml(QDir::tempPath() + QStringLiteral("/ffchan_kindle2markup_XXXXXX.html"));
    if (tmpHtml.open()) {
      const QString htmlPath = tmpHtml.fileName();
      tmpHtml.close();
      QString nativeErr;
      if (tryNativeConvert(inputPath, inExt, htmlPath, QStringLiteral("html"), nativeErr)) {
        const QVariantMap bridged = convertDocument(htmlPath, outputPath, {});
        if (bridged.value(QStringLiteral("ok")).toBool()) {
          const QString eng =
              QStringLiteral("Native HTML + %1").arg(bridged.value(QStringLiteral("engine")).toString());
          res["ok"] = true;
          res["engine"] = eng;
          res["message"] = localizeText(QStringLiteral("转换完成 · %1")).arg(eng);
          const QString bridgeLog = bridged.value(QStringLiteral("log")).toString();
          if (!bridgeLog.isEmpty())
            res["log"] = bridgeLog;
          return res;
        }
        const QString bridgeErr = bridged.value(QStringLiteral("message")).toString();
        if (!bridgeErr.isEmpty()) {
          err = bridgeErr;
          traceLog << QStringLiteral("[Kindle → HTML → %1] %2").arg(outExt, bridgeErr);
        }
      } else if (!nativeErr.isEmpty()) {
        err = std::move(nativeErr);
      }
    }
  }

  // OFD target: structured text inputs keep the native text-based OFD (small, selectable).
  // Office/EPUB inputs must be wrapped from a real PDF: writeTextDocToOfd only emits text
  // fragments, so the native shortcut silently dropped every image and the page layout.
  const bool ofdRichInput = isWordOoxml(inExt) || isPptOoxml(inExt) || isExcelOoxml(inExt) || isOdfWord(inExt) ||
                            isOdfExcel(inExt) || isOdfPpt(inExt) || isLegacyOffice(inExt) ||
                            inExt == QLatin1String("epub") || isMobiExt(inExt) || inExt == QLatin1String("xlsb");
  if (outExt == QLatin1String("ofd") && ofdRichInput && enginePriority != QLatin1String("native")) {
    QTemporaryFile tmpPdf(QDir::tempPath() + QStringLiteral("/ffchan_ofdwrap_XXXXXX.pdf"));
    if (tmpPdf.open()) {
      const QString pdfPath = tmpPdf.fileName();
      tmpPdf.close();
      const QVariantMap pdfRes = convertDocument(inputPath, pdfPath, {});
      if (pdfRes.value(QStringLiteral("ok")).toBool() && writePdfToOfd(pdfPath, workPath, err) && publish()) {
        const QString eng = pdfRes.value(QStringLiteral("engine")).toString() + QStringLiteral(" + OFD");
        res["ok"] = true;
        res["engine"] = eng;
        res["message"] = localizeText(QStringLiteral("转换完成 · %1")).arg(eng);
        const QString pdfLog = pdfRes.value(QStringLiteral("log")).toString();
        if (!pdfLog.isEmpty())
          res["log"] = pdfLog;
        return res;
      }
      const QString pdfErr = pdfRes.value(QStringLiteral("message")).toString();
      if (!pdfErr.isEmpty())
        traceLog << QStringLiteral("[%1 → PDF → OFD] %2").arg(inExt, pdfErr);
    }
  }

  auto abortedResponse = [&]() -> QVariantMap {
    if (!traceLog.isEmpty())
      res["log"] = traceLog.join(QLatin1Char('\n'));
    if (m_shuttingDown.load() || m_abortConversion.load()) {
      res["message"] = localizeText(QStringLiteral("已取消"));
    } else if (m_conversionTimeoutSec.load() > 0) {
      res["message"] = localizeText(QStringLiteral("转换超时（%1 秒），已终止")).arg(m_conversionTimeoutSec.load());
    } else {
      res["message"] = err.isEmpty() ? localizeText(QStringLiteral("转换已取消或超时")) : err;
    }
    return res;
  };

  // Honor user-selected engine priority when not in pure structured-data fast path
  if (pureDataPair && runNative())
    return res;
  if (isConversionAborted())
    return abortedResponse();
  if (outExt == QLatin1String("ofd") && runNative())
    return res;
  if (isConversionAborted())
    return abortedResponse();

  if (enginePriority == QLatin1String("native")) {
    if (runNative())
      return res;
    if (isConversionAborted())
      return abortedResponse();
    if (runAllOffice())
      return res;
    if (isConversionAborted())
      return abortedResponse();
    if (runPandoc(false))
      return res;
    if (isConversionAborted())
      return abortedResponse();
    if (runLibre(false))
      return res;
  } else if (enginePriority == QLatin1String("libreoffice")) {
    if (runLibre(false))
      return res;
    if (isConversionAborted())
      return abortedResponse();
    if (runAllOffice())
      return res;
    if (isConversionAborted())
      return abortedResponse();
    if (runPandoc(false))
      return res;
    if (isConversionAborted())
      return abortedResponse();
    if (runNative())
      return res;
  } else if (enginePriority == QLatin1String("pandoc")) {
    if (runPandoc(true))
      return res;
    if (isConversionAborted())
      return abortedResponse();
    if (runAllOffice())
      return res;
    if (isConversionAborted())
      return abortedResponse();
    if (runLibre(false))
      return res;
    if (isConversionAborted())
      return abortedResponse();
    if (runNative())
      return res;
  } else if (enginePriority == QLatin1String("linux-wps")) {
    if (runLinuxWps())
      return res;
    if (isConversionAborted())
      return abortedResponse();
    if (runWineOffice())
      return res;
    if (isConversionAborted())
      return abortedResponse();
    if (runLibre(false))
      return res;
    if (isConversionAborted())
      return abortedResponse();
    if (runPandoc(false))
      return res;
    if (isConversionAborted())
      return abortedResponse();
    if (runNative())
      return res;
  } else if (enginePriority == QLatin1String("wine-office")) {
    if (runWineOffice())
      return res;
    if (isConversionAborted())
      return abortedResponse();
    if (runLinuxWps())
      return res;
    if (isConversionAborted())
      return abortedResponse();
    if (runLibre(false))
      return res;
    if (isConversionAborted())
      return abortedResponse();
    if (runPandoc(false))
      return res;
    if (isConversionAborted())
      return abortedResponse();
    if (runNative())
      return res;
  } else if (enginePriority == QLatin1String("office")) {
    if (runAllOffice())
      return res;
    if (isConversionAborted())
      return abortedResponse();
    if (runLibre(false))
      return res;
    if (isConversionAborted())
      return abortedResponse();
    if (runPandoc(false))
      return res;
    if (isConversionAborted())
      return abortedResponse();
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
    if (isConversionAborted())
      return abortedResponse();
    if (runPandoc(false))
      return res;
    if (isConversionAborted())
      return abortedResponse();
    if (preferNativeFirst && runNative())
      return res;
    if (isConversionAborted())
      return abortedResponse();
    if (runLibre(false))
      return res;
    if (isConversionAborted())
      return abortedResponse();
    if (runNative())
      return res;
  }

  if (isConversionAborted())
    return abortedResponse();

  // Pandoc -> HTML -> Native PDF fallback (for rst/org/tex/adoc -> pdf without LibreOffice)
  if (outExt == "pdf" && hasPandoc() && pandocFriendly.contains(inExt)) {
    QTemporaryFile tmpHtml(QDir::tempPath() + "/ffchan_pd_XXXXXX.html");
    if (tmpHtml.open()) {
      const QString htmlPath = tmpHtml.fileName();
      tmpHtml.close();
      if (tryPandocConvert(inputPath, htmlPath, err)) {
        if (isConversionAborted())
          return abortedResponse();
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

  if (isConversionAborted())
    return abortedResponse();

  // Final LibreOffice catch-all
  if (runLibre(true))
    return res;
  if (isConversionAborted())
    return abortedResponse();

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
        if (isConversionAborted())
          return abortedResponse();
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
        if (isConversionAborted())
          return abortedResponse();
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
    err.replace(workPath, outputPath);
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
