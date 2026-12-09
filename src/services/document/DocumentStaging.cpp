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

namespace {
thread_local std::function<bool()> t_conversionAbortPred;
} // namespace

ScopedConversionAbort::ScopedConversionAbort(std::function<bool()> pred)
    : m_prev(std::move(t_conversionAbortPred)) {
  if (m_prev) {
    auto prev = m_prev;
    t_conversionAbortPred = [p = std::move(pred), prev = std::move(prev)]() { return p() || prev(); };
  } else {
    t_conversionAbortPred = std::move(pred);
  }
}

ScopedConversionAbort::~ScopedConversionAbort() { t_conversionAbortPred = std::move(m_prev); }

bool isConversionAborted() { return t_conversionAbortPred && t_conversionAbortPred(); }

QString stagingPathForOutput(const QString &finalPath) {
  static std::atomic<quint64> sequence{0};
  const QFileInfo fi(finalPath);
  const QString base = fi.completeBaseName().isEmpty() ? QStringLiteral("output") : fi.completeBaseName();
  const QString suffix = fi.suffix().isEmpty() ? QString() : QLatin1Char('.') + fi.suffix();
  const QString tmpName = QStringLiteral(".%1.ffchan-%2-%3%4")
                              .arg(base)
                              .arg(QCoreApplication::applicationPid())
                              .arg(++sequence)
                              .arg(suffix);
  return fi.dir().filePath(tmpName);
}
QByteArray readFilePrefix(const QString &path, qint64 maxBytes) {
  QFile f(path);
  if (!f.open(QIODevice::ReadOnly))
    return {};
  return f.read(maxBytes);
}

QByteArray readFileSuffix(const QString &path, qint64 maxBytes) {
  QFile f(path);
  if (!f.open(QIODevice::ReadOnly))
    return {};
  const qint64 size = f.size();
  if (size <= 0)
    return {};
  const qint64 want = qMin(size, maxBytes);
  if (!f.seek(size - want))
    return {};
  return f.read(want);
}
bool looksLikeZipArchive(const QByteArray &head, const QByteArray &tail) {
  if (!head.startsWith(QByteArrayLiteral("PK\x03\x04")) && !head.startsWith(QByteArrayLiteral("PK\x05\x06")))
    return false;
  return tail.contains(QByteArrayLiteral("PK\x05\x06"));
}

bool looksLikePdfDocument(const QByteArray &head, const QByteArray &tail) {
  if (!head.startsWith(QByteArrayLiteral("%PDF-")))
    return false;
  // A truncated/partial PDF (e.g. 16 bytes of "%PDF-1.4\npartial") has no EOF marker.
  return tail.contains(QByteArrayLiteral("%%EOF"));
}

bool looksLikeRtfDocument(const QByteArray &head) {
  return head.startsWith(QByteArrayLiteral("{\\rtf")) ||
         head.startsWith(QByteArray("\xD0\xCF\x11\xE0\xA1\xB1\x1A\xE1", 8));
}

