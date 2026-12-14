#include "services/document/DocumentPdfMetadataInternal.h"

#include <QByteArray>
#include <QMap>
#include <QRegularExpression>
#include <QString>
#include <QStringDecoder>

#include <algorithm>

namespace FFChan {
namespace document {
namespace pdf_metadata_detail {

namespace {

bool isPdfWhitespace(char c) {
  return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f' || c == '\0';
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
  QString decoded = utf8.decode(raw);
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
          raw.append(static_cast<char>(static_cast<unsigned>(oct) & 0xFFu));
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
        name.append(static_cast<char>(static_cast<unsigned>(v) & 0xFFu));
        pos += 3;
        continue;
      }
    }
    name.append(data[pos++]);
  }
  return name;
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

} // namespace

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

} // namespace pdf_metadata_detail
} // namespace document
} // namespace FFChan
