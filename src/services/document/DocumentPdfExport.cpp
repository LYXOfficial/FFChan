#include "core/Localization.h"
#include "core/ZipMini.h"
#include "services/document/DocumentInternals.h"

#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QPainter>
#include <QProcess>
#include <QSizeF>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtMath>

#ifdef FFCHAN_HAS_QT_PDF
#include <QPdfDocument>
#endif

namespace FFChan {
namespace document {
namespace {

constexpr double kPtToMm = 25.4 / 72.0;
constexpr qint64 kMaxPagePixels = 16LL * 1000 * 1000;
constexpr qint64 kMaxZipMediaBytes = 384LL * 1024 * 1024;
constexpr qint64 kMaxTextEncodedMediaBytes = 96LL * 1024 * 1024;

struct RenderedPdfPage {
  int pageNumber = 1;
  QSizeF ptSize;
  QSize pxSize;
  QByteArray imageBytes;
  bool isJpeg = true;
};

QSizeF sanitizePagePt(const QSizeF &raw) {
  return QSizeF(raw.width() > 1.0 ? raw.width() : 595.0, raw.height() > 1.0 ? raw.height() : 842.0);
}

QSizeF fitImageOnPagePt(const QSizeF &pagePt, const QSize &imgPx, double marginXPt, double marginYPt) {
  const double availW = qMax(36.0, pagePt.width() - 2.0 * marginXPt);
  const double availH = qMax(36.0, pagePt.height() - 2.0 * marginYPt);
  const double imgW = imgPx.width() > 0 ? static_cast<double>(imgPx.width()) : pagePt.width();
  const double imgH = imgPx.height() > 0 ? static_cast<double>(imgPx.height()) : pagePt.height();
  const double factor = qMin(availW / imgW, availH / imgH);
  return QSizeF(imgW * factor, imgH * factor);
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

bool writePdfImagesToHtml(const QString &pdfPath, const QString &outPath, PdfImageEmbedOptions &options,
                          QString &errorOut) {
  const QString &msgPath = options.displayOutputPath.isEmpty() ? outPath : options.displayOutputPath;
  QFile out(outPath);
  if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
    errorOut = localizeText(QStringLiteral("无法写入目标文件（目录不存在或没有权限）: %1")).arg(msgPath);
    return false;
  }

  const QString title = QFileInfo(pdfPath).completeBaseName().toHtmlEscaped();
  const QByteArray head =
      QStringLiteral("<!DOCTYPE html><html><head><meta charset=\"utf-8\">"
                     "<title>%1</title>"
                     "<style>"
                     "body{margin:0;padding:24px;background:#f3f5f8;font-family:sans-serif;text-align:center;}"
                     ".page{margin:0 auto 20px;max-width:960px;background:#fff;"
                     "box-shadow:0 2px 10px rgba(0,0,0,0.08);line-height:0;}"
                     ".page img{display:block;width:100%;height:auto;}"
                     "</style></head><body>\n")
          .arg(title)
          .toUtf8();
  if (out.write(head) != head.size()) {
    errorOut = localizeText(QStringLiteral("写入目标文件失败（磁盘空间不足或目标被占用）: %1")).arg(msgPath);
    return false;
  }

  auto onPage = [&](const RenderedPdfPage &page, QString &err) -> bool {
    const QString mime = page.isJpeg ? QStringLiteral("image/jpeg") : QStringLiteral("image/png");
    const QByteArray prefix =
        QStringLiteral("<div class=\"page\"><img alt=\"Page %1\" src=\"data:%2;base64,")
            .arg(page.pageNumber)
            .arg(mime)
            .toUtf8();
    const QByteArray b64 = page.imageBytes.toBase64();
    const QByteArray suffix = QByteArrayLiteral("\"/></div>\n");
    if (out.write(prefix) != prefix.size() || out.write(b64) != b64.size() || out.write(suffix) != suffix.size()) {
      err = localizeText(QStringLiteral("写入目标文件失败（磁盘空间不足或目标被占用）: %1")).arg(msgPath);
      return false;
    }
    return true;
  };

  // Base64 expands raw bytes by ~4/3, so cap raw image bytes at 3/4 of the 96 MiB output budget.
  if (!forEachRenderedPdfPage(pdfPath, options, (kMaxTextEncodedMediaBytes * 3) / 4, onPage, errorOut)) {
    return false;
  }
  const QByteArray tail = QByteArrayLiteral("</body></html>\n");
  if (out.write(tail) != tail.size() || !out.flush()) {
    errorOut = localizeText(QStringLiteral("写入目标文件失败（磁盘空间不足或目标被占用）: %1")).arg(msgPath);
    return false;
  }
  return true;
}

QString wordMainContentType(const QString &ext) {
  if (ext == QLatin1String("docm"))
    return QStringLiteral("application/vnd.ms-word.document.macroEnabled.main+xml");
  if (ext == QLatin1String("dotx"))
    return QStringLiteral("application/vnd.openxmlformats-officedocument.wordprocessingml.template.main+xml");
  if (ext == QLatin1String("dotm"))
    return QStringLiteral("application/vnd.ms-word.template.macroEnabledTemplate.main+xml");
  return QStringLiteral("application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml");
}

bool writePdfImagesToDocx(const QString &pdfPath, const QString &outPath, const QString &outExt,
                          PdfImageEmbedOptions &options, QString &errorOut) {
  const QString &msgPath = options.displayOutputPath.isEmpty() ? outPath : options.displayOutputPath;
  ZipMini::StreamWriter zip;
  if (!zip.begin(outPath)) {
    errorOut = localizeText(QStringLiteral("无法写入目标文件: %1")).arg(msgPath);
    return false;
  }

  QString relsXml;
  QString bodyXml;
  QSizeF firstPt(595.0, 842.0);
  bool hasFirst = false;
  bool hasJpg = false;
  bool hasPng = false;
  constexpr double kMarginPt = 18.0;

  auto onPage = [&](const RenderedPdfPage &page, QString &err) -> bool {
    if (!hasFirst) {
      firstPt = page.ptSize;
      hasFirst = true;
    }
    const QString ext = page.isJpeg ? QStringLiteral("jpg") : QStringLiteral("png");
    if (page.isJpeg)
      hasJpg = true;
    else
      hasPng = true;

    const QString mediaName = QStringLiteral("page_%1.%2").arg(page.pageNumber).arg(ext);
    const QString relId = QStringLiteral("rId%1").arg(page.pageNumber);
    if (!zip.addEntry(QStringLiteral("word/media/%1").arg(mediaName), page.imageBytes)) {
      err = localizeText(QStringLiteral("写入目标文件失败（磁盘空间不足或目标被占用）: %1")).arg(msgPath);
      return false;
    }
    relsXml += QStringLiteral("<Relationship Id=\"%1\" "
                              "Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/image\" "
                              "Target=\"media/%2\"/>")
                   .arg(relId, mediaName);

    const QSizeF drawPt = fitImageOnPagePt(firstPt, page.pxSize, kMarginPt, kMarginPt + 2.0);
    const qint64 cx = qMax<qint64>(12700, qRound64(drawPt.width() * 12700.0));
    const qint64 cy = qMax<qint64>(12700, qRound64(drawPt.height() * 12700.0));
    const QString breakXml = (page.pageNumber > 1) ? QStringLiteral("<w:pageBreakBefore/>") : QString();

    bodyXml += QStringLiteral(
                   "<w:p><w:pPr>%1<w:spacing w:before=\"0\" w:after=\"0\" w:line=\"240\" w:lineRule=\"auto\"/>"
                   "<w:jc w:val=\"center\"/></w:pPr>"
                   "<w:r><w:drawing>"
                   "<wp:inline distT=\"0\" distB=\"0\" distL=\"0\" distR=\"0\">"
                   "<wp:extent cx=\"%2\" cy=\"%3\"/>"
                   "<wp:effectExtent l=\"0\" t=\"0\" r=\"0\" b=\"0\"/>"
                   "<wp:docPr id=\"%4\" name=\"Page %4\"/>"
                   "<wp:cNvGraphicFramePr><a:graphicFrameLocks "
                   "xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\" noChangeAspect=\"1\"/>"
                   "</wp:cNvGraphicFramePr>"
                   "<a:graphic xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\">"
                   "<a:graphicData uri=\"http://schemas.openxmlformats.org/drawingml/2006/picture\">"
                   "<pic:pic xmlns:pic=\"http://schemas.openxmlformats.org/drawingml/2006/picture\">"
                   "<pic:nvPicPr><pic:cNvPr id=\"%4\" name=\"%5\"/><pic:cNvPicPr/></pic:nvPicPr>"
                   "<pic:blipFill><a:blip r:embed=\"%6\"/><a:stretch><a:fillRect/></a:stretch></pic:blipFill>"
                   "<pic:spPr><a:xfrm><a:off x=\"0\" y=\"0\"/><a:ext cx=\"%2\" cy=\"%3\"/></a:xfrm>"
                   "<a:prstGeom prst=\"rect\"><a:avLst/></a:prstGeom></pic:spPr>"
                   "</pic:pic></a:graphicData></a:graphic>"
                   "</wp:inline></w:drawing></w:r></w:p>")
                   .arg(breakXml)
                   .arg(cx)
                   .arg(cy)
                   .arg(page.pageNumber)
                   .arg(mediaName, relId);
    return true;
  };

  if (!forEachRenderedPdfPage(pdfPath, options, kMaxZipMediaBytes, onPage, errorOut)) {
    zip.cancel();
    return false;
  }

  QString imgDefaults;
  if (hasJpg)
    imgDefaults += QStringLiteral("<Default Extension=\"jpg\" ContentType=\"image/jpeg\"/>");
  if (hasPng)
    imgDefaults += QStringLiteral("<Default Extension=\"png\" ContentType=\"image/png\"/>");

  const qint64 pgW = qMax<qint64>(1440, qRound64(firstPt.width() * 20.0));
  const qint64 pgH = qMax<qint64>(1440, qRound64(firstPt.height() * 20.0));
  const QString orientAttr = (pgW > pgH) ? QStringLiteral(" w:orient=\"landscape\"") : QString();

  const bool entriesOk =
      zip.addEntry(QStringLiteral("[Content_Types].xml"),
                   QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
                                  "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">"
                                  "<Default Extension=\"rels\" "
                                  "ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
                                  "<Default Extension=\"xml\" ContentType=\"application/xml\"/>"
                                  "%1"
                                  "<Override PartName=\"/word/document.xml\" ContentType=\"%2\"/>"
                                  "</Types>")
                       .arg(imgDefaults, wordMainContentType(outExt))
                       .toUtf8()) &&
      zip.addEntry(QStringLiteral("_rels/.rels"),
                   QByteArrayLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
                                     "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
                                     "<Relationship Id=\"rId1\" "
                                     "Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument\" "
                                     "Target=\"word/document.xml\"/>"
                                     "</Relationships>")) &&
      zip.addEntry(QStringLiteral("word/_rels/document.xml.rels"),
                   QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
                                  "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
                                  "%1</Relationships>")
                       .arg(relsXml)
                       .toUtf8()) &&
      zip.addEntry(QStringLiteral("word/document.xml"),
                   QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
                                  "<w:document xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\" "
                                  "xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\" "
                                  "xmlns:wp=\"http://schemas.openxmlformats.org/drawingml/2006/wordprocessingDrawing\" "
                                  "xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\" "
                                  "xmlns:pic=\"http://schemas.openxmlformats.org/drawingml/2006/picture\">"
                                  "<w:body>%1"
                                  "<w:sectPr><w:pgSz w:w=\"%2\" w:h=\"%3\"%4/>"
                                  "<w:pgMar w:top=\"360\" w:right=\"360\" w:bottom=\"360\" w:left=\"360\" "
                                  "w:header=\"0\" w:footer=\"0\" w:gutter=\"0\"/></w:sectPr>"
                                  "</w:body></w:document>")
                       .arg(bodyXml)
                       .arg(pgW)
                       .arg(pgH)
                       .arg(orientAttr)
                       .toUtf8());

  if (!entriesOk || !zip.commit()) {
    zip.cancel();
    errorOut = localizeText(QStringLiteral("无法写入目标文件: %1")).arg(msgPath);
    return false;
  }
  return true;
}

