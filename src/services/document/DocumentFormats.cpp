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

bool isSpreadsheetExt(const QString &ext) {
  return isExcelOoxml(ext) || ext == QLatin1String("xls") || ext == QLatin1String("xlsb") ||
         ext == QLatin1String("xlt") || isOdfExcel(ext) || ext == QLatin1String("et") || ext == QLatin1String("ett");
}
qint64 documentBodyBytes(const QString &filePath) {
  const QString ext = QFileInfo(filePath).suffix().toLower();
  const bool word = isWordOoxml(ext);
  const bool ppt = isPptOoxml(ext);
  const bool excel = isExcelOoxml(ext);
  const bool odf = isOdfWord(ext) || isOdfPpt(ext) || isOdfExcel(ext);
  if (!word && !ppt && !excel && !odf)
    return 0;
  QFileInfo fi(filePath);
  if (fi.size() > 128LL * 1024 * 1024) {
    // Too big to list cheaply: assume a body several times the archive size.
    return fi.size() * 4;
  }
  QMap<QString, qint64> sizes;
  if (!ZipMini::listEntrySizes(filePath, sizes))
    return 0;
  qint64 total = 0;
  for (auto it = sizes.cbegin(); it != sizes.cend(); ++it) {
    const QString &name = it.key();
    if (word) {
      if (name == QLatin1String("word/document.xml") || name.startsWith(QLatin1String("word/header")) ||
          name.startsWith(QLatin1String("word/footer")) || name.startsWith(QLatin1String("word/footnotes")) ||
          name.startsWith(QLatin1String("word/endnotes"))) {
        total += it.value();
      }
    } else if (ppt) {
      if (name.startsWith(QLatin1String("ppt/slides/slide")) ||
          name.startsWith(QLatin1String("ppt/notesSlides/notesSlide"))) {
        total += it.value();
      }
    } else if (excel) {
      if (name.startsWith(QLatin1String("xl/worksheets/sheet")))
        total += it.value();
    } else if (name == QLatin1String("content.xml")) {
      total += it.value();
    }
  }
  return total;
}

bool isWordOoxml(const QString &ext) { return ext == "docx" || ext == "docm" || ext == "dotx" || ext == "dotm"; }

bool isPptOoxml(const QString &ext) {
  return ext == "pptx" || ext == "pptm" || ext == "ppsx" || ext == "ppsm" || ext == "potx" || ext == "potm" ||
         ext == "ppam" || ext == "sldx" || ext == "sldm";
}

bool isExcelOoxml(const QString &ext) {
  return ext == "xlsx" || ext == "xlsm" || ext == "xltx" || ext == "xltm" || ext == "xlam";
}

bool isOdfWord(const QString &ext) { return ext == "odt" || ext == "ott" || ext == "fodt"; }

bool isOdfPpt(const QString &ext) { return ext == "odp" || ext == "otp" || ext == "fodp"; }

bool isOdfExcel(const QString &ext) { return ext == "ods" || ext == "ots" || ext == "fods"; }
int wordComFormatId(const QString &outExt) {
  if (outExt == QLatin1String("pdf"))
    return 17;
  if (outExt == QLatin1String("xps"))
    return 18;
  if (outExt == QLatin1String("docx"))
    return 12;
  if (outExt == QLatin1String("docm"))
    return 13;
  if (outExt == QLatin1String("dotx"))
    return 14;
  if (outExt == QLatin1String("dotm"))
    return 15;
  if (outExt == QLatin1String("doc"))
    return 0;
  if (outExt == QLatin1String("dot"))
    return 1;
  if (outExt == QLatin1String("rtf"))
    return 6;
  if (outExt == QLatin1String("html"))
    return 8;
  if (outExt == QLatin1String("txt"))
    return 7;
  if (outExt == QLatin1String("odt"))
    return 23;
  return -1;
}

int excelComFormatId(const QString &outExt) {
  if (outExt == QLatin1String("xlsx"))
    return 51;
  if (outExt == QLatin1String("xlsm"))
    return 52;
  if (outExt == QLatin1String("xltx"))
    return 54;
  if (outExt == QLatin1String("xltm"))
    return 53;
  if (outExt == QLatin1String("xlsb"))
    return 50;
  if (outExt == QLatin1String("xlam"))
    return 55;
  if (outExt == QLatin1String("xls"))
    return 56;
  if (outExt == QLatin1String("xlt"))
    return 17;
  if (outExt == QLatin1String("csv"))
    return 6;
  if (outExt == QLatin1String("html"))
    return 44;
  if (outExt == QLatin1String("ods"))
    return 60;
  return -1;
}

