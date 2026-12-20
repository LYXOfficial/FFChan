#include "services/document/DocumentPdfMetadata.h"
#include "services/document/DocumentPdfMetadataInternal.h"
#include "core/Localization.h"

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QList>
#include <QMap>
#include <QPair>
#include <QRegularExpression>
#include <QStringEncoder>
#include <QTemporaryFile>
#include <QVariantList>
#include <QVector>

#include <algorithm>

namespace FFChan {
namespace document {

using namespace pdf_metadata_detail;

namespace {

QByteArray encodePdfString(const QString &value) {
  bool pureAscii = true;
  for (QChar ch : value) {
    const ushort u = ch.unicode();
    if (u < 0x20 || u > 0x7E) {
      pureAscii = false;
      break;
    }
  }
  if (pureAscii) {
    QByteArray out("(");
    for (QChar ch : value) {
      const char c = ch.toLatin1();
      if (c == '\\' || c == '(' || c == ')')
        out.append('\\');
      out.append(c);
    }
    out.append(')');
    return out;
  }
  QStringEncoder enc(QStringEncoder::Utf16BE);
  const QByteArray u16 = enc.encode(value);
  QByteArray hex("<FEFF");
  hex.append(u16.toHex().toUpper());
  hex.append('>');
  return hex;
}

QString normalizePdfDateForWrite(const QString &input) {
  QString s = input.trimmed();
  if (s.isEmpty() || s.startsWith(QLatin1String("D:")))
    return s;
  // Accept YYYY-MM-DD[ HH:MM[:SS]] or YYYY:MM:DD HH:MM:SS
  static const QRegularExpression dtRe(
      QStringLiteral(R"(^(\d{4})[-/:](\d{2})[-/:](\d{2})(?:[ T](\d{2}):(\d{2})(?::(\d{2}))?)?$)"));
  const QRegularExpressionMatch m = dtRe.match(s);
  if (!m.hasMatch())
    return s;
  const QString hh = m.captured(4).isEmpty() ? QStringLiteral("00") : m.captured(4);
  const QString mm = m.captured(5).isEmpty() ? QStringLiteral("00") : m.captured(5);
  const QString ss = m.captured(6).isEmpty() ? QStringLiteral("00") : m.captured(6);
  return QStringLiteral("D:%1%2%3%4%5%6").arg(m.captured(1), m.captured(2), m.captured(3), hh, mm, ss);
}

QString xmlEscape(const QString &s) {
  QString out = s;
  out.replace(QLatin1Char('&'), QLatin1String("&amp;"));
  out.replace(QLatin1Char('<'), QLatin1String("&lt;"));
  out.replace(QLatin1Char('>'), QLatin1String("&gt;"));
  out.replace(QLatin1Char('"'), QLatin1String("&quot;"));
  return out;
}

QByteArray buildSyncedXmpPacket(const QMap<QString, QString> &infoMap) {
  QString body;
  const QString title = infoMap.value(QStringLiteral("Title")).trimmed();
  const QString author = infoMap.value(QStringLiteral("Author")).trimmed();
  const QString subject = infoMap.value(QStringLiteral("Subject")).trimmed();
  const QString keywords = infoMap.value(QStringLiteral("Keywords")).trimmed();
  const QString creator = infoMap.value(QStringLiteral("Creator")).trimmed();
  const QString producer = infoMap.value(QStringLiteral("Producer")).trimmed();
  const QString cDate = infoMap.value(QStringLiteral("CreationDate")).trimmed();
  const QString mDate = infoMap.value(QStringLiteral("ModDate")).trimmed();

  if (!title.isEmpty()) {
    body += QStringLiteral("<dc:title><rdf:Alt><rdf:li xml:lang=\"x-default\">%1</rdf:li></rdf:Alt></dc:title>\n")
                .arg(xmlEscape(title));
  }
  if (!author.isEmpty()) {
    body += QStringLiteral("<dc:creator><rdf:Seq><rdf:li>%1</rdf:li></rdf:Seq></dc:creator>\n").arg(xmlEscape(author));
  }
  if (!subject.isEmpty()) {
    body += QStringLiteral(
                "<dc:description><rdf:Alt><rdf:li xml:lang=\"x-default\">%1</rdf:li></rdf:Alt></dc:description>\n")
                .arg(xmlEscape(subject));
  }
  if (!keywords.isEmpty())
    body += QStringLiteral("<pdf:Keywords>%1</pdf:Keywords>\n").arg(xmlEscape(keywords));
  if (!producer.isEmpty())
    body += QStringLiteral("<pdf:Producer>%1</pdf:Producer>\n").arg(xmlEscape(producer));
  if (!creator.isEmpty())
    body += QStringLiteral("<xmp:CreatorTool>%1</xmp:CreatorTool>\n").arg(xmlEscape(creator));
  if (!cDate.isEmpty())
    body += QStringLiteral("<xmp:CreateDate>%1</xmp:CreateDate>\n").arg(xmlEscape(formatPdfDateForDisplay(cDate)));
  if (!mDate.isEmpty())
    body += QStringLiteral("<xmp:ModifyDate>%1</xmp:ModifyDate>\n").arg(xmlEscape(formatPdfDateForDisplay(mDate)));

  const QString xmp =
      QStringLiteral("<?xpacket begin=\"\xEF\xBB\xBF\" id=\"W5M0MpCehiHzreSzNTczkc9d\"?>\n"
                     "<x:xmpmeta xmlns:x=\"adobe:ns:meta/\">\n"
                     "<rdf:RDF xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\">\n"
                     "<rdf:Description rdf:about=\"\" "
                     "xmlns:dc=\"http://purl.org/dc/elements/1.1/\" "
                     "xmlns:pdf=\"http://ns.adobe.com/pdf/1.3/\" "
                     "xmlns:xmp=\"http://ns.adobe.com/xap/1.0/\">\n") +
      body +
      QStringLiteral("</rdf:Description>\n"
                     "</rdf:RDF>\n"
                     "</x:xmpmeta>\n"
                     "<?xpacket end=\"w\"?>");
  return xmp.toUtf8();
}

QByteArray sanitizePdfKey(const QString &key) {
  QByteArray raw = key.trimmed().toUtf8();
  QByteArray clean;
  for (char c : raw) {
    const unsigned char uc = static_cast<unsigned char>(c);
    if (uc > 0x20 && uc < 0x7F && !isPdfDelimiter(c) && c != '#')
      clean.append(c);
  }
  return clean;
}

bool atomicWriteBytes(const QString &targetPath, const QByteArray &bytes, QString *outError) {
  const QFileInfo fi(targetPath);
  const QString dirPath = fi.absolutePath();
  QDir().mkpath(dirPath);
  QString tmpPath;
  {
    QTemporaryFile tmp(dirPath + QStringLiteral("/.ffchan_pdfmeta_XXXXXX.pdf"));
    if (!tmp.open()) {
      if (outError)
        *outError = localizeText(QStringLiteral("无法创建临时文件"));
      return false;
    }
    const qint64 written = tmp.write(bytes);
    const bool flushed = tmp.flush();
    if (written != bytes.size() || !flushed) {
      if (outError)
        *outError = localizeText(QStringLiteral("写入临时文件失败"));
      return false;
    }
    tmpPath = tmp.fileName();
    // Destroy QTemporaryFile before renaming so its Windows OS handle is closed.
    tmp.setAutoRemove(false);
    tmp.close();
  }
  if (QFile::rename(tmpPath, targetPath))
    return true;
  const QFileInfo targetInfo(targetPath);
  if (!targetInfo.isDir() && targetInfo.exists() && QFile::remove(targetPath) && QFile::rename(tmpPath, targetPath))
    return true;
  QFile::remove(tmpPath);
  if (outError)
    *outError = localizeText(QStringLiteral("无法写出目标文件"));
  return false;
}

void appendBE64(QByteArray &out, quint64 v) {
  for (int i = 7; i >= 0; --i)
    out.append(static_cast<char>((v >> (static_cast<unsigned>(i) * 8u)) & 0xFFu));
}

} // namespace

bool applyPdfMetadataToFile(const QString &sourcePath, const QString &targetPath, const QString &mode,
                            const QVariantMap &fields, QString *outError) {
  if (sourcePath.isEmpty() || !QFileInfo::exists(sourcePath)) {
    if (outError)
      *outError = localizeText(QStringLiteral("输入文档不存在"));
    return false;
  }
  if (targetPath.isEmpty()) {
    if (outError)
      *outError = localizeText(QStringLiteral("输出路径不能为空"));
    return false;
  }

  QFile inFile(sourcePath);
  if (!inFile.open(QIODevice::ReadOnly)) {
    if (outError)
      *outError = localizeText(QStringLiteral("无法读取源文件"));
    return false;
  }
  const QByteArray origBytes = inFile.readAll();
  inFile.close();

  if (mode == QLatin1String("preserve")) {
    if (QFileInfo(sourcePath).canonicalFilePath() == QFileInfo(targetPath).canonicalFilePath() &&
        !QFileInfo(sourcePath).canonicalFilePath().isEmpty()) {
      return true;
    }
    return atomicWriteBytes(targetPath, origBytes, outError);
  }

  const TrailerInfo trailer = parseLastTrailer(origBytes);
  if (!trailer.valid) {
    if (outError)
      *outError = localizeText(QStringLiteral("无法解析 PDF 交叉引用表"));
    return false;
  }
  if (trailer.encrypted) {
    if (outError)
      *outError = localizeText(QStringLiteral("加密 PDF 不支持修改元数据"));
    return false;
  }

  QMap<QString, QString> finalInfo;
  if (mode == QLatin1String("edit")) {
    bool enc = false;
    finalInfo = readPdfInfoMapInternal(sourcePath, origBytes, trailer, enc);

    static const QList<QPair<QString, QString>> kStandardKeys = {
        {QStringLiteral("title"), QStringLiteral("Title")},
        {QStringLiteral("author"), QStringLiteral("Author")},
        {QStringLiteral("subject"), QStringLiteral("Subject")},
        {QStringLiteral("keywords"), QStringLiteral("Keywords")},
        {QStringLiteral("creator"), QStringLiteral("Creator")},
        {QStringLiteral("producer"), QStringLiteral("Producer")},
        {QStringLiteral("creationDate"), QStringLiteral("CreationDate")},
        {QStringLiteral("modDate"), QStringLiteral("ModDate")},
    };
    for (const auto &kv : kStandardKeys) {
      if (!fields.contains(kv.first))
        continue;
      const QString v = fields.value(kv.first).toString().trimmed();
      if (v.isEmpty()) {
        finalInfo.remove(kv.second);
      } else if (kv.second == QLatin1String("CreationDate") || kv.second == QLatin1String("ModDate")) {
        finalInfo.insert(kv.second, normalizePdfDateForWrite(v));
      } else {
        finalInfo.insert(kv.second, v);
      }
    }

    const QVariantList rawEdits = fields.value(QStringLiteral("rawEdits")).toList();
    for (const QVariant &itemVar : rawEdits) {
      const QVariantMap item = itemVar.toMap();
      const QByteArray cleanKey = sanitizePdfKey(item.value(QStringLiteral("key")).toString());
      if (cleanKey.isEmpty())
        continue;
      const QString keyStr = QString::fromLatin1(cleanKey);
      const bool removed = item.value(QStringLiteral("removed"), false).toBool();
      const QString val = item.value(QStringLiteral("value")).toString().trimmed();
      if (removed || val.isEmpty()) {
        finalInfo.remove(keyStr);
      } else if (keyStr == QLatin1String("CreationDate") || keyStr == QLatin1String("ModDate")) {
        finalInfo.insert(keyStr, normalizePdfDateForWrite(val));
      } else {
        finalInfo.insert(keyStr, val);
      }
    }
  }
  // If mode == "clear", finalInfo stays empty, wiping /Info and syncing empty XMP.

  QByteArray out = origBytes;
  if (!out.endsWith('\n') && !out.endsWith('\r'))
    out.append('\n');

  struct UpdatedObj {
    int objNum = 0;
    int genNum = 0;
    qint64 offset = 0;
  };
  QVector<UpdatedObj> updates;

  // 1. Allocate new /Info object so we never collide with ObjStm entries.
  const int newInfoObj = trailer.size;
  {
    UpdatedObj u;
    u.objNum = newInfoObj;
    u.genNum = 0;
    u.offset = out.size();
    updates.append(u);

    out.append(QByteArray::number(newInfoObj) + " 0 obj\n<<\n");
    for (auto it = finalInfo.cbegin(); it != finalInfo.cend(); ++it) {
      const QByteArray keyBytes = sanitizePdfKey(it.key());
      if (keyBytes.isEmpty() || it.value().isEmpty())
        continue;
      out.append('/');
      out.append(keyBytes);
      out.append(' ');
      out.append(encodePdfString(it.value()));
      out.append('\n');
    }
    out.append(">>\nendobj\n");
  }

  // 2. If the document has an existing XMP /Metadata object, override it with
  //    a synchronized (or emptied) XMP packet so Producer/CreatorTool never leak.
  int xmpGen = 0;
  const int xmpObj = findCatalogMetadataObject(origBytes, trailer, xmpGen);
  if (xmpObj > 0 && xmpObj < newInfoObj) {
    const QByteArray xmpBytes = buildSyncedXmpPacket(finalInfo);
    UpdatedObj u;
    u.objNum = xmpObj;
    u.genNum = xmpGen;
    u.offset = out.size();
    updates.append(u);

    out.append(QByteArray::number(xmpObj) + " " + QByteArray::number(xmpGen) + " obj\n");
    out.append("<< /Type /Metadata /Subtype /XML /Length " + QByteArray::number(xmpBytes.size()) + " >>\n");
    out.append("stream\n");
    out.append(xmpBytes);
    out.append("\nendstream\nendobj\n");
  }

  std::sort(updates.begin(), updates.end(), [](const UpdatedObj &a, const UpdatedObj &b) {
    return a.objNum < b.objNum;
  });

  if (!trailer.isXrefStream) {
    const qint64 xrefOffset = out.size();
    out.append("xref\n");
    for (const UpdatedObj &u : updates) {
      out.append(QByteArray::number(u.objNum) + " 1\n");
      const QByteArray offStr = QByteArray::number(u.offset).rightJustified(10, '0');
      const QByteArray genStr = QByteArray::number(u.genNum).rightJustified(5, '0');
      out.append(offStr + " " + genStr + " n \n");
    }
    const int newSize = std::max(trailer.size, newInfoObj + 1);
    out.append("trailer\n<<\n");
    out.append("/Size " + QByteArray::number(newSize) + "\n");
    out.append("/Root " + QByteArray::number(trailer.rootObj) + " " + QByteArray::number(trailer.rootGen) + " R\n");
    out.append("/Info " + QByteArray::number(newInfoObj) + " 0 R\n");
    out.append("/Prev " + QByteArray::number(trailer.prevXrefOffset) + "\n");
    if (!trailer.idRaw.isEmpty())
      out.append("/ID " + trailer.idRaw + "\n");
    out.append(">>\nstartxref\n");
    out.append(QByteArray::number(xrefOffset) + "\n%%EOF\n");
  } else {
    // PDF 1.5+ cross-reference stream incremental update
    const int xrefObj = newInfoObj + 1;
    const int newSize = xrefObj + 1;
    const qint64 xrefOffset = out.size();

    UpdatedObj selfEntry;
    selfEntry.objNum = xrefObj;
    selfEntry.genNum = 0;
    selfEntry.offset = xrefOffset;
    updates.append(selfEntry);

    std::sort(updates.begin(), updates.end(), [](const UpdatedObj &a, const UpdatedObj &b) {
      return a.objNum < b.objNum;
    });

    QByteArray indexArr("[");
    QByteArray streamData;
    streamData.reserve(updates.size() * 10);
    for (int i = 0; i < updates.size(); ++i) {
      const UpdatedObj &u = updates[i];
      if (i > 0)
        indexArr.append(' ');
      indexArr.append(QByteArray::number(u.objNum) + " 1");
      // /W [1 8 1]: type=1 (in-use uncompressed), 8-byte BE offset, 1-byte gen
      streamData.append(static_cast<char>(1));
      appendBE64(streamData, static_cast<quint64>(u.offset));
      streamData.append(static_cast<char>(static_cast<unsigned>(u.genNum) & 0xFFu));
    }
    indexArr.append(']');

    out.append(QByteArray::number(xrefObj) + " 0 obj\n<<\n");
    out.append("/Type /XRef\n");
    out.append("/Size " + QByteArray::number(newSize) + "\n");
    out.append("/W [1 8 1]\n");
    out.append("/Index " + indexArr + "\n");
    out.append("/Root " + QByteArray::number(trailer.rootObj) + " " + QByteArray::number(trailer.rootGen) + " R\n");
    out.append("/Info " + QByteArray::number(newInfoObj) + " 0 R\n");
    out.append("/Prev " + QByteArray::number(trailer.prevXrefOffset) + "\n");
    if (!trailer.idRaw.isEmpty())
      out.append("/ID " + trailer.idRaw + "\n");
    out.append("/Length " + QByteArray::number(streamData.size()) + "\n");
    out.append(">>\nstream\n");
    out.append(streamData);
    out.append("\nendstream\nendobj\nstartxref\n");
    out.append(QByteArray::number(xrefOffset) + "\n%%EOF\n");
  }

  return atomicWriteBytes(targetPath, out, outError);
}

} // namespace document
} // namespace FFChan
