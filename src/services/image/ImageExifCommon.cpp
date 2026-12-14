#include "services/image/ImageExifInternal.h"
#include <QStringDecoder>
#include <QStringEncoder>
#include <algorithm>
#include <numeric>
#include <utility>

namespace FFChan {
namespace image_detail {

int typeUnitSize(quint16 type) {
  switch (type) {
  case kTypeByte:
  case kTypeAscii:
  case kTypeSByte:
  case kTypeUndefined:
    return 1;
  case kTypeShort:
  case kTypeSShort:
    return 2;
  case kTypeLong:
  case kTypeSLong:
  case kTypeFloat:
  case kTypeIfd:
    return 4;
  case kTypeRational:
  case kTypeSRational:
  case kTypeDouble:
    return 8;
  default:
    return 0;
  }
}

bool readU16(const QByteArray &b, qsizetype off, bool be, quint16 &out) {
  if (off < 0 || off + 2 > b.size())
    return false;
  const auto *p = reinterpret_cast<const quint8 *>(b.constData() + off);
  out = be ? static_cast<quint16>((quint32(p[0]) << 8u) | quint32(p[1]))
           : static_cast<quint16>(quint32(p[0]) | (quint32(p[1]) << 8u));
  return true;
}

bool readU32(const QByteArray &b, qsizetype off, bool be, quint32 &out) {
  if (off < 0 || off + 4 > b.size())
    return false;
  const auto *p = reinterpret_cast<const quint8 *>(b.constData() + off);
  if (be) {
    out = (quint32(p[0]) << 24u) | (quint32(p[1]) << 16u) | (quint32(p[2]) << 8u) | quint32(p[3]);
  } else {
    out = quint32(p[0]) | (quint32(p[1]) << 8u) | (quint32(p[2]) << 16u) | (quint32(p[3]) << 24u);
  }
  return true;
}

void appendU16LE(QByteArray &out, quint16 v) {
  const char buf[2] = {static_cast<char>(static_cast<quint32>(v) & 0xFFu),
                       static_cast<char>((static_cast<quint32>(v) >> 8u) & 0xFFu)};
  out.append(buf, 2);
}

void appendU32LE(QByteArray &out, quint32 v) {
  const char buf[4] = {static_cast<char>(v & 0xFFu), static_cast<char>((v >> 8u) & 0xFFu),
                       static_cast<char>((v >> 16u) & 0xFFu), static_cast<char>((v >> 24u) & 0xFFu)};
  out.append(buf, 4);
}

void writeU32At(QByteArray &out, qsizetype off, quint32 v, bool be) {
  if (off < 0 || off + 4 > out.size())
    return;
  if (be) {
    out[off + 0] = static_cast<char>((v >> 24u) & 0xFFu);
    out[off + 1] = static_cast<char>((v >> 16u) & 0xFFu);
    out[off + 2] = static_cast<char>((v >> 8u) & 0xFFu);
    out[off + 3] = static_cast<char>(v & 0xFFu);
  } else {
    out[off + 0] = static_cast<char>(v & 0xFFu);
    out[off + 1] = static_cast<char>((v >> 8u) & 0xFFu);
    out[off + 2] = static_cast<char>((v >> 16u) & 0xFFu);
    out[off + 3] = static_cast<char>((v >> 24u) & 0xFFu);
  }
}

void appendU32BE(QByteArray &out, quint32 v) {
  const char buf[4] = {static_cast<char>((v >> 24u) & 0xFFu), static_cast<char>((v >> 16u) & 0xFFu),
                       static_cast<char>((v >> 8u) & 0xFFu), static_cast<char>(v & 0xFFu)};
  out.append(buf, 4);
}

quint16 readU16LE(const QByteArray &b, qsizetype off) {
  quint16 v = 0;
  readU16(b, off, false, v);
  return v;
}

quint32 readU32LE(const QByteArray &b, qsizetype off) {
  quint32 v = 0;
  readU32(b, off, false, v);
  return v;
}

bool isImageLayoutTag(quint16 tag) {
  switch (tag) {
  case 0x00FE: // NewSubfileType
  case 0x00FF: // SubfileType
  case 0x0100: // ImageWidth
  case 0x0101: // ImageLength
  case 0x0102: // BitsPerSample
  case 0x0103: // Compression
  case 0x0106: // PhotometricInterpretation
  case 0x0107: // Thresholding
  case 0x0108: // CellWidth
  case 0x0109: // CellLength
  case 0x010A: // FillOrder
  case 0x0111: // StripOffsets
  case 0x0115: // SamplesPerPixel
  case 0x0116: // RowsPerStrip
  case 0x0117: // StripByteCounts
  case 0x0118: // MinSampleValue
  case 0x0119: // MaxSampleValue
  case 0x011C: // PlanarConfiguration
  case 0x0122: // GrayResponseUnit
  case 0x0123: // GrayResponseCurve
  case 0x0124: // T4Options
  case 0x0125: // T6Options
  case 0x012D: // TransferFunction
  case 0x013D: // Predictor
  case 0x0140: // ColorMap
  case 0x0141: // HalftoneHints
  case 0x0142: // TileWidth
  case 0x0143: // TileLength
  case 0x0144: // TileOffsets
  case 0x0145: // TileByteCounts
  case 0x014C: // InkSet
  case 0x014D: // InkNames
  case 0x014E: // NumberOfInks
  case 0x0150: // DotRange
  case 0x0151: // TargetPrinter
  case 0x0152: // ExtraSamples
  case 0x0153: // SampleFormat
  case 0x0154: // SMinSampleValue
  case 0x0155: // SMaxSampleValue
  case 0x015B: // JPEGTables
  case 0x0200: // JPEGProc
  case 0x0201: // JPEGInterchangeFormat
  case 0x0202: // JPEGInterchangeFormatLength
  case 0x0203: // JPEGRestartInterval
  case 0x0205: // JPEGLosslessPredictors
  case 0x0206: // JPEGPointTransforms
  case 0x0207: // JPEGQTables
  case 0x0208: // JPEGDCTables
  case 0x0209: // JPEGACTables
  case 0x0211: // YCbCrCoefficients
  case 0x0212: // YCbCrSubSampling
  case 0x0213: // YCbCrPositioning
  case 0x0214: // ReferenceBlackWhite
    return true;
  default:
    return false;
  }
}

const ExifEntry *findEntry(const QVector<ExifEntry> &entries, quint16 tag) {
  for (const ExifEntry &e : entries) {
    if (e.tag == tag)
      return &e;
  }
  return nullptr;
}

void setOrReplaceEntry(QVector<ExifEntry> &entries, const ExifEntry &entry) {
  for (ExifEntry &e : entries) {
    if (e.tag == entry.tag) {
      e = entry;
      return;
    }
  }
  entries.append(entry);
}

void removeEntry(QVector<ExifEntry> &entries, quint16 tag) {
  entries.erase(std::remove_if(entries.begin(), entries.end(), [tag](const ExifEntry &e) { return e.tag == tag; }),
                entries.end());
}

ExifEntry makeAsciiEntry(quint16 tag, const QString &value) {
  QByteArray utf8 = value.toUtf8();
  utf8.append('\0');
  ExifEntry e;
  e.tag = tag;
  e.type = kTypeAscii;
  e.count = static_cast<quint32>(utf8.size());
  e.data = std::move(utf8);
  return e;
}

ExifEntry makeShortEntry(quint16 tag, quint16 value) {
  ExifEntry e;
  e.tag = tag;
  e.type = kTypeShort;
  e.count = 1;
  appendU16LE(e.data, value);
  return e;
}

ExifEntry makeLongEntry(quint16 tag, quint32 value) {
  ExifEntry e;
  e.tag = tag;
  e.type = kTypeLong;
  e.count = 1;
  appendU32LE(e.data, value);
  return e;
}

ExifEntry makeRationalEntry(quint16 tag, quint32 num, quint32 den) {
  ExifEntry e;
  e.tag = tag;
  e.type = kTypeRational;
  e.count = 1;
  appendU32LE(e.data, num);
  appendU32LE(e.data, den == 0 ? 1 : den);
  return e;
}

ExifEntry makeUserCommentEntry(const QString &value) {
  ExifEntry e;
  e.tag = kTagUserComment;
  e.type = kTypeUndefined;
  bool pureAscii = true;
  for (QChar ch : value) {
    if (ch.unicode() > 0x7F) {
      pureAscii = false;
      break;
    }
  }
  if (pureAscii) {
    e.data = QByteArray("ASCII\0\0\0", 8) + value.toLatin1();
  } else {
    QStringEncoder enc(QStringEncoder::Utf16LE);
    e.data = QByteArray("UNICODE\0", 8) + enc.encode(value);
  }
  e.count = static_cast<quint32>(e.data.size());
  return e;
}

QString decodeAscii(const QByteArray &data) {
  qsizetype len = data.size();
  while (len > 0 && data.at(len - 1) == '\0')
    --len;
  return QString::fromUtf8(data.constData(), len).trimmed();
}

QString decodeUserComment(const QByteArray &data) {
  if (data.size() >= 8) {
    const QByteArray prefix = data.left(8);
    const QByteArray payload = data.mid(8);
    if (prefix.startsWith("ASCII")) {
      return decodeAscii(payload);
    }
    if (prefix.startsWith("UNICODE")) {
      QStringDecoder dec(QStringDecoder::Utf16LE);
      QString s = dec.decode(payload);
      while (!s.isEmpty() && s.back() == QChar('\0'))
        s.chop(1);
      return s.trimmed();
    }
    if (prefix.startsWith("JIS")) {
      return decodeAscii(payload);
    }
  }
  return decodeAscii(data);
}

QString decodeXpUnicode(const QByteArray &data) {
  QStringDecoder dec(QStringDecoder::Utf16LE);
  QString s = dec.decode(data);
  while (!s.isEmpty() && s.back() == QChar('\0'))
    s.chop(1);
  return s.trimmed();
}

QString formatRationalDouble(quint32 num, quint32 den, bool preferFraction) {
  if (den == 0)
    return {};
  if (preferFraction && num > 0 && num < den) {
    const quint32 g = std::gcd(num, den);
    return QStringLiteral("%1/%2").arg(num / g).arg(den / g);
  }
  const double v = static_cast<double>(num) / static_cast<double>(den);
  QString s = QString::number(v, 'f', 4);
  if (s.contains(QLatin1Char('.'))) {
    while (s.endsWith(QLatin1Char('0')))
      s.chop(1);
    if (s.endsWith(QLatin1Char('.')))
      s.chop(1);
  }
  return s;
}

double decodeGpsDms(const QByteArray &data) {
  if (data.size() < 24)
    return 0.0;
  auto rat = [&](int idx) -> double {
    const quint32 n = readU32LE(data, idx * 8);
    const quint32 d = readU32LE(data, idx * 8 + 4);
    return d == 0 ? 0.0 : static_cast<double>(n) / static_cast<double>(d);
  };
  return rat(0) + rat(1) / 60.0 + rat(2) / 3600.0;
}

QString trimDecimal(double val, int precision) {
  QString s = QString::number(val, 'f', precision);
  if (s.contains(QLatin1Char('.'))) {
    while (s.endsWith(QLatin1Char('0')))
      s.chop(1);
    if (s.endsWith(QLatin1Char('.')))
      s.chop(1);
  }
  return s;
}

} // namespace image_detail
} // namespace FFChan
