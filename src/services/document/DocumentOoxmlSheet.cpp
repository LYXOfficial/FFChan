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

QList<QPair<QString, QString>> xlsxSheetOrder(const QMap<QString, QByteArray> &entries) {
  QList<QPair<QString, QString>> sheets; // name, zip path
  QMap<QString, QString> relTargets;
  if (entries.contains(QStringLiteral("xl/_rels/workbook.xml.rels"))) {
    QXmlStreamReader rx(entries.value(QStringLiteral("xl/_rels/workbook.xml.rels")));
    while (!rx.atEnd()) {
      rx.readNext();
      if (rx.isStartElement() && rx.name() == QLatin1String("Relationship")) {
        const QString id = localAttribute(rx, "Id");
        QString target = localAttribute(rx, "Target");
        if (id.isEmpty() || target.isEmpty())
          continue;
        if (target.startsWith(QLatin1Char('/'))) {
          target = target.mid(1);
        } else if (!target.startsWith(QStringLiteral("xl/"))) {
          target = QStringLiteral("xl/") + target;
        }
        relTargets.insert(id, QDir::cleanPath(target));
      }
    }
  }
  if (entries.contains(QStringLiteral("xl/workbook.xml"))) {
    QXmlStreamReader wb(entries.value(QStringLiteral("xl/workbook.xml")));
    while (!wb.atEnd()) {
      wb.readNext();
      if (wb.isStartElement() && wb.name() == QLatin1String("sheet")) {
        const QString name = localAttribute(wb, "name");
        const QString rid = localAttribute(wb, "id"); // r:id -> local name "id"
        const QString path = relTargets.value(rid);
        if (!path.isEmpty() && entries.contains(path))
          sheets.append({name, path});
      }
    }
  }
  if (sheets.isEmpty()) {
    QStringList keys;
    for (auto it = entries.cbegin(); it != entries.cend(); ++it) {
      if (it.key().startsWith(QStringLiteral("xl/worksheets/sheet")) && it.key().endsWith(QStringLiteral(".xml"))) {
        keys << it.key();
      }
    }
    static const QRegularExpression numRe(QStringLiteral("sheet(\\d+)\\.xml$"));
    std::sort(keys.begin(), keys.end(), [&](const QString &a, const QString &b) {
      const auto ma = numRe.match(a);
      const auto mb = numRe.match(b);
      return (ma.hasMatch() ? ma.captured(1).toInt() : 0) < (mb.hasMatch() ? mb.captured(1).toInt() : 0);
    });
    for (const QString &k : keys)
      sheets.append({QString(), k});
  }
  return sheets;
}
bool extractXlsxSheetRows(const QByteArray &sheetXml, const QStringList &sharedStrings, QList<QStringList> &rowsOut,
                          qint64 maxRows) {
  QXmlStreamReader sx(sheetXml);
  QStringList curRow;
  QString cellType;
  int cellCol = 0;
  while (!sx.atEnd()) {
    sx.readNext();
    if (sx.isStartElement()) {
      const QString name = sx.name().toString();
      if (name == QLatin1String("row")) {
        curRow.clear();
        const QString rowRef = sx.attributes().value(QLatin1String("r")).toString();
        if (!rowRef.isEmpty()) {
          bool ok = false;
          const qint64 rowNumber = rowRef.toLongLong(&ok);
          if (ok && rowNumber > kMaxXlsxDeclaredRows)
            break; // corrupt/absurd row index
        }
      } else if (name == QLatin1String("c")) {
        const QString ref = sx.attributes().value(QLatin1String("r")).toString();
        cellType = sx.attributes().value(QLatin1String("t")).toString();
        // Clamp to the xlsx column limit instead of letting int overflow / huge loops happen
        // (docs review D3/DOC3-09).
        cellCol = ref.isEmpty() ? qMin(curRow.size(), kMaxXlsxColumns - 1)
                                : colLettersToZeroBased(xmlColumnToIndexHelper(ref));
        cellCol = qBound(0, cellCol, kMaxXlsxColumns - 1);
      } else if (name == QLatin1String("v") || name == QLatin1String("t")) {
        QString val = sx.readElementText();
        if (cellType == QLatin1String("s")) {
          bool ok = false;
          const int idx = val.toInt(&ok);
          if (ok && idx >= 0 && idx < sharedStrings.size())
            val = sharedStrings[idx];
        }
        while (curRow.size() <= cellCol && curRow.size() < kMaxXlsxColumns)
          curRow << QString();
        if (cellCol < curRow.size())
          curRow[cellCol] = val;
      }
    } else if (sx.isEndElement() && sx.name().toString() == QLatin1String("row")) {
      if (!curRow.isEmpty() && rowsOut.size() < maxRows)
        rowsOut << curRow;
    }
  }
  return !sx.hasError();
}
bool readXlsxSharedStrings(const QMap<QString, QByteArray> &entries, QStringList &out) {
  out.clear();
  if (!entries.contains(QStringLiteral("xl/sharedStrings.xml")))
    return true;
  QXmlStreamReader ss(entries.value(QStringLiteral("xl/sharedStrings.xml")));
  QString current;
  bool inSi = false;
  while (!ss.atEnd()) {
    ss.readNext();
    if (ss.isStartElement() && ss.name().toString() == QLatin1String("si")) {
      inSi = true;
      current.clear();
    } else if (ss.isStartElement() && ss.name().toString() == QLatin1String("t") && inSi) {
      current += ss.readElementText();
    } else if (ss.isEndElement() && ss.name().toString() == QLatin1String("si")) {
      inSi = false;
      out << current;
    }
  }
  return !ss.hasError();
}
bool extractXlsxSheets(const QString &xlsxPath, QList<QPair<QString, QList<QStringList>>> &sheetsOut) {
  sheetsOut.clear();
  QMap<QString, QByteArray> entries;
  if (!ZipMini::readAllEntries(xlsxPath, entries))
    return false;

  QStringList sharedStrings;
  if (!readXlsxSharedStrings(entries, sharedStrings))
    return false;

  const QList<QPair<QString, QString>> order = xlsxSheetOrder(entries);
  if (order.isEmpty())
    return false;

  qint64 remaining = kMaxXlsxCollectedRows;
  int index = 0;
  for (const auto &sheetRef : order) {
    QList<QStringList> rows;
    if (!extractXlsxSheetRows(entries.value(sheetRef.second), sharedStrings, rows, remaining)) {
      return false;
    }
    remaining -= rows.size();
    if (!rows.isEmpty()) {
      const QString name = sheetRef.first.isEmpty() ? QStringLiteral("Sheet%1").arg(index + 1) : sheetRef.first;
      sheetsOut.append({name, rows});
    }
    ++index;
    if (remaining <= 0)
      break;
  }
  return !sheetsOut.isEmpty();
}
bool extractXlsxToRows(const QString &xlsxPath, QList<QStringList> &rowsOut) {
  // Interactive preview keeps the first worksheet only (the QML preview has no sheet switcher).
  QMap<QString, QByteArray> entries;
  if (!ZipMini::readAllEntries(xlsxPath, entries))
    return false;

  QStringList sharedStrings;
  if (!readXlsxSharedStrings(entries, sharedStrings))
    return false;

  const QList<QPair<QString, QString>> sheets = xlsxSheetOrder(entries);
  if (sheets.isEmpty())
    return false;
  return extractXlsxSheetRows(entries.value(sheets.first().second), sharedStrings, rowsOut, kMaxXlsxCollectedRows) &&
         !rowsOut.isEmpty();
}
bool writeMinimalXlsx(const QString &outPath, const QList<QStringList> &rows) {
  QString sheetRows;
  for (int r = 0; r < rows.size(); ++r) {
    sheetRows += QStringLiteral("<row r=\"%1\">").arg(r + 1);
    for (int c = 0; c < rows[r].size(); ++c) {
      const QString ref = QStringLiteral("%1%2").arg(colZeroBasedToLetters(c)).arg(r + 1);
      sheetRows +=
          QStringLiteral("<c r=\"%1\" t=\"inlineStr\"><is><t>%2</t></is></c>").arg(ref, xmlEscapeText(rows[r][c]));
    }
    sheetRows += QStringLiteral("</row>");
  }
  QMap<QString, QByteArray> files;
  files["[Content_Types].xml"] =
      "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
      "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">"
      "<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
      "<Default Extension=\"xml\" ContentType=\"application/xml\"/>"
      "<Override PartName=\"/xl/workbook.xml\" "
      "ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.sheet.main+xml\"/>"
      "<Override PartName=\"/xl/worksheets/sheet1.xml\" "
      "ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml\"/>"
      "</Types>";
  files["_rels/.rels"] = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
                         "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
                         "<Relationship Id=\"rId1\" "
                         "Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument\" "
                         "Target=\"xl/workbook.xml\"/>"
                         "</Relationships>";
  files["xl/workbook.xml"] = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
                             "<workbook xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\" "
                             "xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\">"
                             "<sheets><sheet name=\"Sheet1\" sheetId=\"1\" r:id=\"rId1\"/></sheets></workbook>";
  files["xl/_rels/workbook.xml.rels"] =
      "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
      "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
      "<Relationship Id=\"rId1\" "
      "Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/worksheet\" "
      "Target=\"worksheets/sheet1.xml\"/>"
      "</Relationships>";
  files["xl/worksheets/sheet1.xml"] =
      QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
                     "<worksheet xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\">"
                     "<sheetData>%1</sheetData></worksheet>")
          .arg(sheetRows)
          .toUtf8();
  return ZipMini::writeAllEntries(outPath, files);
}

} // namespace document

} // namespace FFChan