bool validateInputDocument(const QString &inputPath, const QString &inExt, QString &errorOut) {
  const QFileInfo fi(inputPath);
  if (fi.size() <= 0) {
    errorOut = localizeText(QStringLiteral("输入文档为空（0 字节）"));
    return false;
  }

  const QString ext = inExt.toLower();
  static const QStringList zipInputs = {"docx", "docm", "dotx", "dotm", "xlsx", "xlsm", "xltx", "xltm",
                                        "xlam", "xlsb", "pptx", "pptm", "ppsx", "ppsm", "potx", "potm",
                                        "ppam", "sldx", "sldm", "odt",  "ott",  "ods",  "ots",  "odp",
                                        "otp",  "epub", "xps",  "oxps", "ofd"};
  if (zipInputs.contains(ext)) {
    if (!looksLikeZipArchive(readFilePrefix(inputPath, 16), readFileSuffix(inputPath, 65557))) {
      errorOut = localizeText(QStringLiteral("输入文件不是有效的压缩包文档（可能已损坏或扩展名与实际格式不符）"));
      return false;
    }
    return true;
  }
  if (ext == QLatin1String("pdf")) {
    if (!readFilePrefix(inputPath, 1024).contains(QByteArrayLiteral("%PDF-")) ||
        !readFileSuffix(inputPath, 2048).contains(QByteArrayLiteral("%%EOF"))) {
      errorOut = localizeText(QStringLiteral("输入文件不是有效的 PDF 文件（可能已损坏、被截断或扩展名不符）"));
      return false;
    }
    return true;
  }
  if (ext == QLatin1String("rtf")) {
    if (!readFilePrefix(inputPath, 64).trimmed().startsWith(QByteArrayLiteral("{\\rtf"))) {
      errorOut = localizeText(QStringLiteral("输入文件不是有效的 RTF 文档"));
      return false;
    }
    return true;
  }
  if (ext == QLatin1String("fodt") || ext == QLatin1String("fods") || ext == QLatin1String("fodp")) {
    QByteArray head = readFilePrefix(inputPath, 256);
    if (head.startsWith(QByteArrayLiteral("\xEF\xBB\xBF")))
      head = head.mid(3);
    if (!head.trimmed().startsWith('<')) {
      errorOut = localizeText(QStringLiteral("输入文件不是有效的 XML 文档"));
      return false;
    }
    return true;
  }
  return true;
}
bool validateConvertedOutput(const QString &path, const QString &outExt, QString &errorOut) {
  const QFileInfo fi(path);
  if (!fi.exists() || !fi.isFile()) {
    errorOut = localizeText(QStringLiteral("转换引擎未生成输出文件"));
    return false;
  }
  if (fi.size() <= 0) {
    errorOut = localizeText(QStringLiteral("转换引擎生成的输出文件为空"));
    return false;
  }
  const QString ext = outExt.toLower();
  static const QStringList zipTargets = {"docx", "docm", "dotx", "dotm", "xlsx", "xlsm", "xltx", "xltm",
                                         "xlam", "xlsb", "pptx", "pptm", "ppsx", "ppsm", "potx", "potm",
                                         "ppam", "sldx", "sldm", "odt",  "ott",  "fodt", "ods",  "ots",
                                         "fods", "odp",  "otp",  "fodp", "epub", "xps",  "oxps", "ofd"};
  if (ext == QLatin1String("pdf")) {
    if (!looksLikePdfDocument(readFilePrefix(path, 16), readFileSuffix(path, 2048))) {
      errorOut = localizeText(QStringLiteral("输出不是有效的 PDF 文件（可能被截断或引擎未真正写入）"));
      return false;
    }
    return true;
  }
  if (zipTargets.contains(ext)) {
    if (!looksLikeZipArchive(readFilePrefix(path, 16), readFileSuffix(path, 65557))) {
      errorOut = localizeText(QStringLiteral("输出不是有效的 OOXML/ODF/EPUB 压缩包（可能被截断）"));
      return false;
    }
    return true;
  }
  if (ext == QLatin1String("doc") || ext == QLatin1String("rtf") || ext == QLatin1String("wps")) {
    if (!looksLikeRtfDocument(readFilePrefix(path, 16))) {
      errorOut = localizeText(QStringLiteral("输出不是有效的 RTF/OLE 文档"));
      return false;
    }
    return true;
  }
  if (ext == QLatin1String("html") || ext == QLatin1String("htm")) {
    if (!readFilePrefix(path, 1024).contains('<')) {
      errorOut = localizeText(QStringLiteral("输出不是有效的 HTML 文件"));
      return false;
    }
    return true;
  }
  return true;
}

QString redactStagingPath(const QString &text, const QString &stagingPath, const QString &finalPath) {
  if (text.isEmpty() || stagingPath.isEmpty() || stagingPath == finalPath)
    return text;
  QString redacted = text;
  redacted.replace(stagingPath, finalPath);
  return redacted;
}

bool publishStagedOutput(const QString &stagingPath, const QString &finalPath, const QString &outExt,
                         QString &errorOut) {
  if (!validateConvertedOutput(stagingPath, outExt, errorOut)) {
    QFile::remove(stagingPath);
    return false;
  }
  if (QFileInfo::exists(finalPath))
    QFile::remove(finalPath);
  if (!QFile::rename(stagingPath, finalPath)) {
    QFile::remove(stagingPath);
    errorOut = localizeText(QStringLiteral("无法写入目标文件: %1")).arg(finalPath);
    return false;
  }
  return true;
}

} // namespace document

} // namespace FFChan