bool writePdfImagesToOdt(const QString &pdfPath, const QString &outPath, const QString &outExt,
                         PdfImageEmbedOptions &options, QString &errorOut) {
  const QString &msgPath = options.displayOutputPath.isEmpty() ? outPath : options.displayOutputPath;
  ZipMini::StreamWriter zip;
  if (!zip.begin(outPath)) {
    errorOut = localizeText(QStringLiteral("无法写入目标文件: %1")).arg(msgPath);
    return false;
  }

  // ODF 1.2 package spec: `mimetype` must be the first archive entry and stored uncompressed (STORED).
  const QString rootMime = (outExt == QLatin1String("ott"))
                               ? QStringLiteral("application/vnd.oasis.opendocument.text-template")
                               : QStringLiteral("application/vnd.oasis.opendocument.text");
  if (!zip.addEntry(QStringLiteral("mimetype"), rootMime.toUtf8(), true)) {
    zip.cancel();
    errorOut = localizeText(QStringLiteral("无法写入目标文件: %1")).arg(msgPath);
    return false;
  }

  QString manifestEntries;
  QString bodyXml;
  QSizeF firstPt(595.0, 842.0);
  bool hasFirst = false;
  constexpr double kMarginPt = 18.0;

  auto onPage = [&](const RenderedPdfPage &page, QString &err) -> bool {
    if (!hasFirst) {
      firstPt = page.ptSize;
      hasFirst = true;
    }
    const QString ext = page.isJpeg ? QStringLiteral("jpg") : QStringLiteral("png");
    const QString mime = page.isJpeg ? QStringLiteral("image/jpeg") : QStringLiteral("image/png");
    const QString relPath = QStringLiteral("Pictures/page_%1.%2").arg(page.pageNumber).arg(ext);
    if (!zip.addEntry(relPath, page.imageBytes)) {
      err = localizeText(QStringLiteral("写入目标文件失败（磁盘空间不足或目标被占用）: %1")).arg(msgPath);
      return false;
    }
    manifestEntries +=
        QStringLiteral("<manifest:file-entry manifest:full-path=\"%1\" manifest:media-type=\"%2\"/>").arg(relPath, mime);

    const QSizeF drawPt = fitImageOnPagePt(firstPt, page.pxSize, kMarginPt, kMarginPt + 2.0);
    const QString wMm = QString::number(drawPt.width() * kPtToMm, 'f', 2);
    const QString hMm = QString::number(drawPt.height() * kPtToMm, 'f', 2);
    const QString pStyle = (page.pageNumber > 1) ? QStringLiteral("PBreak") : QStringLiteral("PFirst");
    bodyXml += QStringLiteral(
                   "<text:p text:style-name=\"%1\">"
                   "<draw:frame draw:style-name=\"fr1\" draw:name=\"Page%2\" text:anchor-type=\"as-char\" "
                   "svg:width=\"%3mm\" svg:height=\"%4mm\">"
                   "<draw:image xlink:href=\"%5\" xlink:type=\"simple\" xlink:show=\"embed\" xlink:actuate=\"onLoad\"/>"
                   "</draw:frame></text:p>")
                   .arg(pStyle)
                   .arg(page.pageNumber)
                   .arg(wMm, hMm, relPath);
    return true;
  };

  if (!forEachRenderedPdfPage(pdfPath, options, kMaxZipMediaBytes, onPage, errorOut)) {
    zip.cancel();
    return false;
  }

  const QString pgWMm = QString::number(firstPt.width() * kPtToMm, 'f', 2);
  const QString pgHMm = QString::number(firstPt.height() * kPtToMm, 'f', 2);
  const QString orient = (firstPt.width() > firstPt.height()) ? QStringLiteral("landscape") : QStringLiteral("portrait");

  const bool entriesOk =
      zip.addEntry(QStringLiteral("META-INF/manifest.xml"),
                   QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
                                  "<manifest:manifest xmlns:manifest=\"urn:oasis:names:tc:opendocument:xmlns:manifest:1.0\" "
                                  "manifest:version=\"1.2\">"
                                  "<manifest:file-entry manifest:full-path=\"/\" manifest:version=\"1.2\" "
                                  "manifest:media-type=\"%1\"/>"
                                  "<manifest:file-entry manifest:full-path=\"content.xml\" manifest:media-type=\"text/xml\"/>"
                                  "<manifest:file-entry manifest:full-path=\"styles.xml\" manifest:media-type=\"text/xml\"/>"
                                  "%2</manifest:manifest>")
                       .arg(rootMime, manifestEntries)
                       .toUtf8()) &&
      zip.addEntry(QStringLiteral("styles.xml"),
                   QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
                                  "<office:document-styles xmlns:office=\"urn:oasis:names:tc:opendocument:xmlns:office:1.0\" "
                                  "xmlns:style=\"urn:oasis:names:tc:opendocument:xmlns:style:1.0\" "
                                  "xmlns:fo=\"urn:oasis:names:tc:opendocument:xmlns:xsl-fo-compatible:1.0\" office:version=\"1.2\">"
                                  "<office:automatic-styles>"
                                  "<style:page-layout style:name=\"pm1\">"
                                  "<style:page-layout-properties fo:page-width=\"%1mm\" fo:page-height=\"%2mm\" "
                                  "style:print-orientation=\"%3\" fo:margin-top=\"6mm\" fo:margin-bottom=\"6mm\" "
                                  "fo:margin-left=\"6mm\" fo:margin-right=\"6mm\"/>"
                                  "</style:page-layout>"
                                  "</office:automatic-styles>"
                                  "<office:master-styles>"
                                  "<style:master-page style:name=\"Standard\" style:page-layout-name=\"pm1\"/>"
                                  "</office:master-styles>"
                                  "</office:document-styles>")
                       .arg(pgWMm, pgHMm, orient)
                       .toUtf8()) &&
      zip.addEntry(QStringLiteral("content.xml"),
                   QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
                                  "<office:document-content xmlns:office=\"urn:oasis:names:tc:opendocument:xmlns:office:1.0\" "
                                  "xmlns:style=\"urn:oasis:names:tc:opendocument:xmlns:style:1.0\" "
                                  "xmlns:text=\"urn:oasis:names:tc:opendocument:xmlns:text:1.0\" "
                                  "xmlns:draw=\"urn:oasis:names:tc:opendocument:xmlns:drawing:1.0\" "
                                  "xmlns:fo=\"urn:oasis:names:tc:opendocument:xmlns:xsl-fo-compatible:1.0\" "
                                  "xmlns:svg=\"urn:oasis:names:tc:opendocument:xmlns:svg-compatible:1.0\" "
                                  "xmlns:xlink=\"http://www.w3.org/1999/xlink\" office:version=\"1.2\">"
                                  "<office:automatic-styles>"
                                  "<style:style style:name=\"PFirst\" style:family=\"paragraph\">"
                                  "<style:paragraph-properties fo:text-align=\"center\" fo:margin-top=\"0mm\" "
                                  "fo:margin-bottom=\"0mm\"/></style:style>"
                                  "<style:style style:name=\"PBreak\" style:family=\"paragraph\">"
                                  "<style:paragraph-properties fo:text-align=\"center\" fo:margin-top=\"0mm\" "
                                  "fo:margin-bottom=\"0mm\" fo:break-before=\"page\"/></style:style>"
                                  "<style:style style:name=\"fr1\" style:family=\"graphic\">"
                                  "<style:graphic-properties style:wrap=\"none\" style:horizontal-pos=\"center\" "
                                  "style:horizontal-rel=\"paragraph\"/></style:style>"
                                  "</office:automatic-styles>"
                                  "<office:body><office:text>%1</office:text></office:body>"
                                  "</office:document-content>")
                       .arg(bodyXml)
                       .toUtf8());

  if (!entriesOk || !zip.commit()) {
    zip.cancel();
    errorOut = localizeText(QStringLiteral("无法写入目标文件: %1")).arg(msgPath);
    return false;
  }
  return true;
}

