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

QList<QStringList> parseDelimited(const QString &text, QChar delim) {
  QList<QStringList> rows;
  QStringList currentRow;
  QString field;
  bool inQuotes = false;

  for (int i = 0; i < text.size(); ++i) {
    const QChar c = text[i];
    if (inQuotes) {
      if (c == '"') {
        if (i + 1 < text.size() && text[i + 1] == '"') {
          field += '"';
          ++i;
        } else {
          inQuotes = false;
        }
      } else {
        field += c;
      }
    } else {
      if (c == '"') {
        inQuotes = true;
      } else if (c == delim) {
        currentRow << field;
        field.clear();
      } else if (c == '\r') {
        continue;
      } else if (c == '\n') {
        currentRow << field;
        field.clear();
        if (!(currentRow.size() == 1 && currentRow.first().isEmpty())) {
          rows << currentRow;
        }
        currentRow.clear();
      } else {
        field += c;
      }
    }
  }
  if (!field.isEmpty() || !currentRow.isEmpty()) {
    currentRow << field;
    rows << currentRow;
  }
  return rows;
}
QString serializeDelimited(const QList<QStringList> &rows, QChar delim) {
  QString out;
  for (const QStringList &row : rows) {
    QStringList escaped;
    for (QString cell : row) {
      if (cell.contains(delim) || cell.contains('"') || cell.contains('\n')) {
        cell.replace('"', QStringLiteral("\"\""));
        escaped << QStringLiteral("\"%1\"").arg(cell);
      } else {
        escaped << cell;
      }
    }
    out += escaped.join(delim) + '\n';
  }
  return out;
}
QString rowsToHtmlTableFragment(const QList<QStringList> &rows) {
  QString html = QStringLiteral("<table>\n");
  for (int r = 0; r < rows.size(); ++r) {
    html += QStringLiteral("<tr>");
    const QString tag = (r == 0) ? QStringLiteral("th") : QStringLiteral("td");
    for (const QString &cell : rows[r]) {
      html += QStringLiteral("<%1>%2</%1>").arg(tag, cell.toHtmlEscaped());
    }
    html += QStringLiteral("</tr>\n");
  }
  html += QStringLiteral("</table>\n");
  return html;
}
QString rowsToHtmlTable(const QList<QStringList> &rows) {
  return QStringLiteral("<!DOCTYPE html><html><head><meta charset=\"utf-8\">"
                        "<style>body{font-family:sans-serif;padding:24px;}table{border-collapse:collapse;width:100%;}"
                        "th,td{border:1px solid #d0d7de;padding:8px 10px;text-align:left;}"
                        "th{background:#f3f4f6;font-weight:600;}</style></head><body>%1</body></html>\n")
      .arg(rowsToHtmlTableFragment(rows));
}
QString rowsToMarkdownTable(const QList<QStringList> &rows) {
  if (rows.isEmpty())
    return QString();
  QString out;
  int cols = 0;
  for (const QStringList &r : rows)
    cols = qMax(cols, r.size());
  auto fmtRow = [&](const QStringList &r) {
    QStringList cells;
    for (int i = 0; i < cols; ++i) {
      QString c = (i < r.size()) ? r[i] : QString();
      c.replace('|', QStringLiteral("\\|"));
      cells << c;
    }
    return QStringLiteral("| %1 |\n").arg(cells.join(QStringLiteral(" | ")));
  };
  out += fmtRow(rows.first());
  QStringList sep;
  for (int i = 0; i < cols; ++i)
    sep << QStringLiteral("---");
  out += QStringLiteral("| %1 |\n").arg(sep.join(QStringLiteral(" | ")));
  for (int r = 1; r < rows.size(); ++r) {
    out += fmtRow(rows[r]);
  }
  return out;
}
QJsonValue yamlToJson(const YAML::Node &node) {
  if (node.IsNull() || !node.IsDefined())
    return QJsonValue::Null;
  if (node.IsScalar()) {
    const std::string &s = node.Scalar();
    if (s == "true")
      return true;
    if (s == "false")
      return false;
    bool okInt = false;
    const qlonglong iv = QString::fromStdString(s).toLongLong(&okInt);
    if (okInt)
      return iv;
    bool okDbl = false;
    const double dv = QString::fromStdString(s).toDouble(&okDbl);
    if (okDbl)
      return dv;
    return QString::fromStdString(s);
  }
  if (node.IsSequence()) {
    QJsonArray arr;
    for (const auto &it : node)
      arr.append(yamlToJson(it));
    return arr;
  }
  if (node.IsMap()) {
    QJsonObject obj;
    for (const auto &kv : node) {
      obj.insert(QString::fromStdString(kv.first.as<std::string>()), yamlToJson(kv.second));
    }
    return obj;
  }
  return QJsonValue::Null;
}
YAML::Node jsonToYaml(const QJsonValue &val) {
  if (val.isBool())
    return YAML::Node(val.toBool());
  if (val.isDouble())
    return YAML::Node(val.toDouble());
  if (val.isString())
    return YAML::Node(val.toString().toStdString());
  if (val.isArray()) {
    YAML::Node seq(YAML::NodeType::Sequence);
    for (const auto &item : val.toArray())
      seq.push_back(jsonToYaml(item));
    return seq;
  }
  if (val.isObject()) {
    YAML::Node map(YAML::NodeType::Map);
    const QJsonObject obj = val.toObject();
    for (auto it = obj.begin(); it != obj.end(); ++it) {
      map[it.key().toStdString()] = jsonToYaml(it.value());
    }
    return map;
  }
  return YAML::Node();
}

} // namespace document

} // namespace FFChan