int pptComFormatId(const QString &outExt) {
  if (outExt == QLatin1String("pdf"))
    return 32;
  if (outExt == QLatin1String("xps"))
    return 33;
  if (outExt == QLatin1String("pptx"))
    return 24;
  if (outExt == QLatin1String("pptm"))
    return 25;
  if (outExt == QLatin1String("ppsx"))
    return 28;
  if (outExt == QLatin1String("ppsm"))
    return 29;
  if (outExt == QLatin1String("potx"))
    return 26;
  if (outExt == QLatin1String("potm"))
    return 27;
  if (outExt == QLatin1String("ppam"))
    return 30;
  if (outExt == QLatin1String("ppt"))
    return 1;
  if (outExt == QLatin1String("pps"))
    return 7;
  if (outExt == QLatin1String("pot"))
    return 5;
  if (outExt == QLatin1String("odp"))
    return 35;
  return -1;
}
bool isLegacyOffice(const QString &ext) {
  return ext == "doc" || ext == "dot" || ext == "xls" || ext == "xlt" || ext == "ppt" || ext == "pps" || ext == "pot" ||
         ext == "wps" || ext == "wpt" || ext == "et" || ext == "ett" || ext == "dps" || ext == "dpt";
}

// PalmDB-based Kindle containers. .prc/.pdb also hold MOBI data but are claimed
// by other apps, so only the three Kindle extensions are advertised.
bool isMobiExt(const QString &ext) { return ext == "mobi" || ext == "azw" || ext == "azw3"; }

} // namespace document

