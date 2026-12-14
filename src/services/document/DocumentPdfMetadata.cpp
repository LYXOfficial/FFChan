#include "services/document/DocumentPdfMetadata.h"
#include "services/document/DocumentPdfMetadataInternal.h"

#include <QByteArray>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QMap>
#include <QMetaType>
#include <QRegularExpression>
#include <QVariantList>

#ifdef FFCHAN_HAS_QT_PDF
#include <QPdfDocument>
#endif

#include <algorithm>

namespace FFChan {
namespace document {
namespace pdf_metadata_detail {

namespace {

void collectXmpFallback(const QByteArray &data, QMap<QString, QString> &infoMap) {
  const qsizetype xEnd = data.lastIndexOf("</x:xmpmeta>");
  if (xEnd < 0)
    return;
  const qsizetype xStart = data.lastIndexOf("<x:xmpmeta", xEnd);
  if (xStart < 0 || (xEnd - xStart) > 512 * 1024)
    return;
  const QString xml = QString::fromUtf8(data.mid(xStart, xEnd - xStart + 12));

  auto extractTag = [&](const QString &pattern) -> QString {
    const QRegularExpression re(pattern, QRegularExpression::DotMatchesEverythingOption);
    const QRegularExpressionMatch m = re.match(xml);
    if (!m.hasMatch())
      return {};
    QString v = m.captured(1).trimmed();
    v.replace(QLatin1String("&amp;"), QLatin1String("&"));
    v.replace(QLatin1String("&lt;"), QLatin1String("<"));
    v.replace(QLatin1String("&gt;"), QLatin1String(">"));
    v.replace(QLatin1String("&quot;"), QLatin1String("\""));
    v.replace(QLatin1String("&apos;"), QLatin1String("'"));
    return v;
  };
  auto putIfMissing = [&](const QString &key, const QString &val) {
    if (!val.isEmpty() && !infoMap.contains(key))
      infoMap.insert(key, val);
  };

  putIfMissing(QStringLiteral("Title"),
               extractTag(QStringLiteral(R"(<dc:title\b[^>]*>.*?<rdf:li\b[^>]*>([^<]+)</rdf:li>)")));
  putIfMissing(QStringLiteral("Author"),
               extractTag(QStringLiteral(R"(<dc:creator\b[^>]*>.*?<rdf:li\b[^>]*>([^<]+)</rdf:li>)")));
  putIfMissing(QStringLiteral("Subject"),
               extractTag(QStringLiteral(R"(<dc:description\b[^>]*>.*?<rdf:li\b[^>]*>([^<]+)</rdf:li>)")));
  putIfMissing(QStringLiteral("Keywords"), extractTag(QStringLiteral(R"(<pdf:Keywords\b[^>]*>([^<]+)</pdf:Keywords>)")));
  putIfMissing(QStringLiteral("Producer"), extractTag(QStringLiteral(R"(<pdf:Producer\b[^>]*>([^<]+)</pdf:Producer>)")));
  putIfMissing(QStringLiteral("Creator"),
               extractTag(QStringLiteral(R"(<xmp:CreatorTool\b[^>]*>([^<]+)</xmp:CreatorTool>)")));
  putIfMissing(QStringLiteral("CreationDate"),
               extractTag(QStringLiteral(R"(<xmp:CreateDate\b[^>]*>([^<]+)</xmp:CreateDate>)")));
  putIfMissing(QStringLiteral("ModDate"),
               extractTag(QStringLiteral(R"(<xmp:ModifyDate\b[^>]*>([^<]+)</xmp:ModifyDate>)")));
}

} // namespace

QString formatPdfDateForDisplay(const QString &raw) {
  QString s = raw.trimmed();
  if (!s.startsWith(QLatin1String("D:")))
    return s;
  static const QRegularExpression re(
      QStringLiteral(R"(^D:(\d{4})(\d{2})?(\d{2})?(\d{2})?(\d{2})?(\d{2})?(.*)$)"));
  const QRegularExpressionMatch m = re.match(s);
  if (!m.hasMatch())
    return s;
  const QString yr = m.captured(1);
  const QString mo = m.captured(2).isEmpty() ? QStringLiteral("01") : m.captured(2);
  const QString dy = m.captured(3).isEmpty() ? QStringLiteral("01") : m.captured(3);
  if (m.captured(4).isEmpty())
    return QStringLiteral("%1-%2-%3").arg(yr, mo, dy);
  const QString hh = m.captured(4);
  const QString mm = m.captured(5).isEmpty() ? QStringLiteral("00") : m.captured(5);
  const QString ss = m.captured(6).isEmpty() ? QStringLiteral("00") : m.captured(6);
  return QStringLiteral("%1-%2-%3 %4:%5:%6").arg(yr, mo, dy, hh, mm, ss);
}

QMap<QString, QString> readPdfInfoMapInternal(const QString &filePath, const QByteArray &data,
                                              const TrailerInfo &trailer, bool &outEncrypted) {
  QMap<QString, QString> infoMap;
  outEncrypted = trailer.encrypted;

  if (trailer.infoObj > 0) {
    const qsizetype body = findLastIndirectObjectBody(data, trailer.infoObj, trailer.infoGen);
    if (body >= 0) {
      qsizetype p = body;
      skipPdfWsAndComments(data, p, std::min<qsizetype>(data.size(), body + 256));
      if (p + 1 < data.size() && data[p] == '<' && data[p + 1] == '<') {
        const qsizetype dEnd = findDictEnd(data, p, std::min<qsizetype>(data.size(), p + 128 * 1024));
        if (dEnd > p)
          infoMap = parseInfoDictionary(data, p, dEnd);
      }
    }
  }

#ifdef FFCHAN_HAS_QT_PDF
  {
    QPdfDocument pdf;
    const QPdfDocument::Error err = pdf.load(filePath);
    if (err == QPdfDocument::Error::IncorrectPassword || err == QPdfDocument::Error::UnsupportedSecurityScheme) {
      outEncrypted = true;
    } else if (err == QPdfDocument::Error::None) {
      auto pull = [&](QPdfDocument::MetaDataField field, const QString &key) {
        if (infoMap.contains(key) && !infoMap.value(key).isEmpty())
          return;
        const QVariant v = pdf.metaData(field);
        if (!v.isValid())
          return;
        QString s;
        if (v.typeId() == QMetaType::QDateTime) {
          const QDateTime dt = v.toDateTime();
          if (dt.isValid())
            s = dt.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
        } else {
          s = v.toString().trimmed();
        }
        if (!s.isEmpty())
          infoMap.insert(key, s);
      };
      pull(QPdfDocument::MetaDataField::Title, QStringLiteral("Title"));
      pull(QPdfDocument::MetaDataField::Author, QStringLiteral("Author"));
      pull(QPdfDocument::MetaDataField::Subject, QStringLiteral("Subject"));
      pull(QPdfDocument::MetaDataField::Keywords, QStringLiteral("Keywords"));
      pull(QPdfDocument::MetaDataField::Creator, QStringLiteral("Creator"));
      pull(QPdfDocument::MetaDataField::Producer, QStringLiteral("Producer"));
      pull(QPdfDocument::MetaDataField::CreationDate, QStringLiteral("CreationDate"));
      pull(QPdfDocument::MetaDataField::ModificationDate, QStringLiteral("ModDate"));
    }
  }
#else
  Q_UNUSED(filePath)
#endif

  collectXmpFallback(data, infoMap);
  return infoMap;
}

} // namespace pdf_metadata_detail

using namespace pdf_metadata_detail;

QVariantMap readPdfMetadata(const QString &filePath) {
  QVariantMap out;
  out[QStringLiteral("valid")] = false;
  out[QStringLiteral("encrypted")] = false;
  out[QStringLiteral("canEditMetadata")] = false;
  out[QStringLiteral("hasMetadata")] = false;
  out[QStringLiteral("tagCount")] = 0;
  out[QStringLiteral("fields")] = QVariantMap();
  out[QStringLiteral("allTags")] = QVariantList();

  if (filePath.isEmpty() || !QFileInfo::exists(filePath))
    return out;

  QFile file(filePath);
  if (!file.open(QIODevice::ReadOnly))
    return out;
  if (file.size() > 256LL * 1024 * 1024)
    return out;
  const QByteArray data = file.readAll();
  file.close();

  const qsizetype hdrPos = data.left(1024).indexOf("%PDF-");
  if (hdrPos < 0)
    return out;

  const TrailerInfo trailer = parseLastTrailer(data);
  bool encrypted = trailer.encrypted;
  const QMap<QString, QString> infoMap = readPdfInfoMapInternal(filePath, data, trailer, encrypted);

  QVariantMap fields;
  fields[QStringLiteral("title")] = infoMap.value(QStringLiteral("Title"));
  fields[QStringLiteral("author")] = infoMap.value(QStringLiteral("Author"));
  fields[QStringLiteral("subject")] = infoMap.value(QStringLiteral("Subject"));
  fields[QStringLiteral("keywords")] = infoMap.value(QStringLiteral("Keywords"));
  fields[QStringLiteral("creator")] = infoMap.value(QStringLiteral("Creator"));
  fields[QStringLiteral("producer")] = infoMap.value(QStringLiteral("Producer"));
  fields[QStringLiteral("creationDate")] = formatPdfDateForDisplay(infoMap.value(QStringLiteral("CreationDate")));
  fields[QStringLiteral("modDate")] = formatPdfDateForDisplay(infoMap.value(QStringLiteral("ModDate")));

  QVariantList allTags;
  for (auto it = infoMap.cbegin(); it != infoMap.cend(); ++it) {
    if (it.value().trimmed().isEmpty())
      continue;
    QString displayVal = it.value();
    if (it.key() == QLatin1String("CreationDate") || it.key() == QLatin1String("ModDate"))
      displayVal = formatPdfDateForDisplay(displayVal);
    allTags.append(QVariantMap{{QStringLiteral("key"), it.key()},
                               {QStringLiteral("value"), displayVal},
                               {QStringLiteral("rawValue"), displayVal}});
  }

  out[QStringLiteral("valid")] = true;
  out[QStringLiteral("encrypted")] = encrypted;
  out[QStringLiteral("canEditMetadata")] = trailer.valid && !encrypted;
  out[QStringLiteral("hasMetadata")] = !allTags.isEmpty();
  out[QStringLiteral("tagCount")] = allTags.size();
  out[QStringLiteral("fields")] = fields;
  out[QStringLiteral("allTags")] = allTags;
  return out;
}

} // namespace document
} // namespace FFChan
