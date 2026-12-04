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
#include <QSettings>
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

bool writeMinimalRtfDoc(const QString &outPath, const QString &plainText) {
  QString rtf = QStringLiteral(
      "{\\rtf1\\ansi\\ansicpg936\\deff0{\\fonttbl{\\f0\\fnil\\fcharset134 SimSun;}{\\f1\\fswiss Sans Serif;}}"
      "\\viewkind4\\uc1\\pard\\f0\\fs22 ");
  for (const QChar ch : plainText) {
    const ushort u = ch.unicode();
    if (ch == QLatin1Char('\\'))
      rtf += QStringLiteral("\\\\");
    else if (ch == QLatin1Char('{'))
      rtf += QStringLiteral("\\{");
    else if (ch == QLatin1Char('}'))
      rtf += QStringLiteral("\\}");
    else if (ch == QLatin1Char('\n'))
      rtf += QStringLiteral("\\par\n");
    else if (ch == QLatin1Char('\r'))
      continue;
    else if (ch == QLatin1Char('\t'))
      rtf += QStringLiteral("\\tab ");
    else if (u < 128)
      rtf += ch;
    else
      rtf += QStringLiteral("\\u%1?").arg(static_cast<short>(u));
  }
  rtf += QStringLiteral("}\n");
  QFile f(outPath);
  if (!f.open(QIODevice::WriteOnly | QIODevice::Text))
    return false;
  f.write(rtf.toUtf8());
  return true;
}
QString stripRtfToPlainText(const QString &rtf);