QStringList DocumentService::allTargetFormats() const {
  return {// Documents & Office (OOXML + 97-2003 + ODF + WPS + XPS)
          "pdf", "xps", "docx", "docm", "dotx", "dotm", "doc", "dot", "odt", "ott", "fodt", "rtf", "wps", "wpt", "ofd",
          "pptx", "pptm", "ppsx", "ppsm", "potx", "potm", "ppt", "pps", "pot", "odp", "otp", "fodp", "dps", "dpt",
          "xlsx", "xlsm", "xltx", "xltm", "xlsb", "xls", "xlt", "ods", "ots", "fods", "et", "ett",
          // Markup & Ebook
          "md", "html", "txt", "epub", "rst", "tex", "org", "adoc",
          // Tabular & Structured Data
          "csv", "tsv", "json", "yaml", "xml",
          // Export Pages as Images
          "png", "jpg", "webp"};
}
QStringList DocumentService::supportedInputExtensions() const {
  return {"docx", "docm", "dotx", "dotm", "doc",  "dot",  "odt",  "ott",  "fodt", "rtf",  "wps",      "wpt",  "ofd",
          "xps",  "oxps", "pptx", "pptm", "ppsx", "ppsm", "potx", "potm", "ppam", "sldx", "sldm",     "ppt",  "pps",
          "pot",  "odp",  "otp",  "fodp", "dps",  "dpt",  "xlsx", "xlsm", "xltx", "xltm", "xlam",     "xlsb", "xls",
          "xlt",  "ods",  "ots",  "fods", "et",   "ett",  "csv",  "tsv",  "pdf",  "md",   "markdown", "txt",  "html",
          "htm",  "epub", "mobi", "azw",  "azw3", "rst",  "tex",  "org",  "adoc", "json", "yaml",     "yml",  "xml"};
}
bool DocumentService::isImageTarget(const QString &targetExt) const {
  const QString e = targetExt.toLower();
  return e == "png" || e == "jpg" || e == "jpeg" || e == "webp";
}
QStringList DocumentService::compatibleTargets(const QString &inputPathOrExt) const {
  if (inputPathOrExt.trimmed().isEmpty()) {
    return allTargetFormats();
  }

  QString ext = inputPathOrExt.contains('.') ? QFileInfo(inputPathOrExt).suffix().toLower() : inputPathOrExt.toLower();

  if (isPptOoxml(ext) || ext == "ppt" || ext == "pps" || ext == "pot" || isOdfPpt(ext) || ext == "dps" ||
      ext == "dpt") {
    return {"pdf",  "ofd", "xps", "png", "jpg", "webp", "pptx", "pptm", "ppsx", "ppsm", "potx",
            "potm", "ppt", "pps", "pot", "odp", "otp",  "fodp", "dps",  "dpt",  "html", "txt"};
  }
  if (isExcelOoxml(ext) || ext == "xls" || ext == "xlsb" || ext == "xlt" || isOdfExcel(ext) || ext == "et" ||
      ext == "ett") {
    return {"pdf", "ofd", "xps", "png",  "jpg", "webp", "docx", "doc", "xlsx", "xlsm", "xltx", "xltm", "xlsb", "xls",
            "xlt", "ods", "ots", "fods", "et",  "ett",  "csv",  "tsv", "html", "md",   "txt",  "json", "yaml"};
  }
  if (ext == QLatin1String("ofd")) {
    return {"pdf", "png", "jpg", "webp", "docx", "doc", "rtf", "txt", "md", "html", "xps"};
  }
  if (isWordOoxml(ext) || ext == "doc" || ext == "dot" || isOdfWord(ext) || ext == "rtf" || ext == "wps" ||
      ext == "wpt") {
    return {"pdf", "xps",  "png", "jpg", "webp", "docx", "docm", "dotx", "dotm", "doc",  "dot", "odt",
            "ott", "fodt", "wps", "wpt", "ofd",  "rtf",  "html", "md",   "txt",  "epub", "rst", "tex"};
  }
  if (ext == "csv" || ext == "tsv") {
    return {"csv", "tsv", "json", "yaml", "md",   "html", "docx", "doc",  "pdf", "ofd",
            "png", "jpg", "webp", "txt",  "xlsx", "xlsm", "xltx", "xlsb", "xls", "ods"};
  }
  if (ext == "json" || ext == "yaml" || ext == "yml") {
    return {"json", "yaml", "csv", "md", "html", "pdf", "ofd", "png", "jpg", "webp", "txt"};
  }
  if (ext == "md" || ext == "markdown" || ext == "html" || ext == "htm" || ext == "txt" || ext == "rst" ||
      ext == "tex" || ext == "org" || ext == "adoc" || ext == "epub" || isMobiExt(ext) || ext == "xml") {
    return {"pdf",  "ofd", "png", "jpg", "webp", "html", "md",  "txt", "docx", "docm",
            "dotx", "doc", "odt", "rtf", "epub", "rst",  "tex", "org", "adoc"};
  }
  if (ext == "pdf") {
    // R6-22: PDF -> PDF would be an identity conversion; page images are the useful default.
    return {"png", "jpg", "webp", "ofd", "xps", "docx", "docm", "dotx", "doc", "odt", "rtf", "html", "md", "txt"};
  }
  if (ext == "xps" || ext == "oxps") {
    return {"pdf", "ofd", "png", "jpg", "webp", "docx", "doc", "odt", "rtf", "html", "md", "txt"};
  }
  return allTargetFormats();
}
QString DocumentService::missingEngineFor(const QString &inputPathOrExt, const QString &targetExt) const {
  if (inputPathOrExt.trimmed().isEmpty() || targetExt.trimmed().isEmpty()) {
    return QString();
  }
  const QString inExt =
      inputPathOrExt.contains('.') ? QFileInfo(inputPathOrExt).suffix().toLower() : inputPathOrExt.toLower();
  const QString outExt = targetExt.trimmed().toLower();
  if (inExt.isEmpty() || outExt.isEmpty())
    return QString();

  if (((isImageTarget(outExt) && inExt != QLatin1String("ofd")) ||
       (inExt == QLatin1String("pdf") && outExt == QLatin1String("ofd"))) &&
      !hasPdfRender()) {
    return QStringLiteral("pdfrender");
  }

  // Pandoc-only targets or markup-to-rich pairs that native cannot faithfully write
  const bool pandocOutOnly =
      (outExt == QLatin1String("epub") || outExt == QLatin1String("rst") || outExt == QLatin1String("tex") ||
       outExt == QLatin1String("org") || outExt == QLatin1String("adoc"));
  const bool markupIn = (inExt == QLatin1String("rst") || inExt == QLatin1String("tex") ||
                         inExt == QLatin1String("org") || inExt == QLatin1String("adoc"));
  if (!hasPandoc() &&
      (pandocOutOnly || (markupIn && outExt != QLatin1String("txt") && outExt != QLatin1String("html") &&
                         outExt != QLatin1String("pdf") && outExt != QLatin1String("ofd") && !isImageTarget(outExt)))) {
    return QStringLiteral("pandoc");
  }

  // Determine whether an Office-class engine (LibreOffice / Windows Office / Wine Office / Linux WPS) is available
  const bool wordFamily = isWordOoxml(inExt) || inExt == QLatin1String("doc") || inExt == QLatin1String("dot") ||
                          inExt == QLatin1String("rtf") || inExt == QLatin1String("odt") ||
                          inExt == QLatin1String("wps") || inExt == QLatin1String("pdf");
  const bool excelFamily = isExcelOoxml(inExt) || inExt == QLatin1String("xls") || inExt == QLatin1String("xlsb") ||
                           inExt == QLatin1String("xlt") || inExt == QLatin1String("ods") ||
                           inExt == QLatin1String("et") || inExt == QLatin1String("csv") ||
                           inExt == QLatin1String("tsv");
  const bool pptFamily = isPptOoxml(inExt) || inExt == QLatin1String("ppt") || inExt == QLatin1String("pps") ||
                         inExt == QLatin1String("pot") || inExt == QLatin1String("odp") ||
                         inExt == QLatin1String("dps");

  const bool hasCapableOffice = hasLibreOffice() || hasLinuxWps() || (wordFamily && (m_hasWordCom || m_hasWineWord)) ||
                                (excelFamily && (m_hasExcelCom || m_hasWineExcel)) ||
                                (pptFamily && (m_hasPptCom || m_hasWinePpt)) ||
                                (!wordFamily && !excelFamily && !pptFamily && (hasOfficeCom() || hasWineOffice()));

  const bool legacyIn = isLegacyOffice(inExt) || inExt == QLatin1String("xlsb");
  const bool officeOutOnly =
      (outExt == QLatin1String("xls") || outExt == QLatin1String("xlt") || outExt == QLatin1String("xlsb") ||
       outExt == QLatin1String("xlsm") || outExt == QLatin1String("xltx") || outExt == QLatin1String("xltm") ||
       outExt == QLatin1String("xlam") || outExt == QLatin1String("et") || outExt == QLatin1String("ett") ||
       outExt == QLatin1String("ppt") || outExt == QLatin1String("pps") || outExt == QLatin1String("pot") ||
       outExt == QLatin1String("dps") || outExt == QLatin1String("dpt") || isPptOoxml(outExt) ||
       outExt == QLatin1String("docm") || outExt == QLatin1String("dotx") || outExt == QLatin1String("dotm") ||
       outExt == QLatin1String("dot") || outExt == QLatin1String("wps") || outExt == QLatin1String("wpt") ||
       isOdfWord(outExt) || isOdfExcel(outExt) || isOdfPpt(outExt));
  const bool ofdTargetNeedsOffice = (outExt == QLatin1String("ofd") &&
                                     (isPptOoxml(inExt) || isExcelOoxml(inExt) || isOdfPpt(inExt) ||
                                      isOdfExcel(inExt) || isLegacyOffice(inExt) || inExt == QLatin1String("xlsb")));
  const bool pdfToEditableOffice =
      (inExt == QLatin1String("pdf") &&
       (isWordOoxml(outExt) || outExt == QLatin1String("doc") || isOdfWord(outExt) || outExt == QLatin1String("rtf")));
  const bool legacyNeedsOffice = legacyIn && outExt != QLatin1String("txt");

  // docx/pptx/xlsx -> pdf is the most common conversion, and the native fallback silently
  // drops layout/images/page numbers. Prompt for an Office engine instead of degrading quietly
  // (docs review R3-P1-07/DOCE3-05).
  const bool pdfTargetNeedsOffice =
      outExt == QLatin1String("pdf") && inExt != QLatin1String("pdf") &&
      (isWordOoxml(inExt) || isPptOoxml(inExt) || isExcelOoxml(inExt) || isOdfWord(inExt) || isOdfExcel(inExt) ||
       isOdfPpt(inExt) || inExt == QLatin1String("rtf") || isLegacyOffice(inExt));

  if (!hasCapableOffice &&
      (officeOutOnly || ofdTargetNeedsOffice || pdfToEditableOffice || legacyNeedsOffice || pdfTargetNeedsOffice)) {
    return QStringLiteral("office");
  }

  return QString();
}
QString DocumentService::suggestOutputPath(const QString &inputPath, const QString &targetExt) const {
  if (inputPath.isEmpty())
    return QString();
  QFileInfo info(inputPath);
  QString clean = targetExt.startsWith('.') ? targetExt.mid(1) : targetExt;
  return QDir::fromNativeSeparators(
      info.dir().filePath(QStringLiteral("%1_out.%2").arg(info.completeBaseName(), clean)));
}

} // namespace FFChan
