#include "services/document/DocumentPdfMetadata.h"
#include "core/Localization.h"

#include <QByteArray>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMap>
#include <QRegularExpression>
#include <QSet>
#include <QStringDecoder>
#include <QStringEncoder>
#include <QTemporaryFile>
#include <QVariantList>

#ifdef FFCHAN_HAS_QT_PDF
#include <QPdfDocument>
#endif

#include <algorithm>

namespace FFChan {
namespace document {

namespace {

bool isPdfWhitespace(char c) {
  return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f' || c == '\0';
}

bool isPdfDelimiter(char c) {
  return c == '(' || c == ')' || c == '<' || c == '>' || c == '[' || c == ']' || c == '{' || c == '}' || c == '/' ||
         c == '%';
}

void skipPdfWsAndComments(const QByteArray &data, qsizetype &pos, qsizetype limit) {
  while (pos < limit) {
    if (isPdfWhitespace(data[pos])) {
      ++pos;
    } else if (data[pos] == '%') {
      while (pos < limit && data[pos] != '\n' && data[pos] != '\r')
        ++pos;
    } else {
      break;
    }
  }
}

QString decodePdfBytesToString(const QByteArray &raw) {
  if (raw.isEmpty())
    return {};
  // UTF-16BE BOM
  if (raw.size() >= 2 && static_cast<quint8>(raw[0]) == 0xFE && static_cast<quint8>(raw[1]) == 0xFF) {
    QStringDecoder dec(QStringDecoder::Utf16BE);
    return dec.decode(raw.mid(2));
  }
  // UTF-16LE BOM (non-standard but seen in the wild)
  if (raw.size() >= 2 && static_cast<quint8>(raw[0]) == 0xFF && static_cast<quint8>(raw[1]) == 0xFE) {
    QStringDecoder dec(QStringDecoder::Utf16LE);
    return dec.decode(raw.mid(2));
  }
  // UTF-8 BOM (PDF 2.0)
  if (raw.size() >= 3 && static_cast<quint8>(raw[0]) == 0xEF && static_cast<quint8>(raw[1]) == 0xBB &&
      static_cast<quint8>(raw[2]) == 0xBF) {
    return QString::fromUtf8(raw.mid(3));
  }
  // Valid UTF-8 or Latin1/PDFDocEncoding fallback
  QStringDecoder utf8(QStringDecoder::Utf8, QStringConverter::Flag::Stateless);
  const QString decoded = utf8.decode(raw);
  if (!utf8.hasError())
    return decoded;
  return QString::fromLatin1(raw);
}

bool parsePdfLiteralString(const QByteArray &data, qsizetype &pos, qsizetype limit, QString &out) {
  if (pos >= limit || data[pos] != '(')
    return false;
  ++pos;
  QByteArray raw;
  int depth = 1;
  while (pos < limit && depth > 0) {
    const char c = data[pos++];
    if (c == '\\') {
      if (pos >= limit)
        break;
      const char esc = data[pos++];
      switch (esc) {
      case 'n': raw.append('\n'); break;
      case 'r': raw.append('\r'); break;
      case 't': raw.append('\t'); break;
      case 'b': raw.append('\b'); break;
      case 'f': raw.append('\f'); break;
      case '(': raw.append('('); break;
      case ')': raw.append(')'); break;
      case '\\': raw.append('\\'); break;
      case '\r':
        if (pos < limit && data[pos] == '\n')
          ++pos;
        break;
      case '\n':
        break;
      default:
        if (esc >= '0' && esc <= '7') {
          int oct = esc - '0';
          for (int k = 0; k < 2 && pos < limit && data[pos] >= '0' && data[pos] <= '7'; ++k) {
            oct = (oct * 8) + (data[pos++] - '0');
          }
          raw.append(static_cast<char>(oct & 0xFF));
        } else {
          raw.append(esc);
        }
        break;
      }
    } else if (c == '(') {
      ++depth;
      raw.append(c);
    } else if (c == ')') {
      --depth;
      if (depth > 0)
        raw.append(c);
    } else {
      raw.append(c);
    }
  }
  out = decodePdfBytesToString(raw).trimmed();
  return true;
}

bool parsePdfHexString(const QByteArray &data, qsizetype &pos, qsizetype limit, QString &out) {
  if (pos >= limit || data[pos] != '<' || (pos + 1 < limit && data[pos + 1] == '<'))
    return false;
  ++pos;
  QByteArray hexDigits;
  while (pos < limit && data[pos] != '>') {
    const char c = data[pos++];
    if (!isPdfWhitespace(c))
      hexDigits.append(c);
  }
  if (pos < limit && data[pos] == '>')
    ++pos;
  if (hexDigits.size() % 2 != 0)
    hexDigits.append('0');
  const QByteArray raw = QByteArray::fromHex(hexDigits);
  out = decodePdfBytesToString(raw).trimmed();
  return true;
}

QByteArray parsePdfName(const QByteArray &data, qsizetype &pos, qsizetype limit) {
  if (pos >= limit || data[pos] != '/')
    return {};
  ++pos;
  QByteArray name;
  while (pos < limit && !isPdfWhitespace(data[pos]) && !isPdfDelimiter(data[pos])) {
    if (data[pos] == '#' && pos + 2 < limit) {
      bool ok = false;
      const int v = data.mid(pos + 1, 2).toInt(&ok, 16);
      if (ok) {
        name.append(static_cast<char>(v & 0xFF));
        pos += 3;
        continue;
      }
    }
    name.append(data[pos++]);
  }
  return name;
}

// Find matching `>>` for a `<<` starting at `dictStart`, returning the index
// right AFTER `>>` (or -1 if malformed).
qsizetype findDictEnd(const QByteArray &data, qsizetype dictStart, qsizetype limit) {
  if (dictStart + 1 >= limit || data[dictStart] != '<' || data[dictStart + 1] != '<')
    return -1;
  qsizetype pos = dictStart + 2;
  int depth = 1;
  while (pos < limit && depth > 0) {
    const char c = data[pos];
    if (c == '%') {
      while (pos < limit && data[pos] != '\n' && data[pos] != '\r')
        ++pos;
    } else if (c == '(') {
      QString dummy;
      parsePdfLiteralString(data, pos, limit, dummy);
    } else if (c == '<' && pos + 1 < limit && data[pos + 1] == '<') {
      ++depth;
      pos += 2;
    } else if (c == '>' && pos + 1 < limit && data[pos + 1] == '>') {
      --depth;
      pos += 2;
    } else {
      ++pos;
    }
  }
  return depth == 0 ? pos : -1;
}

void skipPdfValue(const QByteArray &data, qsizetype &pos, qsizetype limit) {
  skipPdfWsAndComments(data, pos, limit);
  if (pos >= limit)
    return;
  const char c = data[pos];
  if (c == '(') {
    QString dummy;
    parsePdfLiteralString(data, pos, limit, dummy);
  } else if (c == '<' && pos + 1 < limit && data[pos + 1] == '<') {
    const qsizetype end = findDictEnd(data, pos, limit);
    pos = (end > pos) ? end : limit;
  } else if (c == '<') {
    QString dummy;
    parsePdfHexString(data, pos, limit, dummy);
  } else if (c == '[') {
    ++pos;
    int depth = 1;
    while (pos < limit && depth > 0) {
      if (data[pos] == '(') {
        QString dummy;
        parsePdfLiteralString(data, pos, limit, dummy);
      } else if (data[pos] == '[') {
        ++depth;
        ++pos;
      } else if (data[pos] == ']') {
        --depth;
        ++pos;
      } else {
        ++pos;
      }
    }
  } else if (c == '/') {
    parsePdfName(data, pos, limit);
  } else {
    // Number, bool, null, or indirect ref `N G R`
    auto readToken = [&]() -> QByteArray {
      skipPdfWsAndComments(data, pos, limit);
      const qsizetype s = pos;
      while (pos < limit && !isPdfWhitespace(data[pos]) && !isPdfDelimiter(data[pos]))
        ++pos;
      return data.mid(s, pos - s);
    };
    const QByteArray t1 = readToken();
    bool ok1 = false;
    t1.toInt(&ok1);
    if (ok1) {
      const qsizetype save = pos;
      const QByteArray t2 = readToken();
      bool ok2 = false;
      t2.toInt(&ok2);
      if (ok2) {
        const QByteArray t3 = readToken();
        if (t3 == "R")
          return;
      }
      pos = save;
    }
  }
}

// Parse string entries from a PDF dictionary `<< ... >>`.
QMap<QString, QString> parseInfoDictionary(const QByteArray &data, qsizetype dictStart, qsizetype dictEnd) {
  QMap<QString, QString> out;
  qsizetype pos = dictStart + 2;
  const qsizetype innerEnd = dictEnd - 2;
  while (pos < innerEnd) {
    skipPdfWsAndComments(data, pos, innerEnd);
    if (pos >= innerEnd || data[pos] != '/')
      break;
    const QString key = QString::fromUtf8(parsePdfName(data, pos, innerEnd));
    skipPdfWsAndComments(data, pos, innerEnd);
    if (pos >= innerEnd)
      break;
    QString val;
    if (data[pos] == '(') {
      if (parsePdfLiteralString(data, pos, innerEnd, val) && !key.isEmpty())
        out.insert(key, val);
    } else if (data[pos] == '<' && (pos + 1 >= innerEnd || data[pos + 1] != '<')) {
      if (parsePdfHexString(data, pos, innerEnd, val) && !key.isEmpty())
        out.insert(key, val);
    } else {
      skipPdfValue(data, pos, innerEnd);
    }
  }
  return out;
}

// Locate the LAST indirect object definition `objNum genNum obj` in `data`.
// Returns offset right after "obj" keyword, or -1 if not found.
qsizetype findLastIndirectObjectBody(const QByteArray &data, int objNum, int genNum) {
  const QByteArray needle = QByteArray::number(objNum) + " " + QByteArray::number(genNum) + " obj";
  qsizetype searchEnd = data.size();
  while (searchEnd > 0) {
    const qsizetype idx = data.lastIndexOf(needle, searchEnd - 1);
    if (idx < 0)
      return -1;
    const bool validBefore = (idx == 0 || data[idx - 1] == '\n' || data[idx - 1] == '\r' || data[idx - 1] == ' ');
    const qsizetype after = idx + needle.size();
    const bool validAfter =
        (after >= data.size() || isPdfWhitespace(data[after]) || data[after] == '<' || data[after] == '[');
    if (validBefore && validAfter)
      return after;
    searchEnd = idx;
  }
  return -1;
}

struct TrailerInfo {
  bool valid = false;
  bool isXrefStream = false;
  bool encrypted = false;
  qint64 prevXrefOffset = -1;
  int size = 0;
  int rootObj = -1;
  int rootGen = 0;
  int infoObj = -1;
  int infoGen = 0;
  QByteArray idRaw; // raw `[<...> <...>]` slice if present
};

bool parseRefAfterKey(const QByteArray &dictBytes, const QByteArray &key, int &outObj, int &outGen) {
  static const QRegularExpression reCache;
  Q_UNUSED(reCache)
  const QRegularExpression re(QString::fromLatin1(key) + QStringLiteral(R"(\s+(\d+)\s+(\d+)\s+R\b)"));
  const QRegularExpressionMatch m = re.match(QString::fromLatin1(dictBytes));
  if (!m.hasMatch())
    return false;
  outObj = m.captured(1).toInt();
  outGen = m.captured(2).toInt();
  return true;
}

TrailerInfo parseLastTrailer(const QByteArray &data) {
  TrailerInfo info;
  const qsizetype sxrefPos = data.lastIndexOf("startxref");
  if (sxrefPos < 0)
    return info;

  qsizetype p = sxrefPos + 9;
  skipPdfWsAndComments(data, p, data.size());
  qsizetype numStart = p;
  while (p < data.size() && data[p] >= '0' && data[p] <= '9')
    ++p;
  if (p == numStart)
    return info;
  bool ok = false;
  const qint64 xrefOff = data.mid(numStart, p - numStart).toLongLong(&ok);
  if (!ok || xrefOff < 0 || xrefOff >= data.size())
    return info;

  info.prevXrefOffset = xrefOff;
  qsizetype dictStart = -1;
  qsizetype dictEnd = -1;

  qsizetype xp = static_cast<qsizetype>(xrefOff);
  skipPdfWsAndComments(data, xp, data.size());
  if (data.mid(xp, 4) == "xref") {
    info.isXrefStream = false;
    const qsizetype trPos = data.indexOf("trailer", xp);
    if (trPos < 0 || trPos > sxrefPos)
      return info;
    dictStart = data.indexOf("<<", trPos);
    if (dictStart < 0 || dictStart > sxrefPos)
      return info;
    dictEnd = findDictEnd(data, dictStart, sxrefPos);
  } else {
    // PDF 1.5+ cross-reference stream object at xrefOff
    info.isXrefStream = true;
    const qsizetype objEndLimit = std::min<qsizetype>(data.size(), xp + 4096);
    dictStart = data.indexOf("<<", xp);
    if (dictStart < 0 || dictStart >= objEndLimit)
      return info;
    dictEnd = findDictEnd(data, dictStart, std::min<qsizetype>(data.size(), dictStart + 65536));
  }
  if (dictStart < 0 || dictEnd <= dictStart)
    return info;

  const QByteArray dictBytes = data.mid(dictStart, dictEnd - dictStart);
  if (dictBytes.contains("/Encrypt"))
    info.encrypted = true;

  {
    static const QRegularExpression sizeRe(QStringLiteral(R"(/Size\s+(\d+)\b)"));
    const QRegularExpressionMatch m = sizeRe.match(QString::fromLatin1(dictBytes));
    if (m.hasMatch())
      info.size = m.captured(1).toInt();
  }
  parseRefAfterKey(dictBytes, "/Root", info.rootObj, info.rootGen);
  parseRefAfterKey(dictBytes, "/Info", info.infoObj, info.infoGen);

  // Preserve /ID array if present
  const qsizetype idPos = dictBytes.indexOf("/ID");
  if (idPos >= 0) {
    qsizetype arrStart = dictBytes.indexOf('[', idPos);
    qsizetype arrEnd = arrStart >= 0 ? dictBytes.indexOf(']', arrStart) : -1;
    if (arrStart >= 0 && arrEnd > arrStart && (arrEnd - arrStart) < 512)
      info.idRaw = dictBytes.mid(arrStart, arrEnd - arrStart + 1);
  }

  info.valid = (info.size > 0 && info.rootObj > 0);
  return info;
}

int findCatalogMetadataObject(const QByteArray &data, const TrailerInfo &trailer, int &outGen) {
  outGen = 0;
  // 1. Direct lookup in /Root catalog object
  if (trailer.rootObj > 0) {
    const qsizetype body = findLastIndirectObjectBody(data, trailer.rootObj, trailer.rootGen);
    if (body >= 0) {
      qsizetype p = body;
      skipPdfWsAndComments(data, p, std::min<qsizetype>(data.size(), body + 256));
      if (p + 1 < data.size() && data[p] == '<' && data[p + 1] == '<') {
        const qsizetype dEnd = findDictEnd(data, p, std::min<qsizetype>(data.size(), p + 32768));
        if (dEnd > p) {
          int mObj = -1, mGen = 0;
          if (parseRefAfterKey(data.mid(p, dEnd - p), "/Metadata", mObj, mGen)) {
            outGen = mGen;
            return mObj;
          }
        }
      }
    }
  }
  // 2. Fallback scan for an uncompressed `/Type /Metadata` + `/Subtype /XML` object
  qsizetype searchEnd = data.size();
  while (searchEnd > 0) {
    const qsizetype mPos = data.lastIndexOf("/Subtype", searchEnd - 1);
    if (mPos < 0)
      break;
    const qsizetype winStart = std::max<qsizetype>(0, mPos - 256);
    const qsizetype winEnd = std::min<qsizetype>(data.size(), mPos + 256);
    const QByteArray win = data.mid(winStart, winEnd - winStart);
    if (win.contains("/XML") && win.contains("/Metadata")) {
      static const QRegularExpression objRe(QStringLiteral(R"((\d+)\s+(\d+)\s+obj\b)"));
      auto it = objRe.globalMatch(QString::fromLatin1(win));
      QRegularExpressionMatch lastM;
      while (it.hasNext())
        lastM = it.next();
      if (lastM.hasMatch()) {
        outGen = lastM.captured(2).toInt();
        return lastM.captured(1).toInt();
      }
    }
    searchEnd = mPos;
  }
  return -1;
}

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
  const QString s = input.trimmed();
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

QString formatPdfDateForDisplay(const QString &raw) {
  const QString s = raw.trimmed();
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
  QTemporaryFile tmp(dirPath + QStringLiteral("/.ffchan_pdfmeta_XXXXXX.pdf"));
  tmp.setAutoRemove(false);
  if (!tmp.open()) {
    if (outError)
      *outError = localizeText(QStringLiteral("无法创建临时文件"));
    return false;
  }
  const QString tmpPath = tmp.fileName();
  const qint64 written = tmp.write(bytes);
  tmp.flush();
  tmp.close();
  if (written != bytes.size()) {
    QFile::remove(tmpPath);
    if (outError)
      *outError = localizeText(QStringLiteral("写入临时文件失败"));
    return false;
  }
  if (QFile::exists(targetPath) && !QFile::remove(targetPath)) {
    QFile::remove(tmpPath);
    if (outError)
      *outError = localizeText(QStringLiteral("无法写出目标文件"));
    return false;
  }
  if (!QFile::rename(tmpPath, targetPath)) {
    QFile::remove(tmpPath);
    if (outError)
      *outError = localizeText(QStringLiteral("无法写出目标文件"));
    return false;
  }
  return true;
}

void appendBE64(QByteArray &out, quint64 v) {
  for (int i = 7; i >= 0; --i)
    out.append(static_cast<char>((v >> (i * 8)) & 0xFF));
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

} // namespace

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
      streamData.append(static_cast<char>(u.genNum & 0xFF));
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