bool extractLegacyOfficeText(const QString &filePath, const QString &ext, QString &htmlOut, QString &plainOut) {
  // 1. Check RTF / HTML disguised as .doc/.xls first (clean Unicode decoding via stripRtfToPlainText)
  QFile f(filePath);
  QByteArray raw;
  if (f.open(QIODevice::ReadOnly)) {
    raw = f.read(8 * 1024 * 1024);
    f.close();
  }
  if (raw.startsWith("{\\rtf")) {
    plainOut = stripRtfToPlainText(QString::fromUtf8(raw)).trimmed();
    if (!plainOut.isEmpty()) {
      htmlOut = QStringLiteral("<!DOCTYPE html><html><meta charset=\"utf-8\"><body><p>%1</p></body></html>")
                    .arg(plainOut.toHtmlEscaped().replace('\n', QStringLiteral("<br>")));
      return true;
    }
  }
  const QByteArray headLower = raw.left(512).toLower();
  if (headLower.contains("<html") || headLower.contains("<!doctype html")) {
    htmlOut = QString::fromUtf8(raw);
    QTextDocument doc;
    doc.setHtml(htmlOut);
    plainOut = doc.toPlainText().trimmed();
    return !plainOut.isEmpty();
  }

  // 2. Lightweight CLI helpers if available on system for binary OLE2 files
  if (ext == "doc" || ext == "dot" || ext == "wps") {
    const QString antiword = QStandardPaths::findExecutable(QStringLiteral("antiword"));
    if (!antiword.isEmpty()) {
      QProcess p;
      p.start(antiword, QStringList() << filePath);
      if (p.waitForFinished(10000) && p.exitCode() == 0) {
        plainOut = QString::fromUtf8(p.readAllStandardOutput()).trimmed();
        if (!plainOut.isEmpty()) {
          htmlOut = QStringLiteral("<!DOCTYPE html><html><meta charset=\"utf-8\"><body><pre>%1</pre></body></html>")
                        .arg(plainOut.toHtmlEscaped());
          return true;
        }
      }
    }
    const QString catdoc = QStandardPaths::findExecutable(QStringLiteral("catdoc"));
    if (!catdoc.isEmpty()) {
      QProcess p;
      p.start(catdoc, QStringList() << QStringLiteral("-d") << QStringLiteral("utf-8") << filePath);
      if (p.waitForFinished(10000) && p.exitCode() == 0) {
        plainOut = QString::fromUtf8(p.readAllStandardOutput()).trimmed();
        if (!plainOut.isEmpty()) {
          htmlOut = QStringLiteral("<!DOCTYPE html><html><meta charset=\"utf-8\"><body><pre>%1</pre></body></html>")
                        .arg(plainOut.toHtmlEscaped());
          return true;
        }
      }
    }
  } else if (ext == "xls" || ext == "xlt" || ext == "et") {
    const QString xls2csv = QStandardPaths::findExecutable(QStringLiteral("xls2csv"));
    if (!xls2csv.isEmpty()) {
      QProcess p;
      p.start(xls2csv, QStringList() << QStringLiteral("-d") << QStringLiteral("utf-8") << filePath);
      if (p.waitForFinished(10000) && p.exitCode() == 0) {
        plainOut = QString::fromUtf8(p.readAllStandardOutput()).trimmed();
        if (!plainOut.isEmpty()) {
          htmlOut = QStringLiteral("<!DOCTYPE html><html><meta charset=\"utf-8\"><body><pre>%1</pre></body></html>")
                        .arg(plainOut.toHtmlEscaped());
          return true;
        }
      }
    }
  } else if (ext == "ppt" || ext == "pps" || ext == "pot" || ext == "dps") {
    const QString catppt = QStandardPaths::findExecutable(QStringLiteral("catppt"));
    if (!catppt.isEmpty()) {
      QProcess p;
      p.start(catppt, QStringList() << QStringLiteral("-d") << QStringLiteral("utf-8") << filePath);
      if (p.waitForFinished(10000) && p.exitCode() == 0) {
        plainOut = QString::fromUtf8(p.readAllStandardOutput()).trimmed();
        if (!plainOut.isEmpty()) {
          htmlOut = QStringLiteral("<!DOCTYPE html><html><meta charset=\"utf-8\"><body><pre>%1</pre></body></html>")
                        .arg(plainOut.toHtmlEscaped());
          return true;
        }
      }
    }
  }

  // 3. Built-in zero-dependency OLE2 UTF-16LE text run scan
  if (raw.isEmpty())
    return false;

  // OLE2 CFBF signature: D0 CF 11 E0 A1 B1 1A E1 -> scan readable UTF-16LE text runs
  static const QByteArray oleSig = QByteArray::fromHex("d0cf11e0a1b11ae1");
  if (raw.startsWith(oleSig)) {
    QStringList runs;
    QString cur;
    const int n = raw.size();
    for (int i = 512; i + 1 < n; i += 2) {
      const unsigned int loByte = static_cast<unsigned char>(raw[i]);
      const unsigned int hiByte = static_cast<unsigned char>(raw[i + 1]);
      const ushort u = static_cast<ushort>(loByte | (hiByte << 8U));
      const bool okChar = (u >= 0x20 && u <= 0x7E) || (u >= 0x4E00 && u <= 0x9FFF) || (u >= 0x3000 && u <= 0x303F) ||
                          (u >= 0xFF00 && u <= 0xFFEF) || u == '\n' || u == '\r' || u == '\t';
      if (okChar) {
        cur += (u == '\r') ? QLatin1Char('\n') : QChar(u);
      } else {
        const QString trimmed = cur.trimmed();
        if (trimmed.size() >= 6 && !trimmed.contains(QStringLiteral("Root Entry")) &&
            !trimmed.contains(QStringLiteral("WordDocument")) && !trimmed.contains(QStringLiteral("Microsoft"))) {
          runs << trimmed;
        }
        cur.clear();
      }
    }
    if (!runs.isEmpty()) {
      plainOut = runs.join(QStringLiteral("\n\n"));
      htmlOut = QStringLiteral("<!DOCTYPE html><html><meta charset=\"utf-8\"><body><p>%1</p></body></html>")
                    .arg(plainOut.toHtmlEscaped().replace('\n', QStringLiteral("<br>")));
      return true;
    }
  }
  return false;
}
bool writeTableRtfDoc(const QString &outPath, const QList<QStringList> &rows) {
  int maxCols = 0;
  for (const QStringList &r : rows)
    maxCols = qMax(maxCols, r.size());
  if (maxCols == 0)
    return writeMinimalRtfDoc(outPath, QString());

  auto rtfEscape = [](const QString &s) -> QString {
    QString out;
    for (const QChar ch : s) {
      const ushort u = ch.unicode();
      if (ch == QLatin1Char('\\'))
        out += QStringLiteral("\\\\");
      else if (ch == QLatin1Char('{'))
        out += QStringLiteral("\\{");
      else if (ch == QLatin1Char('}'))
        out += QStringLiteral("\\}");
      else if (ch == QLatin1Char('\n'))
        out += QStringLiteral("\\line ");
      else if (ch == QLatin1Char('\r'))
        continue;
      else if (u < 128)
        out += ch;
      else
        out += QStringLiteral("\\u%1?").arg(static_cast<short>(u));
    }
    return out;
  };

  const int cellW = qMax(900, 9000 / maxCols);
  QString rtf = QStringLiteral(
      "{\\rtf1\\ansi\\ansicpg936\\deff0{\\fonttbl{\\f0\\fnil\\fcharset134 SimSun;}{\\f1\\fswiss Sans Serif;}}"
      "\\viewkind4\\uc1\\f0\\fs20\n");
  for (int r = 0; r < rows.size(); ++r) {
    rtf += QStringLiteral("\\trowd\\trgaph108");
    for (int c = 0; c < maxCols; ++c) {
      rtf += QStringLiteral("\\clbrdrt\\brdrs\\brdrw10\\clbrdrl\\brdrs\\brdrw10\\clbrdrb\\brdrs\\brdrw10\\clbrdrr\\brdr"
                            "s\\brdrw10\\cellx%1")
                 .arg((c + 1) * cellW);
    }
    rtf += QLatin1Char('\n');
    for (int c = 0; c < maxCols; ++c) {
      const QString cell = (c < rows[r].size()) ? rows[r][c] : QString();
      rtf += QStringLiteral("\\pard\\intbl %1%2%3\\cell ")
                 .arg(r == 0 ? QStringLiteral("\\b ") : QString(), rtfEscape(cell),
                      r == 0 ? QStringLiteral("\\b0 ") : QString());
    }
    rtf += QStringLiteral("\\row\n");
  }
  rtf += QStringLiteral("}\n");

  QFile f(outPath);
  if (!f.open(QIODevice::WriteOnly | QIODevice::Text))
    return false;
  f.write(rtf.toUtf8());
  return true;
}

} // namespace document

} // namespace FFChan