bool writePdfImagesToRtf(const QString &pdfPath, const QString &outPath, PdfImageEmbedOptions &options,
                         QString &errorOut) {
  const QString &msgPath = options.displayOutputPath.isEmpty() ? outPath : options.displayOutputPath;
  QFile out(outPath);
  if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
    errorOut = localizeText(QStringLiteral("无法写入目标文件（目录不存在或没有权限）: %1")).arg(msgPath);
    return false;
  }

  bool headerWritten = false;
  QSizeF firstPt(595.0, 842.0);
  constexpr double kMarginPt = 18.0;

  auto onPage = [&](const RenderedPdfPage &page, QString &err) -> bool {
    if (!headerWritten) {
      firstPt = page.ptSize;
      const qint64 pgW = qMax<qint64>(1440, qRound64(firstPt.width() * 20.0));
      const qint64 pgH = qMax<qint64>(1440, qRound64(firstPt.height() * 20.0));
      const QByteArray hdr =
          QStringLiteral("{\\rtf1\\ansi\\deff0\\paperw%1\\paperh%2%3\\margl360\\margr360\\margt360\\margb360\n")
              .arg(pgW)
              .arg(pgH)
              .arg(pgW > pgH ? QStringLiteral("\\landscape") : QString())
              .toUtf8();
      if (out.write(hdr) != hdr.size()) {
        err = localizeText(QStringLiteral("写入目标文件失败（磁盘空间不足或目标被占用）: %1")).arg(msgPath);
        return false;
      }
      headerWritten = true;
    } else {
      if (out.write("\\page\n", 6) != 6) {
        err = localizeText(QStringLiteral("写入目标文件失败（磁盘空间不足或目标被占用）: %1")).arg(msgPath);
        return false;
      }
    }

    const QSizeF drawPt = fitImageOnPagePt(firstPt, page.pxSize, kMarginPt, kMarginPt + 2.0);
    const qint64 goalW = qMax<qint64>(20, qRound64(drawPt.width() * 20.0));
    const qint64 goalH = qMax<qint64>(20, qRound64(drawPt.height() * 20.0));
    const QString blip = page.isJpeg ? QStringLiteral("\\jpegblip") : QStringLiteral("\\pngblip");
    const QByteArray picHead =
        QStringLiteral("\\pard\\qc\\sb0\\sa0{\\pict%1\\picw%2\\pich%3\\picwgoal%4\\pichgoal%5\n")
            .arg(blip)
            .arg(page.pxSize.width())
            .arg(page.pxSize.height())
            .arg(goalW)
            .arg(goalH)
            .toUtf8();
    if (out.write(picHead) != picHead.size()) {
      err = localizeText(QStringLiteral("写入目标文件失败（磁盘空间不足或目标被占用）: %1")).arg(msgPath);
      return false;
    }

    const QByteArray hex = page.imageBytes.toHex();
    for (qsizetype pos = 0; pos < hex.size(); pos += 128) {
      const qsizetype chunk = qMin<qsizetype>(128, hex.size() - pos);
      if (out.write(hex.constData() + pos, chunk) != chunk || out.write("\n", 1) != 1) {
        err = localizeText(QStringLiteral("写入目标文件失败（磁盘空间不足或目标被占用）: %1")).arg(msgPath);
        return false;
      }
    }
    if (out.write("}\\par\n", 6) != 6) {
      err = localizeText(QStringLiteral("写入目标文件失败（磁盘空间不足或目标被占用）: %1")).arg(msgPath);
      return false;
    }
    return true;
  };

  if (!forEachRenderedPdfPage(pdfPath, options, kMaxTextEncodedMediaBytes / 2, onPage, errorOut)) {
    return false;
  }
  if (!headerWritten || out.write("}\n", 2) != 2 || !out.flush()) {
    errorOut = localizeText(QStringLiteral("写入目标文件失败（磁盘空间不足或目标被占用）: %1")).arg(msgPath);
    return false;
  }
  return true;
}

} // namespace

bool isPdfImageEmbedTarget(const QString &ext) {
  return ext == QLatin1String("html") || ext == QLatin1String("htm") || isWordOoxml(ext) ||
         ext == QLatin1String("doc") || ext == QLatin1String("rtf") || ext == QLatin1String("odt") ||
         ext == QLatin1String("ott");
}

bool exportScannedPdfWithImages(const QString &pdfPath, const QString &outPath, const QString &outExt,
                                PdfImageEmbedOptions &options, QString &errorOut) {
  const QString ext = outExt.toLower();
  if (ext == QLatin1String("html") || ext == QLatin1String("htm"))
    return writePdfImagesToHtml(pdfPath, outPath, options, errorOut);
  if (isWordOoxml(ext))
    return writePdfImagesToDocx(pdfPath, outPath, ext, options, errorOut);
  if (ext == QLatin1String("odt") || ext == QLatin1String("ott"))
    return writePdfImagesToOdt(pdfPath, outPath, ext, options, errorOut);
  if (ext == QLatin1String("rtf") || ext == QLatin1String("doc"))
    return writePdfImagesToRtf(pdfPath, outPath, options, errorOut);
  errorOut = localizeText(QStringLiteral("暂不支持从 .%1 直接转换到 .%2")).arg(QStringLiteral("pdf"), ext);
  return false;
}

} // namespace document
} // namespace FFChan
