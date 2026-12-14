#include "core/Localization.h"
#include "services/image/ImageExif.h"
#include "services/image/ImageInternal.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QProcess>
#include <QRegularExpression>
#include <QSet>
#include <QStringDecoder>
#include <QStringEncoder>
#include <QTemporaryFile>

#include <zlib.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <numeric>

namespace FFChan {
namespace image_detail {

namespace {

constexpr quint16 kTypeByte = 1;
constexpr quint16 kTypeAscii = 2;
constexpr quint16 kTypeShort = 3;
constexpr quint16 kTypeLong = 4;
constexpr quint16 kTypeRational = 5;
constexpr quint16 kTypeSByte = 6;
constexpr quint16 kTypeUndefined = 7;
constexpr quint16 kTypeSShort = 8;
constexpr quint16 kTypeSLong = 9;
constexpr quint16 kTypeSRational = 10;
constexpr quint16 kTypeFloat = 11;
constexpr quint16 kTypeDouble = 12;
constexpr quint16 kTypeIfd = 13;

constexpr quint16 kTagNewSubfileType = 0x00FE;
constexpr quint16 kTagImageDescription = 0x010E;
constexpr quint16 kTagMake = 0x010F;
constexpr quint16 kTagModel = 0x0110;
constexpr quint16 kTagStripOffsets = 0x0111;
constexpr quint16 kTagOrientation = 0x0112;
constexpr quint16 kTagStripByteCounts = 0x0117;
constexpr quint16 kTagFreeOffsets = 0x0120;
constexpr quint16 kTagFreeByteCounts = 0x0121;
constexpr quint16 kTagSoftware = 0x0131;
constexpr quint16 kTagDateTime = 0x0132;
constexpr quint16 kTagArtist = 0x013B;
constexpr quint16 kTagTileOffsets = 0x0144;
constexpr quint16 kTagTileByteCounts = 0x0145;
constexpr quint16 kTagSubIfds = 0x014A;
constexpr quint16 kTagJpegInterchangeFormat = 0x0201;
constexpr quint16 kTagJpegInterchangeLen = 0x0202;
constexpr quint16 kTagXmp = 0x02BC;
constexpr quint16 kTagCopyright = 0x8298;
constexpr quint16 kTagExposureTime = 0x829A;
constexpr quint16 kTagFNumber = 0x829D;
constexpr quint16 kTagIptcNaa = 0x83BB;
constexpr quint16 kTagExifIfdPointer = 0x8769;
constexpr quint16 kTagIccProfile = 0x8773;
constexpr quint16 kTagGpsIfdPointer = 0x8825;
constexpr quint16 kTagIsoSpeedRatings = 0x8827;
constexpr quint16 kTagPhotographicSensitivity = 0x8830;
constexpr quint16 kTagRecommendedExposureIndex = 0x8832;
constexpr quint16 kTagDateTimeOriginal = 0x9003;
constexpr quint16 kTagDateTimeDigitized = 0x9004;
constexpr quint16 kTagFocalLength = 0x920A;
constexpr quint16 kTagMakerNote = 0x927C;
constexpr quint16 kTagUserComment = 0x9286;
constexpr quint16 kTagXpTitle = 0x9C9B;
constexpr quint16 kTagXpComment = 0x9C9C;
constexpr quint16 kTagXpAuthor = 0x9C9D;
constexpr quint16 kTagInteropIfdPointer = 0xA005;
constexpr quint16 kTagLensModel = 0xA434;

constexpr quint16 kGpsVersionId = 0x0000;
constexpr quint16 kGpsLatRef = 0x0001;
constexpr quint16 kGpsLat = 0x0002;
constexpr quint16 kGpsLonRef = 0x0003;
constexpr quint16 kGpsLon = 0x0004;
constexpr quint16 kGpsAltRef = 0x0005;
constexpr quint16 kGpsAlt = 0x0006;

constexpr int kJpegMaxExifTiffBytes = 65527; // 65535 - 2 (len) - 6 ("Exif\0\0")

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
  out = be ? static_cast<quint16>((p[0] << 8) | p[1]) : static_cast<quint16>(p[0] | (p[1] << 8));
  return true;
}

bool readU32(const QByteArray &b, qsizetype off, bool be, quint32 &out) {
  if (off < 0 || off + 4 > b.size())
    return false;
  const auto *p = reinterpret_cast<const quint8 *>(b.constData() + off);
  if (be) {
    out = (quint32(p[0]) << 24) | (quint32(p[1]) << 16) | (quint32(p[2]) << 8) | quint32(p[3]);
  } else {
    out = quint32(p[0]) | (quint32(p[1]) << 8) | (quint32(p[2]) << 16) | (quint32(p[3]) << 24);
  }
  return true;
}

void appendU16LE(QByteArray &out, quint16 v) {
  const char buf[2] = {static_cast<char>(v & 0xFF), static_cast<char>((v >> 8) & 0xFF)};
  out.append(buf, 2);
}

void appendU32LE(QByteArray &out, quint32 v) {
  const char buf[4] = {static_cast<char>(v & 0xFF), static_cast<char>((v >> 8) & 0xFF),
                       static_cast<char>((v >> 16) & 0xFF), static_cast<char>((v >> 24) & 0xFF)};
  out.append(buf, 4);
}

void writeU32At(QByteArray &out, qsizetype off, quint32 v, bool be) {
  if (off < 0 || off + 4 > out.size())
    return;
  if (be) {
    out[off + 0] = static_cast<char>((v >> 24) & 0xFF);
    out[off + 1] = static_cast<char>((v >> 16) & 0xFF);
    out[off + 2] = static_cast<char>((v >> 8) & 0xFF);
    out[off + 3] = static_cast<char>(v & 0xFF);
  } else {
    out[off + 0] = static_cast<char>(v & 0xFF);
    out[off + 1] = static_cast<char>((v >> 8) & 0xFF);
    out[off + 2] = static_cast<char>((v >> 16) & 0xFF);
    out[off + 3] = static_cast<char>((v >> 24) & 0xFF);
  }
}

void appendU32BE(QByteArray &out, quint32 v) {
  const char buf[4] = {static_cast<char>((v >> 24) & 0xFF), static_cast<char>((v >> 16) & 0xFF),
                       static_cast<char>((v >> 8) & 0xFF), static_cast<char>(v & 0xFF)};
  out.append(buf, 4);
}

quint16 readU16LE(const QByteArray &b, qsizetype off = 0) {
  quint16 v = 0;
  readU16(b, off, false, v);
  return v;
}

quint32 readU32LE(const QByteArray &b, qsizetype off = 0) {
  quint32 v = 0;
  readU32(b, off, false, v);
  return v;
}

qint32 readI32LE(const QByteArray &b, qsizetype off = 0) {
  return static_cast<qint32>(readU32LE(b, off));
}

QByteArray normalizeToLittleEndian(quint16 tag, quint16 type, quint32 count, const QByteArray &raw, bool srcBe) {
  if (!srcBe || tag == kTagIptcNaa)
    return raw;
  QByteArray out = raw;
  const int unit = typeUnitSize(type);
  if (unit <= 1) {
    // UserComment UNICODE\0 uses UTF-16BE in MM TIFF; convert to UTF-16LE.
    if (tag == kTagUserComment && out.size() >= 10 && out.startsWith("UNICODE\0")) {
      for (qsizetype i = 8; i + 1 < out.size(); i += 2) {
        std::swap(out[i], out[i + 1]);
      }
    }
    return out;
  }
  if (type == kTypeRational || type == kTypeSRational) {
    // Two 32-bit values per rational
    for (quint32 i = 0; i < count * 2; ++i) {
      const qsizetype off = static_cast<qsizetype>(i) * 4;
      if (off + 4 <= out.size()) {
        std::swap(out[off], out[off + 3]);
        std::swap(out[off + 1], out[off + 2]);
      }
    }
    return out;
  }
  for (quint32 i = 0; i < count; ++i) {
    const qsizetype off = static_cast<qsizetype>(i) * unit;
    if (off + unit > out.size())
      break;
    for (int k = 0; k < unit / 2; ++k) {
      std::swap(out[off + k], out[off + unit - 1 - k]);
    }
  }
  return out;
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

bool parseIfdBlock(const QByteArray &tiff, quint32 offset, bool be, QSet<quint32> &visited, QVector<ExifEntry> &outEntries,
                   quint32 &outNextIfd) {
  outEntries.clear();
  outNextIfd = 0;
  if (offset == 0 || offset >= static_cast<quint32>(tiff.size()) || visited.contains(offset))
    return false;
  visited.insert(offset);

  quint16 count = 0;
  if (!readU16(tiff, offset, be, count))
    return false;
  if (count > 2048)
    return false;

  const qsizetype entriesStart = static_cast<qsizetype>(offset) + 2;
  const qsizetype entriesEnd = entriesStart + static_cast<qsizetype>(count) * 12;
  if (entriesEnd > tiff.size())
    return false;

  for (quint16 i = 0; i < count; ++i) {
    const qsizetype pos = entriesStart + static_cast<qsizetype>(i) * 12;
    quint16 tag = 0, type = 0;
    quint32 valCount = 0;
    readU16(tiff, pos, be, tag);
    readU16(tiff, pos + 2, be, type);
    readU32(tiff, pos + 4, be, valCount);

    const int unit = typeUnitSize(type);
    if (unit <= 0)
      continue;
    const quint64 totalBytes = static_cast<quint64>(valCount) * static_cast<quint64>(unit);
    if (totalBytes > 4ULL * 1024 * 1024)
      continue;

    QByteArray raw;
    if (totalBytes <= 4) {
      raw = tiff.mid(pos + 8, static_cast<qsizetype>(totalBytes));
    } else {
      quint32 valOffset = 0;
      readU32(tiff, pos + 8, be, valOffset);
      if (static_cast<quint64>(valOffset) + totalBytes > static_cast<quint64>(tiff.size()))
        continue;
      raw = tiff.mid(static_cast<qsizetype>(valOffset), static_cast<qsizetype>(totalBytes));
    }

    ExifEntry entry;
    entry.tag = tag;
    entry.type = type;
    entry.count = valCount;
    entry.data = normalizeToLittleEndian(tag, type, valCount, raw, be);
    outEntries.append(std::move(entry));
  }

  if (entriesEnd + 4 <= tiff.size())
    readU32(tiff, entriesEnd, be, outNextIfd);
  return true;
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
  e.data = utf8;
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

bool parseFractionOrDouble(const QString &input, quint32 &outNum, quint32 &outDen) {
  QString s = input.trimmed();
  if (s.isEmpty())
    return false;
  s.remove(QRegularExpression(QStringLiteral(R"(^(?:[fF]/?))")));
  s.remove(QRegularExpression(QStringLiteral(R"(\s*(?:mm|s|sec)$)"), QRegularExpression::CaseInsensitiveOption));
  s = s.trimmed();

  const qsizetype slash = s.indexOf(QLatin1Char('/'));
  if (slash > 0) {
    bool ok1 = false, ok2 = false;
    const double n = s.left(slash).trimmed().toDouble(&ok1);
    const double d = s.mid(slash + 1).trimmed().toDouble(&ok2);
    if (ok1 && ok2 && n >= 0.0 && d > 0.0) {
      if (std::floor(n) == n && std::floor(d) == d && n <= 1e8 && d <= 1e8) {
        outNum = static_cast<quint32>(n);
        outDen = static_cast<quint32>(d);
      } else {
        const double ratio = n / d;
        outDen = 10000;
        outNum = static_cast<quint32>(qRound64(ratio * outDen));
      }
      const quint32 g = std::gcd(outNum, outDen);
      if (g > 1) {
        outNum /= g;
        outDen /= g;
      }
      return true;
    }
    return false;
  }

  bool ok = false;
  const double v = s.toDouble(&ok);
  if (!ok || !std::isfinite(v) || v < 0.0)
    return false;
  if (v == 0.0) {
    outNum = 0;
    outDen = 1;
    return true;
  }
  // Keep precision for small shutter speeds like 0.004 -> 1/250
  quint32 scale = 10000;
  if (v < 0.01)
    scale = 1000000;
  else if (v >= 1000.0)
    scale = 10;
  quint64 num = static_cast<quint64>(qRound64(v * scale));
  quint64 den = scale;
  while (num > 0xFFFFFFFFULL && den >= 10) {
    num /= 10;
    den /= 10;
  }
  outNum = static_cast<quint32>(std::min<quint64>(num, 0xFFFFFFFFULL));
  outDen = static_cast<quint32>(std::max<quint64>(1, den));
  const quint32 g = std::gcd(outNum, outDen);
  if (g > 1) {
    outNum /= g;
    outDen /= g;
  }
  return true;
}

bool parseGpsCoord(const QString &input, bool isLat, bool &outPositive, double &outAbsDeg) {
  QString s = input.trimmed().toUpper();
  if (s.isEmpty())
    return false;

  int sign = 1;
  if (s.startsWith(QLatin1Char('-'))) {
    sign = -1;
    s = s.mid(1).trimmed();
  } else if (s.startsWith(QLatin1Char('+'))) {
    s = s.mid(1).trimmed();
  }
  const QChar ref = s.isEmpty() ? QChar() : s.back();
  if (isLat && (ref == QLatin1Char('S') || ref == QLatin1Char('N'))) {
    if (ref == QLatin1Char('S'))
      sign = -1;
    s.chop(1);
    s = s.trimmed();
  } else if (!isLat && (ref == QLatin1Char('W') || ref == QLatin1Char('E'))) {
    if (ref == QLatin1Char('W'))
      sign = -1;
    s.chop(1);
    s = s.trimmed();
  }

  // Try DMS: e.g. 39° 54' 15.12"
  static const QRegularExpression dmsRe(QStringLiteral(R"(^(\d+(?:\.\d+)?)\D+(\d+(?:\.\d+)?)\D+(\d+(?:\.\d+)?)\D*$)"));
  const QRegularExpressionMatch dms = dmsRe.match(s);
  double val = 0.0;
  if (dms.hasMatch()) {
    val = dms.captured(1).toDouble() + dms.captured(2).toDouble() / 60.0 + dms.captured(3).toDouble() / 3600.0;
  } else {
    s.remove(QChar(0x00B0));
    bool ok = false;
    val = s.toDouble(&ok);
    if (!ok || !std::isfinite(val))
      return false;
  }

  const double maxDeg = isLat ? 90.0 : 180.0;
  if (val > maxDeg)
    val = maxDeg;
  if (val < 0.0) {
    sign = -sign;
    val = std::abs(val);
  }
  outPositive = (sign >= 0);
  outAbsDeg = val;
  return true;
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

QString tagNameFor(const QString &ifd, quint16 tag) {
  if (ifd == QLatin1String("GPS")) {
    switch (tag) {
    case 0x0000: return QStringLiteral("GPSVersionID");
    case 0x0001: return QStringLiteral("GPSLatitudeRef");
    case 0x0002: return QStringLiteral("GPSLatitude");
    case 0x0003: return QStringLiteral("GPSLongitudeRef");
    case 0x0004: return QStringLiteral("GPSLongitude");
    case 0x0005: return QStringLiteral("GPSAltitudeRef");
    case 0x0006: return QStringLiteral("GPSAltitude");
    case 0x0007: return QStringLiteral("GPSTimeStamp");
    case 0x001D: return QStringLiteral("GPSDateStamp");
    default: return QStringLiteral("GPS_0x%1").arg(tag, 4, 16, QLatin1Char('0')).toUpper();
    }
  }
  if (ifd == QLatin1String("Interop")) {
    switch (tag) {
    case 0x0001: return QStringLiteral("InteropIndex");
    case 0x0002: return QStringLiteral("InteropVersion");
    default: return QStringLiteral("Interop_0x%1").arg(tag, 4, 16, QLatin1Char('0')).toUpper();
    }
  }
  switch (tag) {
  case 0x0100: return QStringLiteral("ImageWidth");
  case 0x0101: return QStringLiteral("ImageLength");
  case 0x010E: return QStringLiteral("ImageDescription");
  case 0x010F: return QStringLiteral("Make");
  case 0x0110: return QStringLiteral("Model");
  case 0x0112: return QStringLiteral("Orientation");
  case 0x011A: return QStringLiteral("XResolution");
  case 0x011B: return QStringLiteral("YResolution");
  case 0x0128: return QStringLiteral("ResolutionUnit");
  case 0x0131: return QStringLiteral("Software");
  case 0x0132: return QStringLiteral("DateTime");
  case 0x013B: return QStringLiteral("Artist");
  case 0x013C: return QStringLiteral("HostComputer");
  case 0x0213: return QStringLiteral("YCbCrPositioning");
  case 0x8298: return QStringLiteral("Copyright");
  case 0x829A: return QStringLiteral("ExposureTime");
  case 0x829D: return QStringLiteral("FNumber");
  case 0x8769: return QStringLiteral("ExifIFDPointer");
  case 0x8822: return QStringLiteral("ExposureProgram");
  case 0x8825: return QStringLiteral("GPSInfoIFDPointer");
  case 0x8827: return QStringLiteral("ISOSpeedRatings");
  case 0x8830: return QStringLiteral("SensitivityType");
  case 0x8832: return QStringLiteral("RecommendedExposureIndex");
  case 0x9000: return QStringLiteral("ExifVersion");
  case 0x9003: return QStringLiteral("DateTimeOriginal");
  case 0x9004: return QStringLiteral("DateTimeDigitized");
  case 0x9010: return QStringLiteral("OffsetTime");
  case 0x9011: return QStringLiteral("OffsetTimeOriginal");
  case 0x9101: return QStringLiteral("ComponentsConfiguration");
  case 0x9201: return QStringLiteral("ShutterSpeedValue");
  case 0x9202: return QStringLiteral("ApertureValue");
  case 0x9204: return QStringLiteral("ExposureBiasValue");
  case 0x9205: return QStringLiteral("MaxApertureValue");
  case 0x9207: return QStringLiteral("MeteringMode");
  case 0x9208: return QStringLiteral("LightSource");
  case 0x9209: return QStringLiteral("Flash");
  case 0x920A: return QStringLiteral("FocalLength");
  case 0x927C: return QStringLiteral("MakerNote");
  case 0x9286: return QStringLiteral("UserComment");
  case 0x9C9B: return QStringLiteral("XPTitle");
  case 0x9C9C: return QStringLiteral("XPComment");
  case 0x9C9D: return QStringLiteral("XPAuthor");
  case 0x9C9E: return QStringLiteral("XPKeywords");
  case 0x9C9F: return QStringLiteral("XPSubject");
  case 0xA000: return QStringLiteral("FlashpixVersion");
  case 0xA001: return QStringLiteral("ColorSpace");
  case 0xA002: return QStringLiteral("PixelXDimension");
  case 0xA003: return QStringLiteral("PixelYDimension");
  case 0xA005: return QStringLiteral("InteropIFDPointer");
  case 0xA20E: return QStringLiteral("FocalPlaneXResolution");
  case 0xA20F: return QStringLiteral("FocalPlaneYResolution");
  case 0xA217: return QStringLiteral("SensingMethod");
  case 0xA402: return QStringLiteral("ExposureMode");
  case 0xA403: return QStringLiteral("WhiteBalance");
  case 0xA405: return QStringLiteral("FocalLengthIn35mmFilm");
  case 0xA406: return QStringLiteral("SceneCaptureType");
  case 0xA430: return QStringLiteral("CameraOwnerName");
  case 0xA431: return QStringLiteral("BodySerialNumber");
  case 0xA432: return QStringLiteral("LensSpecification");
  case 0xA433: return QStringLiteral("LensMake");
  case 0xA434: return QStringLiteral("LensModel");
  default: return QStringLiteral("Tag_0x%1").arg(tag, 4, 16, QLatin1Char('0')).toUpper();
  }
}

QString formatEntryValue(const QString &ifd, const ExifEntry &e) {
  if (e.tag == kTagUserComment)
    return decodeUserComment(e.data);
  if (e.tag >= kTagXpTitle && e.tag <= 0x9C9F)
    return decodeXpUnicode(e.data);

  if (e.type == kTypeAscii)
    return decodeAscii(e.data);

  if (e.type == kTypeShort || e.type == kTypeSShort) {
    if (e.count == 1 && e.data.size() >= 2) {
      const quint16 u = readU16LE(e.data, 0);
      if (e.tag == kTagOrientation) {
        switch (u) {
        case 1: return QStringLiteral("1 (Normal)");
        case 2: return QStringLiteral("2 (Flip H)");
        case 3: return QStringLiteral("3 (Rotate 180°)");
        case 4: return QStringLiteral("4 (Flip V)");
        case 5: return QStringLiteral("5 (CW 90° + Flip)");
        case 6: return QStringLiteral("6 (CW 90°)");
        case 7: return QStringLiteral("7 (CCW 90° + Flip)");
        case 8: return QStringLiteral("8 (CCW 90°)");
        default: break;
        }
      } else if (e.tag == 0x0128) { // ResolutionUnit
        if (u == 2) return QStringLiteral("2 (inch / DPI)");
        if (u == 3) return QStringLiteral("3 (cm)");
      } else if (e.tag == 0xA001) { // ColorSpace
        if (u == 1) return QStringLiteral("1 (sRGB)");
        if (u == 65535) return QStringLiteral("65535 (Uncalibrated)");
      }
    }
    QStringList parts;
    for (quint32 i = 0; i < qMin<quint32>(e.count, 8); ++i) {
      const qsizetype off = static_cast<qsizetype>(i) * 2;
      if (off + 2 <= e.data.size()) {
        const quint16 u = readU16LE(e.data, off);
        parts << (e.type == kTypeSShort ? QString::number(static_cast<qint16>(u)) : QString::number(u));
      }
    }
    return parts.join(QStringLiteral(", "));
  }

  if (e.type == kTypeLong || e.type == kTypeSLong || e.type == kTypeIfd) {
    QStringList parts;
    for (quint32 i = 0; i < qMin<quint32>(e.count, 8); ++i) {
      const qsizetype off = static_cast<qsizetype>(i) * 4;
      if (off + 4 <= e.data.size()) {
        const quint32 u = readU32LE(e.data, off);
        parts << (e.type == kTypeSLong ? QString::number(static_cast<qint32>(u)) : QString::number(u));
      }
    }
    return parts.join(QStringLiteral(", "));
  }

  if (e.type == kTypeRational || e.type == kTypeSRational) {
    if (ifd == QLatin1String("GPS") && (e.tag == kGpsLat || e.tag == kGpsLon) && e.count >= 3 && e.data.size() >= 24) {
      return trimDecimal(decodeGpsDms(e.data), 6) + QChar(0x00B0);
    }
    QStringList parts;
    for (quint32 i = 0; i < qMin<quint32>(e.count, 6); ++i) {
      const qsizetype off = static_cast<qsizetype>(i) * 8;
      if (off + 8 <= e.data.size()) {
        if (e.type == kTypeSRational) {
          const qint32 n = readI32LE(e.data, off);
          const qint32 d = readI32LE(e.data, off + 4);
          parts << (d == 0 ? QStringLiteral("0") : trimDecimal(static_cast<double>(n) / d, 4));
        } else {
          const quint32 n = readU32LE(e.data, off);
          const quint32 d = readU32LE(e.data, off + 4);
          parts << formatRationalDouble(n, d, e.tag == kTagExposureTime);
        }
      }
    }
    return parts.join(QStringLiteral(", "));
  }

  if (e.type == kTypeByte || e.type == kTypeSByte || e.type == kTypeUndefined) {
    if (e.tag == 0x9000 || e.tag == 0xA000) {
      return QString::fromLatin1(e.data.left(4));
    }
    if (e.tag == kTagMakerNote || e.data.size() > 32) {
      return QStringLiteral("(%1 bytes)").arg(e.data.size());
    }
    QStringList parts;
    for (qsizetype i = 0; i < e.data.size(); ++i)
      parts << QString::number(static_cast<quint8>(e.data.at(i)));
    return parts.join(QStringLiteral(", "));
  }

  return QStringLiteral("(%1 bytes)").arg(e.data.size());
}

QString typeNameFor(quint16 type) {
  switch (type) {
  case kTypeByte: return QStringLiteral("BYTE");
  case kTypeAscii: return QStringLiteral("ASCII");
  case kTypeShort: return QStringLiteral("SHORT");
  case kTypeLong: return QStringLiteral("LONG");
  case kTypeRational: return QStringLiteral("RATIONAL");
  case kTypeSByte: return QStringLiteral("SBYTE");
  case kTypeUndefined: return QStringLiteral("UNDEFINED");
  case kTypeSShort: return QStringLiteral("SSHORT");
  case kTypeSLong: return QStringLiteral("SLONG");
  case kTypeSRational: return QStringLiteral("SRATIONAL");
  case kTypeFloat: return QStringLiteral("FLOAT");
  case kTypeDouble: return QStringLiteral("DOUBLE");
  case kTypeIfd: return QStringLiteral("IFD");
  default: return QStringLiteral("TYPE_%1").arg(type);
  }
}

quint16 parseTypeName(const QString &name) {
  const QString u = name.trimmed().toUpper();
  if (u == QLatin1String("BYTE")) return kTypeByte;
  if (u == QLatin1String("ASCII") || u == QLatin1String("STRING") || u == QLatin1String("TEXT")) return kTypeAscii;
  if (u == QLatin1String("SHORT")) return kTypeShort;
  if (u == QLatin1String("LONG")) return kTypeLong;
  if (u == QLatin1String("RATIONAL")) return kTypeRational;
  if (u == QLatin1String("SBYTE")) return kTypeSByte;
  if (u == QLatin1String("UNDEFINED")) return kTypeUndefined;
  if (u == QLatin1String("SSHORT")) return kTypeSShort;
  if (u == QLatin1String("SLONG")) return kTypeSLong;
  if (u == QLatin1String("SRATIONAL")) return kTypeSRational;
  return 0;
}

QString formatEditableValue(const QString &ifd, const ExifEntry &e, bool &outEditable) {
  outEditable = false;
  if (e.tag == kTagMakerNote)
    return formatEntryValue(ifd, e);
  if (e.tag == kTagUserComment) {
    outEditable = true;
    return decodeUserComment(e.data);
  }
  if (e.tag >= kTagXpTitle && e.tag <= 0x9C9F) {
    outEditable = true;
    return decodeXpUnicode(e.data);
  }
  if (e.type == kTypeAscii) {
    outEditable = true;
    return decodeAscii(e.data);
  }
  if (e.type == kTypeShort || e.type == kTypeSShort) {
    if (e.count >= 1 && e.count <= 4) {
      outEditable = true;
      QStringList parts;
      for (quint32 i = 0; i < e.count; ++i) {
        const qsizetype off = static_cast<qsizetype>(i) * 2;
        if (off + 2 <= e.data.size()) {
          const quint16 u = readU16LE(e.data, off);
          parts << (e.type == kTypeSShort ? QString::number(static_cast<qint16>(u)) : QString::number(u));
        }
      }
      return parts.join(QStringLiteral(", "));
    }
    return formatEntryValue(ifd, e);
  }
  if (e.type == kTypeLong || e.type == kTypeSLong) {
    if (e.count >= 1 && e.count <= 4) {
      outEditable = true;
      QStringList parts;
      for (quint32 i = 0; i < e.count; ++i) {
        const qsizetype off = static_cast<qsizetype>(i) * 4;
        if (off + 4 <= e.data.size()) {
          const quint32 u = readU32LE(e.data, off);
          parts << (e.type == kTypeSLong ? QString::number(static_cast<qint32>(u)) : QString::number(u));
        }
      }
      return parts.join(QStringLiteral(", "));
    }
    return formatEntryValue(ifd, e);
  }
  if (e.type == kTypeRational || e.type == kTypeSRational) {
    if (ifd == QLatin1String("GPS") && (e.tag == kGpsLat || e.tag == kGpsLon))
      return formatEntryValue(ifd, e);
    if (e.count == 1 && e.data.size() >= 8) {
      outEditable = true;
      if (e.type == kTypeSRational) {
        const qint32 n = readI32LE(e.data, 0);
        const qint32 d = readI32LE(e.data, 4);
        return d == 0 ? QStringLiteral("0") : trimDecimal(static_cast<double>(n) / d, 4);
      }
      return formatRationalDouble(readU32LE(e.data, 0), readU32LE(e.data, 4), e.tag == kTagExposureTime);
    }
    return formatEntryValue(ifd, e);
  }
  if (e.type == kTypeByte || e.type == kTypeSByte) {
    if (e.count >= 1 && e.count <= 8) {
      outEditable = true;
      QStringList parts;
      for (qsizetype i = 0; i < e.data.size(); ++i)
        parts << (e.type == kTypeSByte ? QString::number(static_cast<qint8>(e.data.at(i)))
                                       : QString::number(static_cast<quint8>(e.data.at(i))));
      return parts.join(QStringLiteral(", "));
    }
    return formatEntryValue(ifd, e);
  }
  if (e.type == kTypeUndefined && e.data.size() > 0 && e.data.size() <= 32) {
    bool printable = true;
    for (char c : e.data) {
      const unsigned char uc = static_cast<unsigned char>(c);
      if (uc < 0x20 || uc > 0x7E) {
        printable = false;
        break;
      }
    }
    if (printable) {
      outEditable = true;
      return QString::fromLatin1(e.data);
    }
  }
  return formatEntryValue(ifd, e);
}

bool parseTagIdFromText(const QString &ifd, const QString &text, quint16 &outTag) {
  QString s = text.trimmed();
  if (s.isEmpty())
    return false;
  if (s.startsWith(QLatin1String("0x"), Qt::CaseInsensitive)) {
    bool ok = false;
    const uint v = s.mid(2).toUInt(&ok, 16);
    if (ok && v <= 0xFFFFu) {
      outTag = static_cast<quint16>(v);
      return true;
    }
    return false;
  }
  // Exact 4-hex-digit notation (e.g. "013C" or "A434")
  if (s.size() == 4) {
    bool ok = false;
    const uint v = s.toUInt(&ok, 16);
    if (ok && v <= 0xFFFFu) {
      outTag = static_cast<quint16>(v);
      return true;
    }
  }
  // Known tag names (case-insensitive)
  static const QList<QPair<const char *, quint16>> kGpsNames = {
      {"GPSVersionID", 0x0000},     {"GPSLatitudeRef", 0x0001}, {"GPSLatitude", 0x0002},
      {"GPSLongitudeRef", 0x0003},  {"GPSLongitude", 0x0004},   {"GPSAltitudeRef", 0x0005},
      {"GPSAltitude", 0x0006},      {"GPSTimeStamp", 0x0007},   {"GPSDateStamp", 0x001D},
  };
  static const QList<QPair<const char *, quint16>> kInteropNames = {
      {"InteropIndex", 0x0001},
      {"InteropVersion", 0x0002},
  };
  static const QList<QPair<const char *, quint16>> kMainNames = {
      {"ImageDescription", 0x010E},     {"Make", 0x010F},
      {"Model", 0x0110},                {"Orientation", 0x0112},
      {"XResolution", 0x011A},          {"YResolution", 0x011B},
      {"ResolutionUnit", 0x0128},       {"Software", 0x0131},
      {"DateTime", 0x0132},             {"Artist", 0x013B},
      {"HostComputer", 0x013C},         {"YCbCrPositioning", 0x0213},
      {"Copyright", 0x8298},            {"ExposureTime", 0x829A},
      {"FNumber", 0x829D},              {"ExposureProgram", 0x8822},
      {"ISOSpeedRatings", 0x8827},      {"SensitivityType", 0x8830},
      {"RecommendedExposureIndex", 0x8832}, {"ExifVersion", 0x9000},
      {"DateTimeOriginal", 0x9003},     {"DateTimeDigitized", 0x9004},
      {"OffsetTime", 0x9010},           {"OffsetTimeOriginal", 0x9011},
      {"OffsetTimeDigitized", 0x9012},  {"ShutterSpeedValue", 0x9201},
      {"ApertureValue", 0x9202},        {"ExposureBiasValue", 0x9204},
      {"MaxApertureValue", 0x9205},     {"MeteringMode", 0x9207},
      {"LightSource", 0x9208},          {"Flash", 0x9209},
      {"FocalLength", 0x920A},          {"UserComment", 0x9286},
      {"XPTitle", 0x9C9B},              {"XPComment", 0x9C9C},
      {"XPAuthor", 0x9C9D},             {"XPKeywords", 0x9C9E},
      {"XPSubject", 0x9C9F},            {"FlashpixVersion", 0xA000},
      {"ColorSpace", 0xA001},           {"PixelXDimension", 0xA002},
      {"PixelYDimension", 0xA003},      {"ExposureMode", 0xA402},
      {"WhiteBalance", 0xA403},         {"FocalLengthIn35mmFilm", 0xA405},
      {"SceneCaptureType", 0xA406},     {"CameraOwnerName", 0xA430},
      {"BodySerialNumber", 0xA431},     {"LensMake", 0xA433},
      {"LensModel", 0xA434},
  };
  const auto &table = (ifd == QLatin1String("GPS"))       ? kGpsNames
                      : (ifd == QLatin1String("Interop")) ? kInteropNames
                                                          : kMainNames;
  for (const auto &kv : table) {
    if (s.compare(QLatin1String(kv.first), Qt::CaseInsensitive) == 0) {
      outTag = kv.second;
      return true;
    }
  }
  return false;
}

bool buildRawExifEntry(quint16 tag, quint16 typeId, const QString &valueStr, ExifEntry &outEntry) {
  if (tag == kTagUserComment) {
    outEntry = makeUserCommentEntry(valueStr);
    return true;
  }
  if (tag >= kTagXpTitle && tag <= 0x9C9F) {
    QStringEncoder enc(QStringEncoder::Utf16LE);
    QByteArray data = enc.encode(valueStr);
    data.append('\0');
    data.append('\0');
    outEntry.tag = tag;
    outEntry.type = kTypeByte;
    outEntry.count = static_cast<quint32>(data.size());
    outEntry.data = data;
    return true;
  }
  if (typeId == 0)
    typeId = kTypeAscii;

  if (typeId == kTypeAscii) {
    outEntry = makeAsciiEntry(tag, valueStr);
    return true;
  }
  if (typeId == kTypeUndefined) {
    QByteArray raw = valueStr.toUtf8();
    outEntry.tag = tag;
    outEntry.type = kTypeUndefined;
    outEntry.count = static_cast<quint32>(raw.size());
    outEntry.data = raw;
    return true;
  }
  if (typeId == kTypeShort || typeId == kTypeSShort) {
    const QStringList parts = valueStr.split(QRegularExpression(QStringLiteral(R"([,\s]+)")), Qt::SkipEmptyParts);
    if (parts.isEmpty())
      return false;
    QByteArray data;
    for (const QString &p : parts) {
      bool ok = false;
      const int v = p.toInt(&ok);
      if (!ok)
        return false;
      const quint16 clamped = (typeId == kTypeSShort)
                                  ? static_cast<quint16>(static_cast<qint16>(qBound(-32768, v, 32767)))
                                  : static_cast<quint16>(qBound(0, v, 65535));
      appendU16LE(data, clamped);
    }
    outEntry.tag = tag;
    outEntry.type = typeId;
    outEntry.count = static_cast<quint32>(parts.size());
    outEntry.data = data;
    return true;
  }
  if (typeId == kTypeLong || typeId == kTypeSLong) {
    const QStringList parts = valueStr.split(QRegularExpression(QStringLiteral(R"([,\s]+)")), Qt::SkipEmptyParts);
    if (parts.isEmpty())
      return false;
    QByteArray data;
    for (const QString &p : parts) {
      bool ok = false;
      if (typeId == kTypeSLong) {
        const qint32 v = p.toInt(&ok);
        if (!ok)
          return false;
        appendU32LE(data, static_cast<quint32>(v));
      } else {
        const quint32 v = p.toUInt(&ok);
        if (!ok)
          return false;
        appendU32LE(data, v);
      }
    }
    outEntry.tag = tag;
    outEntry.type = typeId;
    outEntry.count = static_cast<quint32>(parts.size());
    outEntry.data = data;
    return true;
  }
  if (typeId == kTypeByte || typeId == kTypeSByte) {
    const QStringList parts = valueStr.split(QRegularExpression(QStringLiteral(R"([,\s]+)")), Qt::SkipEmptyParts);
    if (parts.isEmpty())
      return false;
    QByteArray data;
    for (const QString &p : parts) {
      bool ok = false;
      const int v = p.toInt(&ok);
      if (!ok)
        return false;
      data.append(static_cast<char>(typeId == kTypeSByte ? qBound(-128, v, 127) : qBound(0, v, 255)));
    }
    outEntry.tag = tag;
    outEntry.type = typeId;
    outEntry.count = static_cast<quint32>(data.size());
    outEntry.data = data;
    return true;
  }
  if (typeId == kTypeRational) {
    quint32 num = 0, den = 1;
    if (!parseFractionOrDouble(valueStr, num, den))
      return false;
    outEntry = makeRationalEntry(tag, num, den);
    return true;
  }
  if (typeId == kTypeSRational) {
    QString s = valueStr.trimmed();
    bool neg = false;
    if (s.startsWith(QLatin1Char('-'))) {
      neg = true;
      s = s.mid(1).trimmed();
    } else if (s.startsWith(QLatin1Char('+'))) {
      s = s.mid(1).trimmed();
    }
    quint32 num = 0, den = 1;
    if (!parseFractionOrDouble(s, num, den))
      return false;
    qint32 sNum = static_cast<qint32>(std::min<quint32>(num, 0x7FFFFFFFu));
    if (neg)
      sNum = -sNum;
    qint32 sDen = static_cast<qint32>(std::max<quint32>(1, std::min<quint32>(den, 0x7FFFFFFFu)));
    outEntry.tag = tag;
    outEntry.type = kTypeSRational;
    outEntry.count = 1;
    appendU32LE(outEntry.data, static_cast<quint32>(sNum));
    appendU32LE(outEntry.data, static_cast<quint32>(sDen));
    return true;
  }
  return false;
}

// Write one IFD block sequentially into `out`, returning the start offset of
// its directory header and patching internal pointers if provided.
struct IfdWriteResult {
  quint32 offset = 0;
  qsizetype nextIfdFieldOffset = -1;
};

IfdWriteResult writeIfdSorted(QByteArray &out, QVector<ExifEntry> entries,
                              const QMap<quint16, qsizetype *> *pointerOffsetsOut = nullptr) {
  std::sort(entries.begin(), entries.end(), [](const ExifEntry &a, const ExifEntry &b) { return a.tag < b.tag; });
  // Align start on 2-byte boundary
  if (out.size() % 2 != 0)
    out.append('\0');

  IfdWriteResult res;
  res.offset = static_cast<quint32>(out.size());
  appendU16LE(out, static_cast<quint16>(entries.size()));

  const qsizetype dirStart = out.size();
  // Reserve 12 bytes per entry + 4 bytes for nextIfd
  out.append(QByteArray(entries.size() * 12 + 4, '\0'));
  res.nextIfdFieldOffset = dirStart + entries.size() * 12;

  for (int i = 0; i < entries.size(); ++i) {
    const ExifEntry &e = entries[i];
    const qsizetype recPos = dirStart + i * 12;
    const int unit = typeUnitSize(e.type);
    const quint32 expectedLen = static_cast<quint32>(unit) * e.count;
    QByteArray payload = e.data;
    if (static_cast<quint32>(payload.size()) < expectedLen)
      payload.append(QByteArray(expectedLen - payload.size(), '\0'));
    else if (static_cast<quint32>(payload.size()) > expectedLen && expectedLen > 0)
      payload.truncate(expectedLen);

    out[recPos + 0] = static_cast<char>(e.tag & 0xFF);
    out[recPos + 1] = static_cast<char>((e.tag >> 8) & 0xFF);
    out[recPos + 2] = static_cast<char>(e.type & 0xFF);
    out[recPos + 3] = static_cast<char>((e.type >> 8) & 0xFF);
    writeU32At(out, recPos + 4, e.count, false);

    if (pointerOffsetsOut && pointerOffsetsOut->contains(e.tag)) {
      *pointerOffsetsOut->value(e.tag) = recPos + 8;
    }

    if (payload.size() <= 4) {
      for (int k = 0; k < payload.size(); ++k)
        out[recPos + 8 + k] = payload.at(k);
    } else {
      if (out.size() % 2 != 0)
        out.append('\0');
      const quint32 valOff = static_cast<quint32>(out.size());
      writeU32At(out, recPos + 8, valOff, false);
      out.append(payload);
    }
  }
  return res;
}

QByteArray serializeInternal(ExifDocument doc, bool includeIfd1, bool includeMakerNote) {
  if (!includeIfd1) {
    doc.ifd1.clear();
    doc.thumbnailBytes.clear();
  }
  if (!includeMakerNote) {
    removeEntry(doc.exifIfd, kTagMakerNote);
  }

  // Strip stale pointer tags; we recompute exact pointers below.
  removeEntry(doc.ifd0, kTagExifIfdPointer);
  removeEntry(doc.ifd0, kTagGpsIfdPointer);
  removeEntry(doc.exifIfd, kTagInteropIfdPointer);

  if (doc.isEmpty())
    return {};

  if (!doc.interopIfd.isEmpty()) {
    setOrReplaceEntry(doc.exifIfd, makeLongEntry(kTagInteropIfdPointer, 0));
  }
  if (!doc.exifIfd.isEmpty()) {
    setOrReplaceEntry(doc.ifd0, makeLongEntry(kTagExifIfdPointer, 0));
  }
  if (!doc.gpsIfd.isEmpty()) {
    setOrReplaceEntry(doc.ifd0, makeLongEntry(kTagGpsIfdPointer, 0));
  }

  QByteArray out;
  out.append("II", 2);
  appendU16LE(out, 42);
  appendU32LE(out, 8);

  qsizetype exifPtrPos = -1;
  qsizetype gpsPtrPos = -1;
  QMap<quint16, qsizetype *> ifd0Ptrs;
  ifd0Ptrs.insert(kTagExifIfdPointer, &exifPtrPos);
  ifd0Ptrs.insert(kTagGpsIfdPointer, &gpsPtrPos);

  const IfdWriteResult ifd0Res = writeIfdSorted(out, doc.ifd0, &ifd0Ptrs);

  if (!doc.exifIfd.isEmpty()) {
    qsizetype interopPtrPos = -1;
    QMap<quint16, qsizetype *> exifPtrs;
    exifPtrs.insert(kTagInteropIfdPointer, &interopPtrPos);
    const IfdWriteResult exifRes = writeIfdSorted(out, doc.exifIfd, &exifPtrs);
    if (exifPtrPos >= 0)
      writeU32At(out, exifPtrPos, exifRes.offset, false);

    if (!doc.interopIfd.isEmpty()) {
      const IfdWriteResult interopRes = writeIfdSorted(out, doc.interopIfd);
      if (interopPtrPos >= 0)
        writeU32At(out, interopPtrPos, interopRes.offset, false);
    }
  }

  if (!doc.gpsIfd.isEmpty()) {
    const IfdWriteResult gpsRes = writeIfdSorted(out, doc.gpsIfd);
    if (gpsPtrPos >= 0)
      writeU32At(out, gpsPtrPos, gpsRes.offset, false);
  }

  if (!doc.ifd1.isEmpty()) {
    QVector<ExifEntry> ifd1 = doc.ifd1;
    qsizetype thumbPtrPos = -1;
    if (!doc.thumbnailBytes.isEmpty()) {
      setOrReplaceEntry(ifd1, makeLongEntry(kTagJpegInterchangeFormat, 0));
      setOrReplaceEntry(ifd1, makeLongEntry(kTagJpegInterchangeLen, static_cast<quint32>(doc.thumbnailBytes.size())));
    } else {
      removeEntry(ifd1, kTagJpegInterchangeFormat);
      removeEntry(ifd1, kTagJpegInterchangeLen);
    }
    QMap<quint16, qsizetype *> ifd1Ptrs;
    ifd1Ptrs.insert(kTagJpegInterchangeFormat, &thumbPtrPos);
    const IfdWriteResult ifd1Res = writeIfdSorted(out, ifd1, &ifd1Ptrs);
    writeU32At(out, ifd0Res.nextIfdFieldOffset, ifd1Res.offset, false);
    if (thumbPtrPos >= 0 && !doc.thumbnailBytes.isEmpty()) {
      if (out.size() % 2 != 0)
        out.append('\0');
      const quint32 thumbOff = static_cast<quint32>(out.size());
      writeU32At(out, thumbPtrPos, thumbOff, false);
      out.append(doc.thumbnailBytes);
    }
  }

  return out;
}

// --- Container extractors & injectors ---

bool looksLikeTiffHeader(const QByteArray &b, qsizetype off = 0) {
  if (off < 0 || off + 8 > b.size())
    return false;
  const auto *p = reinterpret_cast<const quint8 *>(b.constData() + off);
  const bool le = (p[0] == 'I' && p[1] == 'I' && p[2] == 0x2A && p[3] == 0x00);
  const bool be = (p[0] == 'M' && p[1] == 'M' && p[2] == 0x00 && p[3] == 0x2A);
  return le || be;
}

QByteArray unwrapExifOffsetBlock(const QByteArray &raw) {
  if (looksLikeTiffHeader(raw, 0))
    return raw;
  if (raw.size() >= 14 && raw.startsWith(QByteArray("Exif\0\0", 6)) && looksLikeTiffHeader(raw, 6))
    return raw.mid(6);
  if (raw.size() >= 12) {
    quint32 tiffOff = 0;
    readU32(raw, 0, true, tiffOff);
    const quint64 start = 4ULL + static_cast<quint64>(tiffOff);
    if (start + 8 <= static_cast<quint64>(raw.size()) && looksLikeTiffHeader(raw, static_cast<qsizetype>(start))) {
      return raw.mid(static_cast<qsizetype>(start));
    }
  }
  return {};
}

bool isEncoderGeneratedComment(const QByteArray &com) {
  const QByteArray trimmed = com.trimmed();
  return trimmed.startsWith("Lavc") || trimmed.startsWith("Lavf");
}

QByteArray zlibCompressBytes(const QByteArray &raw) {
  if (raw.isEmpty())
    return {};
  uLongf destLen = compressBound(static_cast<uLong>(raw.size()));
  QByteArray out(static_cast<qsizetype>(destLen), Qt::Uninitialized);
  const int rc = compress2(reinterpret_cast<Bytef *>(out.data()), &destLen,
                           reinterpret_cast<const Bytef *>(raw.constData()), static_cast<uLong>(raw.size()),
                           Z_DEFAULT_COMPRESSION);
  if (rc != Z_OK)
    return {};
  out.resize(static_cast<qsizetype>(destLen));
  return out;
}

QByteArray zlibDecompressBytes(const QByteArray &compressed, qsizetype maxOutBytes = 8 * 1024 * 1024) {
  if (compressed.isEmpty())
    return {};
  z_stream strm{};
  strm.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(compressed.constData()));
  strm.avail_in = static_cast<uInt>(compressed.size());
  if (inflateInit(&strm) != Z_OK)
    return {};
  QByteArray out;
  char chunk[16384];
  int rc = Z_OK;
  while (rc == Z_OK) {
    strm.next_out = reinterpret_cast<Bytef *>(chunk);
    strm.avail_out = sizeof(chunk);
    rc = inflate(&strm, Z_NO_FLUSH);
    const qsizetype got = static_cast<qsizetype>(sizeof(chunk) - strm.avail_out);
    if (got > 0) {
      if (out.size() + got > maxOutBytes) {
        inflateEnd(&strm);
        return {};
      }
      out.append(chunk, got);
    }
  }
  inflateEnd(&strm);
  return (rc == Z_STREAM_END) ? out : QByteArray();
}

QByteArray extractIptcIimFromApp13(const QByteArray &app13) {
  if (app13.isEmpty())
    return {};
  static const QByteArray kPsPrefix("Photoshop 3.0\0", 14);
  qsizetype off = 0;
  if (app13.startsWith(kPsPrefix)) {
    off = kPsPrefix.size();
  } else if (app13.startsWith("\x1C\x01") || app13.startsWith("\x1C\x02")) {
    return app13;
  } else if (!app13.startsWith("8BIM")) {
    return {};
  }

  while (off + 12 <= app13.size()) {
    if (app13.mid(off, 4) != "8BIM")
      break;
    const quint16 resId =
        (static_cast<quint16>(static_cast<quint8>(app13[off + 4])) << 8) | static_cast<quint8>(app13[off + 5]);
    const quint8 nameLen = static_cast<quint8>(app13[off + 6]);
    const qsizetype nameBytes = (static_cast<qsizetype>(1) + nameLen + 1) & ~qsizetype(1);
    const qsizetype sizeOff = off + 6 + nameBytes;
    if (sizeOff + 4 > app13.size())
      break;
    quint32 dataSize = 0;
    readU32(app13, sizeOff, true, dataSize);
    const qsizetype dataOff = sizeOff + 4;
    if (static_cast<quint64>(dataOff) + dataSize > static_cast<quint64>(app13.size()))
      break;
    if (resId == 0x0404 && dataSize > 0)
      return app13.mid(dataOff, static_cast<qsizetype>(dataSize));
    off = dataOff + static_cast<qsizetype>(dataSize) + (dataSize & 1u);
  }
  return {};
}

QByteArray wrapIptcIimToApp13(const QByteArray &iimBytes, bool includePhotoshopHeader) {
  if (iimBytes.isEmpty())
    return {};
  QByteArray out;
  out.reserve(iimBytes.size() + 32);
  if (includePhotoshopHeader)
    out.append("Photoshop 3.0\0", 14);
  out.append("8BIM", 4);
  out.append('\x04');
  out.append('\x04');
  out.append('\0');
  out.append('\0');
  appendU32BE(out, static_cast<quint32>(iimBytes.size()));
  out.append(iimBytes);
  if (iimBytes.size() % 2 != 0)
    out.append('\0');
  return out;
}

QByteArray decodePngRawIptcProfile(const QByteArray &textBody) {
  const QList<QByteArray> lines = textBody.split('\n');
  int idx = 0;
  while (idx < lines.size() && lines[idx].trimmed().isEmpty())
    ++idx;
  if (idx + 1 >= lines.size())
    return {};
  if (lines[idx].trimmed().toLower() != "iptc")
    return {};
  bool okLen = false;
  const int declaredLen = lines[idx + 1].trimmed().toInt(&okLen);
  if (!okLen || declaredLen <= 0 || declaredLen > 4 * 1024 * 1024)
    return {};
  QByteArray hex;
  hex.reserve(declaredLen * 2);
  for (int i = idx + 2; i < lines.size(); ++i) {
    for (char ch : lines[i]) {
      const unsigned char u = static_cast<unsigned char>(ch);
      if ((u >= '0' && u <= '9') || (u >= 'a' && u <= 'f') || (u >= 'A' && u <= 'F'))
        hex.append(ch);
    }
  }
  QByteArray bin = QByteArray::fromHex(hex);
  if (bin.size() > declaredLen)
    bin.truncate(declaredLen);
  return bin;
}

QByteArray encodePngRawIptcProfile(const QByteArray &bin) {
  const QByteArray hex = bin.toHex();
  QByteArray out;
  out.reserve(32 + hex.size() + hex.size() / 72);
  out.append("\niptc\n");
  out.append(QByteArray::number(bin.size()).rightJustified(8, ' '));
  out.append('\n');
  for (qsizetype i = 0; i < hex.size(); i += 72) {
    out.append(hex.constData() + i, qMin<qsizetype>(72, hex.size() - i));
    out.append('\n');
  }
  return out;
}

QByteArray extractJpegExif(const QByteArray &data) {
  if (data.size() < 4 || static_cast<quint8>(data[0]) != 0xFF || static_cast<quint8>(data[1]) != 0xD8)
    return {};
  qsizetype pos = 2;
  while (pos + 2 <= data.size()) {
    while (pos < data.size() && static_cast<quint8>(data[pos]) == 0xFF)
      ++pos;
    if (pos >= data.size())
      break;
    const quint8 marker = static_cast<quint8>(data[pos]);
    ++pos;
    if (marker == 0xD9 || marker == 0xDA) // EOI or SOS
      break;
    if (marker == 0x00 || marker == 0x01 || (marker >= 0xD0 && marker <= 0xD7))
      continue;
    if (pos + 2 > data.size())
      break;
    const quint16 segLen =
        (static_cast<quint16>(static_cast<quint8>(data[pos])) << 8) | static_cast<quint8>(data[pos + 1]);
    if (segLen < 2 || pos + segLen > data.size())
      break;
    if (marker == 0xE1 && segLen >= 8) {
      const QByteArray payload = data.mid(pos + 2, segLen - 2);
      if (payload.startsWith(QByteArray("Exif\0\0", 6))) {
        return payload.mid(6);
      }
    }
    pos += segLen;
  }
  return {};
}

bool injectJpegExif(const QByteArray &src, const QByteArray &tiffBytes, const AuxiliaryMetadata &aux,
                    bool stripAllMetadata, QByteArray &out, QString *outError) {
  if (src.size() < 4 || static_cast<quint8>(src[0]) != 0xFF || static_cast<quint8>(src[1]) != 0xD8) {
    if (outError)
      *outError = localizeText(QStringLiteral("无效的 JPEG 文件头"));
    return false;
  }

  QByteArray boundedTiff = tiffBytes;
  if (boundedTiff.size() > kJpegMaxExifTiffBytes) {
    ExifDocument tmpDoc;
    if (parseTiffExif(boundedTiff, tmpDoc, false)) {
      boundedTiff = serializeTiffExif(tmpDoc, kJpegMaxExifTiffBytes);
    }
    if (boundedTiff.size() > kJpegMaxExifTiffBytes) {
      if (outError)
        *outError = localizeText(QStringLiteral("EXIF 数据超过 JPEG APP1 64 KB 上限"));
      return false;
    }
  }

  out.clear();
  out.reserve(src.size() + boundedTiff.size() + aux.iccProfile.size() + aux.xmpPacket.size() + 64);
  out.append("\xFF\xD8", 2);

  QByteArray app0;
  QList<QByteArray> otherSegments;
  bool hasExistingIcc = false;
  bool hasExistingXmp = false;
  bool hasExistingIptc = false;
  qsizetype tailStart = src.size();

  static const QByteArray kXmpPrefix("http://ns.adobe.com/xap/1.0/\0", 29);
  static const QByteArray kIccPrefix("ICC_PROFILE\0", 12);

  qsizetype pos = 2;
  while (pos + 2 <= src.size()) {
    const qsizetype markerStart = pos;
    while (pos < src.size() && static_cast<quint8>(src[pos]) == 0xFF)
      ++pos;
    if (pos >= src.size()) {
      tailStart = markerStart;
      break;
    }
    const quint8 marker = static_cast<quint8>(src[pos]);
    ++pos;
    if (marker == 0xDA || marker == 0xD9) {
      tailStart = markerStart;
      break;
    }
    if (marker == 0x00 || marker == 0x01 || (marker >= 0xD0 && marker <= 0xD7)) {
      otherSegments.append(src.mid(markerStart, pos - markerStart));
      continue;
    }
    if (pos + 2 > src.size()) {
      tailStart = markerStart;
      break;
    }
    const quint16 segLen =
        (static_cast<quint16>(static_cast<quint8>(src[pos])) << 8) | static_cast<quint8>(src[pos + 1]);
    if (segLen < 2 || pos + segLen > src.size()) {
      tailStart = markerStart;
      break;
    }
    const qsizetype segEnd = pos + segLen;
    const QByteArray payload = src.mid(pos + 2, segLen - 2);
    if (marker == 0xE0 && app0.isEmpty()) {
      app0 = src.mid(markerStart, segEnd - markerStart);
    } else if (marker == 0xE1 && payload.startsWith(QByteArray("Exif\0\0", 6))) {
      // Replace existing EXIF APP1
    } else if (marker == 0xFE && isEncoderGeneratedComment(payload)) {
      // Always strip FFmpeg's auto-injected Lavc/Lavf COM segments
    } else if (stripAllMetadata && (marker == 0xE1 || marker == 0xED || marker == 0xFE)) {
      // Strip XMP / IPTC / COM when clearing all metadata
    } else {
      if (marker == 0xE2 && payload.startsWith(kIccPrefix))
        hasExistingIcc = true;
      else if (marker == 0xE1 && payload.startsWith(kXmpPrefix))
        hasExistingXmp = true;
      else if (marker == 0xED)
        hasExistingIptc = true;
      otherSegments.append(src.mid(markerStart, segEnd - markerStart));
    }
    pos = segEnd;
  }

  if (!app0.isEmpty())
    out.append(app0);

  auto appendJpegSegment = [&](quint8 markerByte, const QByteArray &payload) {
    if (payload.size() + 2 > 65535)
      return;
    const quint16 len = static_cast<quint16>(payload.size() + 2);
    out.append(static_cast<char>(0xFF));
    out.append(static_cast<char>(markerByte));
    out.append(static_cast<char>((len >> 8) & 0xFF));
    out.append(static_cast<char>(len & 0xFF));
    out.append(payload);
  };

  if (!stripAllMetadata && !boundedTiff.isEmpty()) {
    QByteArray exifSeg;
    exifSeg.reserve(6 + boundedTiff.size());
    exifSeg.append("Exif\0\0", 6);
    exifSeg.append(boundedTiff);
    appendJpegSegment(0xE1, exifSeg);
  }

  if (!stripAllMetadata) {
    if (!hasExistingXmp && !aux.xmpPacket.isEmpty() && kXmpPrefix.size() + aux.xmpPacket.size() <= 65533) {
      QByteArray xmpSeg = kXmpPrefix;
      xmpSeg.append(aux.xmpPacket);
      appendJpegSegment(0xE1, xmpSeg);
    }
    if (!hasExistingIcc && !aux.iccProfile.isEmpty()) {
      constexpr qsizetype kIccChunkMax = 65533 - 14; // 12 ("ICC_PROFILE\0") + 2 (seq/total)
      const qsizetype totalChunks = (aux.iccProfile.size() + kIccChunkMax - 1) / kIccChunkMax;
      if (totalChunks >= 1 && totalChunks <= 255) {
        for (qsizetype i = 0; i < totalChunks; ++i) {
          const QByteArray slice = aux.iccProfile.mid(i * kIccChunkMax, kIccChunkMax);
          QByteArray iccSeg;
          iccSeg.reserve(14 + slice.size());
          iccSeg.append(kIccPrefix);
          iccSeg.append(static_cast<char>(i + 1));
          iccSeg.append(static_cast<char>(totalChunks));
          iccSeg.append(slice);
          appendJpegSegment(0xE2, iccSeg);
        }
      }
    }
    const QByteArray app13 = !aux.iptcApp13.isEmpty() ? aux.iptcApp13 : wrapIptcIimToApp13(aux.tiffIptc, true);
    if (!hasExistingIptc && !app13.isEmpty() && app13.size() <= 65533) {
      appendJpegSegment(0xED, app13);
    }
    for (const QByteArray &c : aux.comments) {
      if (!c.isEmpty() && !isEncoderGeneratedComment(c) && c.size() <= 65533)
        appendJpegSegment(0xFE, c);
    }
  }

  for (const QByteArray &seg : otherSegments)
    out.append(seg);
  if (tailStart < src.size())
    out.append(src.constData() + tailStart, src.size() - tailStart);
  return true;
}

QByteArray extractPngExif(const QByteArray &data, ExifDocument *textFallbackDoc) {
  static const QByteArray kPngSig("\x89PNG\r\n\x1a\n", 8);
  if (data.size() < 8 || !data.startsWith(kPngSig))
    return {};

  QByteArray exifPayload;
  qsizetype pos = 8;
  while (pos + 12 <= data.size()) {
    quint32 len = 0;
    readU32(data, pos, true, len);
    const QByteArray type = data.mid(pos + 4, 4);
    const qsizetype dataStart = pos + 8;
    if (static_cast<quint64>(dataStart) + len + 4 > static_cast<quint64>(data.size()))
      break;
    const QByteArray chunkData = data.mid(dataStart, static_cast<qsizetype>(len));
    if (type == "eXIf" && exifPayload.isEmpty()) {
      exifPayload = unwrapExifOffsetBlock(chunkData);
    } else if (textFallbackDoc && (type == "tEXt" || type == "iTXt")) {
      const qsizetype nul = chunkData.indexOf('\0');
      if (nul > 0) {
        const QString key = QString::fromLatin1(chunkData.left(nul)).trimmed();
        QString val;
        if (type == "tEXt") {
          val = QString::fromLatin1(chunkData.mid(nul + 1)).trimmed();
        } else {
          // iTXt: key\0 compressionFlag(1) compressionMethod(1) langTag\0 transKey\0 text
          qsizetype p = nul + 3;
          if (p <= chunkData.size() && chunkData[nul + 1] == '\0') {
            const qsizetype lEnd = chunkData.indexOf('\0', p);
            if (lEnd >= p) {
              const qsizetype tEnd = chunkData.indexOf('\0', lEnd + 1);
              if (tEnd >= lEnd + 1)
                val = QString::fromUtf8(chunkData.mid(tEnd + 1)).trimmed();
            }
          }
        }
        if (!val.isEmpty()) {
          if (key.compare(QLatin1String("Author"), Qt::CaseInsensitive) == 0 ||
              key.compare(QLatin1String("Artist"), Qt::CaseInsensitive) == 0)
            setOrReplaceEntry(textFallbackDoc->ifd0, makeAsciiEntry(kTagArtist, val));
          else if (key.compare(QLatin1String("Copyright"), Qt::CaseInsensitive) == 0)
            setOrReplaceEntry(textFallbackDoc->ifd0, makeAsciiEntry(kTagCopyright, val));
          else if (key.compare(QLatin1String("Description"), Qt::CaseInsensitive) == 0)
            setOrReplaceEntry(textFallbackDoc->ifd0, makeAsciiEntry(kTagImageDescription, val));
          else if (key.compare(QLatin1String("Software"), Qt::CaseInsensitive) == 0)
            setOrReplaceEntry(textFallbackDoc->ifd0, makeAsciiEntry(kTagSoftware, val));
          else if (key.compare(QLatin1String("Creation Time"), Qt::CaseInsensitive) == 0)
            setOrReplaceEntry(textFallbackDoc->exifIfd, makeAsciiEntry(kTagDateTimeOriginal, val));
          else if (key.compare(QLatin1String("Comment"), Qt::CaseInsensitive) == 0)
            setOrReplaceEntry(textFallbackDoc->exifIfd, makeUserCommentEntry(val));
        }
      }
    }
    pos = dataStart + static_cast<qsizetype>(len) + 4;
    if (type == "IEND")
      break;
  }
  return exifPayload;
}

void appendPngChunk(QByteArray &out, const char type[4], const QByteArray &payload) {
  appendU32BE(out, static_cast<quint32>(payload.size()));
  out.append(type, 4);
  out.append(payload);
  uLong crc = crc32(0L, Z_NULL, 0);
  crc = crc32(crc, reinterpret_cast<const Bytef *>(type), 4);
  if (!payload.isEmpty())
    crc = crc32(crc, reinterpret_cast<const Bytef *>(payload.constData()), static_cast<uInt>(payload.size()));
  appendU32BE(out, static_cast<quint32>(crc));
}

bool injectPngExif(const QByteArray &src, const QByteArray &tiffBytes, const AuxiliaryMetadata &aux,
                   bool stripAllMetadata, QByteArray &out, QString *outError) {
  static const QByteArray kPngSig("\x89PNG\r\n\x1a\n", 8);
  if (src.size() < 8 || !src.startsWith(kPngSig)) {
    if (outError)
      *outError = localizeText(QStringLiteral("无效的 PNG 文件头"));
    return false;
  }

  // First pass: check whether output already contains iCCP / XMP iTXt / IPTC profile
  bool hasIccp = false;
  bool hasXmp = false;
  bool hasIptc = false;
  {
    qsizetype p = 8;
    while (p + 12 <= src.size()) {
      quint32 len = 0;
      readU32(src, p, true, len);
      const QByteArray type = src.mid(p + 4, 4);
      const qsizetype ds = p + 8;
      if (static_cast<quint64>(ds) + len + 4 > static_cast<quint64>(src.size()))
        break;
      if (type == "iCCP")
        hasIccp = true;
      else if (type == "iTXt" && src.mid(ds, qMin<qsizetype>(18, static_cast<qsizetype>(len)))
                                     .startsWith(QByteArray("XML:com.adobe.xmp\0", 18)))
        hasXmp = true;
      else if ((type == "zTXt" || type == "tEXt") && src.mid(ds, qMin<qsizetype>(22, static_cast<qsizetype>(len)))
                                                         .startsWith(QByteArray("Raw profile type iptc\0", 22)))
        hasIptc = true;
      p = ds + static_cast<qsizetype>(len) + 4;
      if (type == "IEND")
        break;
    }
  }

  out.clear();
  out.reserve(src.size() + tiffBytes.size() + aux.iccProfile.size() + aux.xmpPacket.size() + 64);
  out.append(kPngSig);

  bool insertedAfterIhdr = false;
  qsizetype pos = 8;
  while (pos + 12 <= src.size()) {
    quint32 len = 0;
    readU32(src, pos, true, len);
    const QByteArray type = src.mid(pos + 4, 4);
    const qsizetype dataStart = pos + 8;
    const qsizetype chunkEnd = dataStart + static_cast<qsizetype>(len) + 4;
    if (static_cast<quint64>(dataStart) + len + 4 > static_cast<quint64>(src.size())) {
      if (outError)
        *outError = localizeText(QStringLiteral("PNG 数据块损坏"));
      return false;
    }

    const bool isMetaText = (type == "tEXt" || type == "zTXt" || type == "iTXt" || type == "tIME");
    if (type == "eXIf" || (stripAllMetadata && isMetaText)) {
      // Drop old eXIf (and text chunks when stripping metadata)
    } else if (!stripAllMetadata && !hasIccp && !aux.iccProfile.isEmpty() && type == "sRGB") {
      // PNG spec forbids both iCCP and sRGB chunks together; drop default sRGB when injecting real ICC
    } else {
      out.append(src.constData() + pos, chunkEnd - pos);
      if (type == "IHDR" && !insertedAfterIhdr && !stripAllMetadata) {
        if (!hasIccp && !aux.iccProfile.isEmpty()) {
          const QByteArray zicc = zlibCompressBytes(aux.iccProfile);
          if (!zicc.isEmpty()) {
            QByteArray iccpPayload("ICC Profile\0\0", 13);
            iccpPayload.append(zicc);
            appendPngChunk(out, "iCCP", iccpPayload);
          }
        }
        if (!tiffBytes.isEmpty())
          appendPngChunk(out, "eXIf", tiffBytes);
        if (!hasXmp && !aux.xmpPacket.isEmpty()) {
          QByteArray itxt("XML:com.adobe.xmp\0\0\0\0\0", 22);
          itxt.append(aux.xmpPacket);
          appendPngChunk(out, "iTXt", itxt);
        }
        if (!hasIptc && (!aux.iptcApp13.isEmpty() || !aux.tiffIptc.isEmpty())) {
          QByteArray pngIptcBin;
          static const QByteArray kPsPrefix("Photoshop 3.0\0", 14);
          if (!aux.iptcApp13.isEmpty()) {
            if (aux.iptcApp13.startsWith(kPsPrefix))
              pngIptcBin = aux.iptcApp13.mid(kPsPrefix.size());
            else if (aux.iptcApp13.startsWith("8BIM"))
              pngIptcBin = aux.iptcApp13;
            else
              pngIptcBin = wrapIptcIimToApp13(extractIptcIimFromApp13(aux.iptcApp13), false);
          } else {
            pngIptcBin = wrapIptcIimToApp13(aux.tiffIptc, false);
          }
          if (!pngIptcBin.isEmpty()) {
            const QByteArray ziptc = zlibCompressBytes(encodePngRawIptcProfile(pngIptcBin));
            if (!ziptc.isEmpty()) {
              QByteArray iptcPayload("Raw profile type iptc\0\0", 23);
              iptcPayload.append(ziptc);
              appendPngChunk(out, "zTXt", iptcPayload);
            }
          }
        }
        insertedAfterIhdr = true;
      }
    }

    pos = chunkEnd;
    if (type == "IEND")
      break;
  }
  return true;
}

QByteArray extractWebpExif(const QByteArray &data) {
  if (data.size() < 12 || data.mid(0, 4) != "RIFF" || data.mid(8, 4) != "WEBP")
    return {};
  qsizetype pos = 12;
  while (pos + 8 <= data.size()) {
    const QByteArray fourcc = data.mid(pos, 4);
    const quint32 chunkSize = readU32LE(data, pos + 4);
    const qsizetype dataStart = pos + 8;
    if (static_cast<quint64>(dataStart) + chunkSize > static_cast<quint64>(data.size()))
      break;
    if (fourcc == "EXIF") {
      return unwrapExifOffsetBlock(data.mid(dataStart, static_cast<qsizetype>(chunkSize)));
    }
    pos = dataStart + static_cast<qsizetype>(chunkSize) + (chunkSize & 1u);
  }
  return {};
}

bool probeWebpCanvas(const QList<QPair<QByteArray, QByteArray>> &chunks, quint32 &outW, quint32 &outH, bool &outAlpha,
                     bool &outAnim) {
  outW = 0;
  outH = 0;
  outAlpha = false;
  outAnim = false;
  for (const auto &c : chunks) {
    if (c.first == "ALPH")
      outAlpha = true;
    else if (c.first == "ANIM")
      outAnim = true;
    else if (c.first == "VP8X" && c.second.size() >= 10) {
      const quint32 flags = readU32LE(c.second, 0);
      outAlpha = outAlpha || ((flags & 0x10u) != 0);
      outAnim = outAnim || ((flags & 0x02u) != 0);
      const auto *p = reinterpret_cast<const quint8 *>(c.second.constData());
      outW = 1u + (quint32(p[4]) | (quint32(p[5]) << 8) | (quint32(p[6]) << 16));
      outH = 1u + (quint32(p[7]) | (quint32(p[8]) << 8) | (quint32(p[9]) << 16));
    } else if (c.first == "VP8 " && c.second.size() >= 10 && outW == 0) {
      const auto *p = reinterpret_cast<const quint8 *>(c.second.constData());
      if (p[3] == 0x9D && p[4] == 0x01 && p[5] == 0x2A) {
        outW = (quint32(p[6]) | (quint32(p[7]) << 8)) & 0x3FFFu;
        outH = (quint32(p[8]) | (quint32(p[9]) << 8)) & 0x3FFFu;
      }
    } else if (c.first == "VP8L" && c.second.size() >= 5 && outW == 0) {
      const auto *p = reinterpret_cast<const quint8 *>(c.second.constData());
      if (p[0] == 0x2F) {
        const quint32 bits = quint32(p[1]) | (quint32(p[2]) << 8) | (quint32(p[3]) << 16) | (quint32(p[4]) << 24);
        outW = (bits & 0x3FFFu) + 1u;
        outH = ((bits >> 14) & 0x3FFFu) + 1u;
        outAlpha = outAlpha || (((bits >> 28) & 1u) != 0);
      }
    }
  }
  return outW > 0 && outH > 0;
}

bool injectWebpExif(const QByteArray &src, const QByteArray &tiffBytes, const AuxiliaryMetadata &aux,
                    bool stripAllMetadata, QByteArray &out, QString *outError) {
  if (src.size() < 12 || src.mid(0, 4) != "RIFF" || src.mid(8, 4) != "WEBP") {
    if (outError)
      *outError = localizeText(QStringLiteral("无效的 WebP 文件头"));
    return false;
  }

  QList<QPair<QByteArray, QByteArray>> chunks;
  bool hasIccp = false;
  bool hasXmp = false;
  qsizetype pos = 12;
  while (pos + 8 <= src.size()) {
    const QByteArray fourcc = src.mid(pos, 4);
    const quint32 chunkSize = readU32LE(src, pos + 4);
    const qsizetype dataStart = pos + 8;
    if (static_cast<quint64>(dataStart) + chunkSize > static_cast<quint64>(src.size())) {
      if (outError)
        *outError = localizeText(QStringLiteral("WebP RIFF 数据块损坏"));
      return false;
    }
    if (fourcc == "EXIF" || (stripAllMetadata && fourcc == "XMP ")) {
      // Drop existing EXIF (and XMP if stripping)
    } else {
      if (fourcc == "ICCP")
        hasIccp = true;
      else if (fourcc == "XMP ")
        hasXmp = true;
      chunks.append({fourcc, src.mid(dataStart, static_cast<qsizetype>(chunkSize))});
    }
    pos = dataStart + static_cast<qsizetype>(chunkSize) + (chunkSize & 1u);
  }

  const bool wantExif = !stripAllMetadata && !tiffBytes.isEmpty();
  const bool wantIccp = !stripAllMetadata && !hasIccp && !aux.iccProfile.isEmpty();
  const bool wantXmp = !stripAllMetadata && !hasXmp && !aux.xmpPacket.isEmpty();
  const bool needVp8x = wantExif || wantIccp || wantXmp;

  bool hasVp8x = false;
  for (auto &c : chunks) {
    if (c.first == "VP8X" && c.second.size() >= 10) {
      hasVp8x = true;
      quint32 flags = readU32LE(c.second, 0);
      if (wantExif)
        flags |= 0x08u;
      else
        flags &= ~0x08u;
      if (wantIccp || hasIccp)
        flags |= 0x20u;
      if (wantXmp || hasXmp)
        flags |= 0x04u;
      if (stripAllMetadata)
        flags &= ~0x04u; // XMP flag
      writeU32At(c.second, 0, flags, false);
      break;
    }
  }

  if (needVp8x && !hasVp8x) {
    quint32 w = 0, h = 0;
    bool hasAlpha = false, hasAnim = false;
    if (!probeWebpCanvas(chunks, w, h, hasAlpha, hasAnim)) {
      if (outError)
        *outError = localizeText(QStringLiteral("无法读取 WebP 画布尺寸"));
      return false;
    }
    quint32 flags = 0;
    if (wantExif)
      flags |= 0x08u;
    if (hasAlpha)
      flags |= 0x10u;
    if (hasAnim)
      flags |= 0x02u;
    if (wantIccp || hasIccp)
      flags |= 0x20u;
    if (wantXmp || hasXmp)
      flags |= 0x04u;
    QByteArray vp8x(10, '\0');
    writeU32At(vp8x, 0, flags, false);
    const quint32 wm1 = w - 1;
    const quint32 hm1 = h - 1;
    vp8x[4] = static_cast<char>(wm1 & 0xFF);
    vp8x[5] = static_cast<char>((wm1 >> 8) & 0xFF);
    vp8x[6] = static_cast<char>((wm1 >> 16) & 0xFF);
    vp8x[7] = static_cast<char>(hm1 & 0xFF);
    vp8x[8] = static_cast<char>((hm1 >> 8) & 0xFF);
    vp8x[9] = static_cast<char>((hm1 >> 16) & 0xFF);
    chunks.prepend({QByteArray("VP8X", 4), vp8x});
  }

  // Per WebP RIFF spec, ICCP immediately follows VP8X, while EXIF and XMP go at the end.
  if (wantIccp) {
    const qsizetype insertIdx = (!chunks.isEmpty() && chunks.first().first == "VP8X") ? 1 : 0;
    chunks.insert(insertIdx, {QByteArray("ICCP", 4), aux.iccProfile});
  }
  if (wantExif)
    chunks.append({QByteArray("EXIF", 4), tiffBytes});
  if (wantXmp)
    chunks.append({QByteArray("XMP ", 4), aux.xmpPacket});

  out.clear();
  out.append("RIFF\0\0\0\0WEBP", 12);
  for (const auto &c : chunks) {
    out.append(c.first);
    appendU32LE(out, static_cast<quint32>(c.second.size()));
    out.append(c.second);
    if (c.second.size() % 2 != 0)
      out.append('\0');
  }
  writeU32At(out, 4, static_cast<quint32>(out.size() - 8), false);
  return true;
}

QVector<quint32> readTiffUintArray(const ExifEntry &e) {
  QVector<quint32> vals;
  if (e.type == kTypeShort) {
    vals.reserve(static_cast<qsizetype>(e.count));
    for (quint32 i = 0; i < e.count; ++i) {
      const qsizetype off = static_cast<qsizetype>(i) * 2;
      if (off + 2 > e.data.size())
        break;
      vals.append(readU16LE(e.data, off));
    }
  } else if (e.type == kTypeLong || e.type == kTypeIfd) {
    vals.reserve(static_cast<qsizetype>(e.count));
    for (quint32 i = 0; i < e.count; ++i) {
      const qsizetype off = static_cast<qsizetype>(i) * 4;
      if (off + 4 > e.data.size())
        break;
      vals.append(readU32LE(e.data, off));
    }
  }
  return vals;
}

ExifEntry makeLongArrayEntry(quint16 tag, const QVector<quint32> &vals, quint16 type = kTypeLong) {
  ExifEntry e;
  e.tag = tag;
  e.type = type;
  e.count = static_cast<quint32>(vals.size());
  e.data.reserve(vals.size() * 4);
  for (quint32 v : vals)
    appendU32LE(e.data, v);
  return e;
}

bool injectTiffExif(const QByteArray &src, const QByteArray &tiffBytes, const AuxiliaryMetadata &aux,
                    bool stripAllMetadata, QByteArray &out, QString *outError) {
  if (src.size() < 8) {
    if (outError)
      *outError = localizeText(QStringLiteral("无效的 TIFF 文件头"));
    return false;
  }
  bool be = false;
  if (src[0] == 'I' && src[1] == 'I')
    be = false;
  else if (src[0] == 'M' && src[1] == 'M')
    be = true;
  else {
    if (outError)
      *outError = localizeText(QStringLiteral("无效的 TIFF 字节序标记"));
    return false;
  }
  quint16 magic = 0;
  quint32 firstIfdOff = 0;
  readU16(src, 2, be, magic);
  readU32(src, 4, be, firstIfdOff);
  if (magic != 42 || firstIfdOff == 0) {
    if (outError)
      *outError = localizeText(QStringLiteral("仅支持标准 32 位 TIFF 文件"));
    return false;
  }

  // Walk the full IFD chain of `src` so multi-page TIFFs and IFD1 thumbnails
  // are preserved while rebuilding a clean, compact file with zero stale bytes.
  struct RawTiffPage {
    QVector<ExifEntry> entries;
    bool isThumb = false;
  };
  QVector<RawTiffPage> srcPages;
  QSet<quint32> visited;
  quint32 curOff = firstIfdOff;
  while (curOff != 0 && srcPages.size() < 512) {
    QVector<ExifEntry> pageEntries;
    quint32 nextOff = 0;
    if (!parseIfdBlock(src, curOff, be, visited, pageEntries, nextOff))
      break;
    const bool hasStripsOrTiles =
        findEntry(pageEntries, kTagStripOffsets) != nullptr || findEntry(pageEntries, kTagTileOffsets) != nullptr;
    const bool hasJpegThumb = findEntry(pageEntries, kTagJpegInterchangeFormat) != nullptr;
    quint32 subfileType = 0;
    if (const ExifEntry *sf = findEntry(pageEntries, kTagNewSubfileType)) {
      const QVector<quint32> v = readTiffUintArray(*sf);
      if (!v.isEmpty())
        subfileType = v.first();
    }
    const bool isThumb = (srcPages.size() > 0) && (hasJpegThumb || ((subfileType & 1u) != 0 && !hasStripsOrTiles) ||
                                                   ((subfileType & 1u) != 0 && hasStripsOrTiles));
    srcPages.append({std::move(pageEntries), isThumb});
    curOff = nextOff;
  }
  if (srcPages.isEmpty()) {
    if (outError)
      *outError = localizeText(QStringLiteral("无法解析原 TIFF 目录"));
    return false;
  }

  // Build Page 0 merged IFD + sub-IFDs
  ExifDocument merged;
  for (const ExifEntry &e : srcPages[0].entries) {
    if (isImageLayoutTag(e.tag) || e.tag == kTagIccProfile || (!stripAllMetadata && e.tag == kTagSubIfds))
      merged.ifd0.append(e);
    else if (!stripAllMetadata && (e.tag == kTagXmp || e.tag == kTagIptcNaa))
      merged.ifd0.append(e);
  }

  if (!stripAllMetadata && !tiffBytes.isEmpty()) {
    ExifDocument newExif;
    if (parseTiffExif(tiffBytes, newExif, true)) {
      for (const ExifEntry &e : newExif.ifd0) {
        if (!isImageLayoutTag(e.tag) && e.tag != kTagSubIfds)
          setOrReplaceEntry(merged.ifd0, e);
      }
      merged.exifIfd = newExif.exifIfd;
      merged.gpsIfd = newExif.gpsIfd;
      merged.interopIfd = newExif.interopIfd;
    }
  }
  if (!stripAllMetadata) {
    if (!aux.iccProfile.isEmpty() && !findEntry(merged.ifd0, kTagIccProfile)) {
      ExifEntry e;
      e.tag = kTagIccProfile;
      e.type = kTypeUndefined;
      e.count = static_cast<quint32>(aux.iccProfile.size());
      e.data = aux.iccProfile;
      setOrReplaceEntry(merged.ifd0, e);
    }
    if (!aux.xmpPacket.isEmpty() && !findEntry(merged.ifd0, kTagXmp)) {
      ExifEntry e;
      e.tag = kTagXmp;
      e.type = kTypeByte;
      e.count = static_cast<quint32>(aux.xmpPacket.size());
      e.data = aux.xmpPacket;
      setOrReplaceEntry(merged.ifd0, e);
    }
    if (!aux.tiffIptc.isEmpty() || !aux.iptcApp13.isEmpty()) {
      const QByteArray iptcIim = !aux.tiffIptc.isEmpty() ? aux.tiffIptc : extractIptcIimFromApp13(aux.iptcApp13);
      if (!iptcIim.isEmpty() && !findEntry(merged.ifd0, kTagIptcNaa)) {
        ExifEntry e;
        e.tag = kTagIptcNaa;
        e.type = kTypeUndefined;
        e.count = static_cast<quint32>(iptcIim.size());
        e.data = iptcIim;
        setOrReplaceEntry(merged.ifd0, e);
      }
    }
  }

  // Helper to convert Little-Endian entry payload back to target byte order
  auto toTargetOrder = [be](const ExifEntry &e) -> QByteArray {
    if (!be || e.tag == kTagIptcNaa)
      return e.data;
    QByteArray d = e.data;
    const int unit = typeUnitSize(e.type);
    if (unit <= 1) {
      if (e.tag == kTagUserComment && d.size() >= 10 && d.startsWith("UNICODE\0")) {
        for (qsizetype i = 8; i + 1 < d.size(); i += 2)
          std::swap(d[i], d[i + 1]);
      }
      return d;
    }
    if (e.type == kTypeRational || e.type == kTypeSRational) {
      for (quint32 i = 0; i < e.count * 2; ++i) {
        const qsizetype off = static_cast<qsizetype>(i) * 4;
        if (off + 4 <= d.size()) {
          std::swap(d[off], d[off + 3]);
          std::swap(d[off + 1], d[off + 2]);
        }
      }
      return d;
    }
    for (quint32 i = 0; i < e.count; ++i) {
      const qsizetype off = static_cast<qsizetype>(i) * unit;
      if (off + unit > d.size())
        break;
      for (int k = 0; k < unit / 2; ++k)
        std::swap(d[off + k], d[off + unit - 1 - k]);
    }
    return d;
  };

  auto appendU16Order = [be](QByteArray &buf, quint16 v) {
    if (be) {
      buf.append(static_cast<char>((v >> 8) & 0xFF));
      buf.append(static_cast<char>(v & 0xFF));
    } else {
      appendU16LE(buf, v);
    }
  };

  auto writeIfdOrdered = [&](QByteArray &buf, QVector<ExifEntry> entries,
                             const QMap<quint16, qsizetype *> *ptrMap = nullptr,
                             qsizetype *nextIfdFieldOut = nullptr) -> quint32 {
    std::sort(entries.begin(), entries.end(), [](const ExifEntry &a, const ExifEntry &b) { return a.tag < b.tag; });
    if (buf.size() % 2 != 0)
      buf.append('\0');
    const quint32 startOff = static_cast<quint32>(buf.size());
    appendU16Order(buf, static_cast<quint16>(entries.size()));
    const qsizetype dirStart = buf.size();
    buf.append(QByteArray(entries.size() * 12 + 4, '\0'));
    if (nextIfdFieldOut)
      *nextIfdFieldOut = dirStart + entries.size() * 12;
    for (int i = 0; i < entries.size(); ++i) {
      const ExifEntry &e = entries[i];
      const qsizetype rec = dirStart + i * 12;
      const int unit = typeUnitSize(e.type);
      const quint32 expected = static_cast<quint32>(unit) * e.count;
      QByteArray payload = toTargetOrder(e);
      if (static_cast<quint32>(payload.size()) < expected)
        payload.append(QByteArray(expected - payload.size(), '\0'));
      else if (static_cast<quint32>(payload.size()) > expected && expected > 0)
        payload.truncate(expected);

      if (be) {
        buf[rec + 0] = static_cast<char>((e.tag >> 8) & 0xFF);
        buf[rec + 1] = static_cast<char>(e.tag & 0xFF);
        buf[rec + 2] = static_cast<char>((e.type >> 8) & 0xFF);
        buf[rec + 3] = static_cast<char>(e.type & 0xFF);
      } else {
        buf[rec + 0] = static_cast<char>(e.tag & 0xFF);
        buf[rec + 1] = static_cast<char>((e.tag >> 8) & 0xFF);
        buf[rec + 2] = static_cast<char>(e.type & 0xFF);
        buf[rec + 3] = static_cast<char>((e.type >> 8) & 0xFF);
      }
      writeU32At(buf, rec + 4, e.count, be);
      if (ptrMap && ptrMap->contains(e.tag))
        *ptrMap->value(e.tag) = rec + 8;

      if (payload.size() <= 4) {
        for (int k = 0; k < payload.size(); ++k)
          buf[rec + 8 + k] = payload.at(k);
      } else {
        if (buf.size() % 2 != 0)
          buf.append('\0');
        writeU32At(buf, rec + 8, static_cast<quint32>(buf.size()), be);
        buf.append(payload);
      }
    }
    return startOff;
  };

  // Copy pixel/thumbnail byte ranges referenced by an IFD into `out` and
  // rewrite its offset tags in place so zero bytes from `src` leak behind.
  auto relocateDataBlocks = [&](QVector<ExifEntry> &entries) -> bool {
    removeEntry(entries, kTagFreeOffsets);
    removeEntry(entries, kTagFreeByteCounts);

    auto relocatePairedArray = [&](quint16 offTag, quint16 cntTag) -> bool {
      const ExifEntry *offE = findEntry(entries, offTag);
      const ExifEntry *cntE = findEntry(entries, cntTag);
      if (!offE || !cntE)
        return true;
      const QVector<quint32> offs = readTiffUintArray(*offE);
      const QVector<quint32> cnts = readTiffUintArray(*cntE);
      if (offs.size() != cnts.size())
        return false;
      QVector<quint32> newOffs;
      newOffs.reserve(offs.size());
      for (qsizetype i = 0; i < offs.size(); ++i) {
        const quint64 sOff = offs[i];
        const quint64 sLen = cnts[i];
        if (sOff + sLen > static_cast<quint64>(src.size()))
          return false;
        if (out.size() % 2 != 0)
          out.append('\0');
        newOffs.append(static_cast<quint32>(out.size()));
        if (sLen > 0)
          out.append(src.constData() + static_cast<qsizetype>(sOff), static_cast<qsizetype>(sLen));
      }
      setOrReplaceEntry(entries, makeLongArrayEntry(offTag, newOffs, kTypeLong));
      return true;
    };

    if (!relocatePairedArray(kTagStripOffsets, kTagStripByteCounts))
      return false;
    if (!relocatePairedArray(kTagTileOffsets, kTagTileByteCounts))
      return false;
    if (!relocatePairedArray(kTagJpegInterchangeFormat, kTagJpegInterchangeLen))
      return false;
    return true;
  };

  // Recursively relocate & emit SubIFDs when preserved
  auto relocateSubIfds = [&](QVector<ExifEntry> &entries) {
    const ExifEntry *subE = findEntry(entries, kTagSubIfds);
    if (!subE)
      return;
    if (stripAllMetadata) {
      removeEntry(entries, kTagSubIfds);
      return;
    }
    const QVector<quint32> subOffs = readTiffUintArray(*subE);
    QVector<quint32> newSubOffs;
    QSet<quint32> subVisited = visited;
    for (quint32 so : subOffs) {
      QVector<ExifEntry> subEntries;
      quint32 dummyNext = 0;
      if (!parseIfdBlock(src, so, be, subVisited, subEntries, dummyNext))
        continue;
      removeEntry(subEntries, kTagSubIfds);
      removeEntry(subEntries, kTagExifIfdPointer);
      removeEntry(subEntries, kTagGpsIfdPointer);
      if (!relocateDataBlocks(subEntries))
        continue;
      newSubOffs.append(writeIfdOrdered(out, subEntries));
    }
    if (newSubOffs.isEmpty())
      removeEntry(entries, kTagSubIfds);
    else
      setOrReplaceEntry(entries, makeLongArrayEntry(kTagSubIfds, newSubOffs, kTypeLong));
  };

  // Fresh TIFF header in original byte order
  out.clear();
  out.reserve(src.size() + tiffBytes.size() + 256);
  if (be)
    out.append("MM\x00\x2A\x00\x00\x00\x00", 8);
  else
    out.append("II\x2A\x00\x00\x00\x00\x00", 8);

  // Page 0
  removeEntry(merged.ifd0, kTagExifIfdPointer);
  removeEntry(merged.ifd0, kTagGpsIfdPointer);
  removeEntry(merged.exifIfd, kTagInteropIfdPointer);
  if (!merged.interopIfd.isEmpty())
    setOrReplaceEntry(merged.exifIfd, makeLongEntry(kTagInteropIfdPointer, 0));
  if (!merged.exifIfd.isEmpty())
    setOrReplaceEntry(merged.ifd0, makeLongEntry(kTagExifIfdPointer, 0));
  if (!merged.gpsIfd.isEmpty())
    setOrReplaceEntry(merged.ifd0, makeLongEntry(kTagGpsIfdPointer, 0));

  if (!relocateDataBlocks(merged.ifd0)) {
    if (outError)
      *outError = localizeText(QStringLiteral("TIFF 图像数据偏移无效"));
    return false;
  }
  relocateSubIfds(merged.ifd0);

  qsizetype exifPtr = -1, gpsPtr = -1, prevNextIfdField = -1;
  QMap<quint16, qsizetype *> p0;
  p0.insert(kTagExifIfdPointer, &exifPtr);
  p0.insert(kTagGpsIfdPointer, &gpsPtr);
  const quint32 newIfd0Off = writeIfdOrdered(out, merged.ifd0, &p0, &prevNextIfdField);
  writeU32At(out, 4, newIfd0Off, be);

  if (!merged.exifIfd.isEmpty()) {
    qsizetype interopPtr = -1;
    QMap<quint16, qsizetype *> pe;
    pe.insert(kTagInteropIfdPointer, &interopPtr);
    const quint32 exifOff = writeIfdOrdered(out, merged.exifIfd, &pe);
    if (exifPtr >= 0)
      writeU32At(out, exifPtr, exifOff, be);
    if (!merged.interopIfd.isEmpty()) {
      const quint32 interopOff = writeIfdOrdered(out, merged.interopIfd);
      if (interopPtr >= 0)
        writeU32At(out, interopPtr, interopOff, be);
    }
  }
  if (!merged.gpsIfd.isEmpty()) {
    const quint32 gpsOff = writeIfdOrdered(out, merged.gpsIfd);
    if (gpsPtr >= 0)
      writeU32At(out, gpsPtr, gpsOff, be);
  }

  // Subsequent pages (multi-page TIFF pages & IFD1 thumbnails)
  for (qsizetype p = 1; p < srcPages.size(); ++p) {
    if (stripAllMetadata && srcPages[p].isThumb)
      continue;
    QVector<ExifEntry> pageEntries;
    if (stripAllMetadata) {
      for (const ExifEntry &e : srcPages[p].entries) {
        if (isImageLayoutTag(e.tag) || e.tag == kTagIccProfile)
          pageEntries.append(e);
      }
    } else {
      pageEntries = srcPages[p].entries;
      removeEntry(pageEntries, kTagExifIfdPointer);
      removeEntry(pageEntries, kTagGpsIfdPointer);
    }
    if (!relocateDataBlocks(pageEntries)) {
      if (outError)
        *outError = localizeText(QStringLiteral("TIFF 附加页数据偏移无效"));
      return false;
    }
    relocateSubIfds(pageEntries);
    qsizetype nextField = -1;
    const quint32 pageOff = writeIfdOrdered(out, pageEntries, nullptr, &nextField);
    if (prevNextIfdField >= 0)
      writeU32At(out, prevNextIfdField, pageOff, be);
    prevNextIfdField = nextField;
  }

  return true;
}

bool readU64BE(const QByteArray &b, qsizetype off, quint64 &out) {
  if (off < 0 || off + 8 > b.size())
    return false;
  quint32 hi = 0, lo = 0;
  readU32(b, off, true, hi);
  readU32(b, off + 4, true, lo);
  out = (static_cast<quint64>(hi) << 32) | static_cast<quint64>(lo);
  return true;
}

bool readVarUintBE(const QByteArray &b, qsizetype &pos, qsizetype end, int sizeBytes, quint64 &out) {
  if (sizeBytes == 0) {
    out = 0;
    return true;
  }
  if (sizeBytes < 0 || sizeBytes > 8 || pos < 0 || pos + sizeBytes > end)
    return false;
  quint64 v = 0;
  const auto *p = reinterpret_cast<const quint8 *>(b.constData() + pos);
  for (int i = 0; i < sizeBytes; ++i)
    v = (v << 8) | static_cast<quint64>(p[i]);
  pos += sizeBytes;
  out = v;
  return true;
}

struct IsoBox {
  QByteArray type;
  qsizetype start = 0;
  qsizetype headerSize = 0;
  qsizetype end = 0;
  qsizetype payloadStart() const { return start + headerSize; }
  qsizetype payloadSize() const { return end - payloadStart(); }
};

bool readIsoBox(const QByteArray &data, qsizetype pos, qsizetype limit, IsoBox &out) {
  if (pos < 0 || pos + 8 > limit)
    return false;
  quint32 size32 = 0;
  readU32(data, pos, true, size32);
  out.type = data.mid(pos + 4, 4);
  out.start = pos;
  quint64 boxSize = size32;
  qsizetype hdr = 8;
  if (size32 == 1) {
    if (!readU64BE(data, pos + 8, boxSize))
      return false;
    hdr = 16;
  } else if (size32 == 0) {
    boxSize = static_cast<quint64>(limit - pos);
  }
  if (out.type == "uuid")
    hdr += 16;
  if (boxSize < static_cast<quint64>(hdr))
    return false;
  if (static_cast<quint64>(pos) + boxSize > static_cast<quint64>(limit))
    return false;
  out.headerSize = hdr;
  out.end = pos + static_cast<qsizetype>(boxSize);
  return true;
}

bool isKnownMetaChildBox(const QByteArray &type) {
  return type == "hdlr" || type == "pitm" || type == "iinf" || type == "iloc" || type == "iref" || type == "iprp" ||
         type == "idat" || type == "dinf" || type == "grpl" || type == "free" || type == "skip";
}

QByteArray extractIsobmffMetaExif(const QByteArray &data, const IsoBox &meta) {
  if (meta.payloadSize() < 12)
    return {};

  // ISO/IEC 14496-12 defines `meta` as a FullBox (4-byte version+flags before
  // child boxes). Detect non-FullBox QuickTime-style `meta` defensively.
  qsizetype childPos = meta.payloadStart();
  IsoBox probe;
  if (childPos + 4 <= meta.end && readIsoBox(data, childPos + 4, meta.end, probe) && isKnownMetaChildBox(probe.type)) {
    childPos += 4;
  } else if (!(readIsoBox(data, childPos, meta.end, probe) && isKnownMetaChildBox(probe.type))) {
    childPos += 4;
  }

  bool hasPitm = false, hasIinf = false, hasIref = false, hasIloc = false, hasIdat = false;
  IsoBox pitmBox, iinfBox, irefBox, ilocBox, idatBox;
  while (childPos + 8 <= meta.end) {
    IsoBox child;
    if (!readIsoBox(data, childPos, meta.end, child) || child.end <= childPos)
      break;
    if (child.type == "pitm" && !hasPitm) {
      pitmBox = child;
      hasPitm = true;
    } else if (child.type == "iinf" && !hasIinf) {
      iinfBox = child;
      hasIinf = true;
    } else if (child.type == "iref" && !hasIref) {
      irefBox = child;
      hasIref = true;
    } else if (child.type == "iloc" && !hasIloc) {
      ilocBox = child;
      hasIloc = true;
    } else if (child.type == "idat" && !hasIdat) {
      idatBox = child;
      hasIdat = true;
    }
    childPos = child.end;
  }

  if (!hasIinf || !hasIloc)
    return {};

  bool hasPrimary = false;
  quint32 primaryItemId = 0;
  if (hasPitm && pitmBox.payloadSize() >= 6) {
    const qsizetype p = pitmBox.payloadStart();
    const quint8 ver = static_cast<quint8>(data[p]);
    if (ver == 0) {
      quint16 id16 = 0;
      if (readU16(data, p + 4, true, id16)) {
        primaryItemId = id16;
        hasPrimary = true;
      }
    } else if (pitmBox.payloadSize() >= 8) {
      if (readU32(data, p + 4, true, primaryItemId))
        hasPrimary = true;
    }
  }

  QVector<quint32> exifItemIds;
  QSet<quint32> exifItemSet;
  if (iinfBox.payloadSize() >= 6) {
    qsizetype p = iinfBox.payloadStart();
    const quint8 ver = static_cast<quint8>(data[p]);
    p += 4;
    quint32 entryCount = 0;
    if (ver == 0) {
      quint16 c16 = 0;
      if (!readU16(data, p, true, c16))
        return {};
      entryCount = c16;
      p += 2;
    } else {
      if (!readU32(data, p, true, entryCount))
        return {};
      p += 4;
    }
    for (quint32 i = 0; i < entryCount && p + 8 <= iinfBox.end; ++i) {
      IsoBox infe;
      if (!readIsoBox(data, p, iinfBox.end, infe) || infe.end <= p)
        break;
      p = infe.end;
      if (infe.type != "infe" || infe.payloadSize() < 12)
        continue;
      const qsizetype ip = infe.payloadStart();
      const quint8 infeVer = static_cast<quint8>(data[ip]);
      if (infeVer == 2 && ip + 12 <= infe.end) {
        quint16 id16 = 0;
        readU16(data, ip + 4, true, id16);
        if (data.mid(ip + 8, 4) == "Exif" && !exifItemSet.contains(id16)) {
          exifItemIds.append(id16);
          exifItemSet.insert(id16);
        }
      } else if (infeVer == 3 && ip + 14 <= infe.end) {
        quint32 id32 = 0;
        readU32(data, ip + 4, true, id32);
        if (data.mid(ip + 10, 4) == "Exif" && !exifItemSet.contains(id32)) {
          exifItemIds.append(id32);
          exifItemSet.insert(id32);
        }
      }
    }
  }

  if (exifItemIds.isEmpty())
    return {};

  // Prioritize the Exif item that explicitly describes (`cdsc`) the primary image.
  if (hasIref && hasPrimary && exifItemIds.size() > 1 && irefBox.payloadSize() >= 4) {
    qsizetype p = irefBox.payloadStart();
    const quint8 ver = static_cast<quint8>(data[p]);
    p += 4;
    QSet<quint32> primaryExifIds;
    while (p + 8 <= irefBox.end) {
      IsoBox refBox;
      if (!readIsoBox(data, p, irefBox.end, refBox) || refBox.end <= p)
        break;
      p = refBox.end;
      if (refBox.type != "cdsc")
        continue;
      qsizetype rp = refBox.payloadStart();
      quint32 fromId = 0;
      if (ver == 0) {
        quint16 id16 = 0;
        if (!readU16(data, rp, true, id16))
          continue;
        fromId = id16;
        rp += 2;
      } else {
        if (!readU32(data, rp, true, fromId))
          continue;
        rp += 4;
      }
      quint16 refCount = 0;
      if (!readU16(data, rp, true, refCount))
        continue;
      rp += 2;
      for (quint16 k = 0; k < refCount; ++k) {
        quint32 toId = 0;
        if (ver == 0) {
          quint16 id16 = 0;
          if (!readU16(data, rp, true, id16))
            break;
          toId = id16;
          rp += 2;
        } else {
          if (!readU32(data, rp, true, toId))
            break;
          rp += 4;
        }
        if (toId == primaryItemId && exifItemSet.contains(fromId))
          primaryExifIds.insert(fromId);
      }
    }
    if (!primaryExifIds.isEmpty()) {
      QVector<quint32> ordered;
      ordered.reserve(exifItemIds.size());
      for (quint32 id : exifItemIds) {
        if (primaryExifIds.contains(id))
          ordered.append(id);
      }
      for (quint32 id : exifItemIds) {
        if (!primaryExifIds.contains(id))
          ordered.append(id);
      }
      exifItemIds = std::move(ordered);
    }
  }

  if (ilocBox.payloadSize() < 8)
    return {};
  qsizetype p = ilocBox.payloadStart();
  const quint8 ver = static_cast<quint8>(data[p]);
  p += 4;
  const quint8 b0 = static_cast<quint8>(data[p++]);
  const quint8 b1 = static_cast<quint8>(data[p++]);
  const int offsetSize = (b0 >> 4) & 0x0F;
  const int lengthSize = b0 & 0x0F;
  const int baseOffsetSize = (b1 >> 4) & 0x0F;
  const int indexSize = (ver == 1 || ver == 2) ? (b1 & 0x0F) : 0;
  auto validFieldSize = [](int s) { return s == 0 || s == 4 || s == 8; };
  if (!validFieldSize(offsetSize) || !validFieldSize(lengthSize) || !validFieldSize(baseOffsetSize) ||
      !validFieldSize(indexSize))
    return {};

  quint32 itemCount = 0;
  if (ver < 2) {
    quint16 c16 = 0;
    if (!readU16(data, p, true, c16))
      return {};
    itemCount = c16;
    p += 2;
  } else if (ver == 2) {
    if (!readU32(data, p, true, itemCount))
      return {};
    p += 4;
  } else {
    return {};
  }

  QMap<quint32, QByteArray> payloads;
  for (quint32 i = 0; i < itemCount && p < ilocBox.end; ++i) {
    quint32 itemId = 0;
    if (ver < 2) {
      quint16 id16 = 0;
      if (!readU16(data, p, true, id16))
        break;
      itemId = id16;
      p += 2;
    } else {
      if (!readU32(data, p, true, itemId))
        break;
      p += 4;
    }

    quint16 constructionMethod = 0;
    if (ver == 1 || ver == 2) {
      quint16 cmRaw = 0;
      if (!readU16(data, p, true, cmRaw))
        break;
      constructionMethod = cmRaw & 0x000Fu;
      p += 2;
    }

    quint16 dataRefIdx = 0;
    if (!readU16(data, p, true, dataRefIdx))
      break;
    p += 2;

    quint64 baseOffset = 0;
    if (!readVarUintBE(data, p, ilocBox.end, baseOffsetSize, baseOffset))
      break;

    quint16 extentCount = 0;
    if (!readU16(data, p, true, extentCount))
      break;
    p += 2;

    const bool want = exifItemSet.contains(itemId);
    QByteArray assembled;
    for (quint16 e = 0; e < extentCount; ++e) {
      quint64 extIndex = 0;
      if ((ver == 1 || ver == 2) && indexSize > 0) {
        if (!readVarUintBE(data, p, ilocBox.end, indexSize, extIndex))
          return {};
      }
      quint64 extOffset = 0, extLength = 0;
      if (!readVarUintBE(data, p, ilocBox.end, offsetSize, extOffset))
        return {};
      if (!readVarUintBE(data, p, ilocBox.end, lengthSize, extLength))
        return {};

      if (want && dataRefIdx == 0 && (constructionMethod == 0 || constructionMethod == 1)) {
        quint64 origin = 0;
        quint64 maxEnd = static_cast<quint64>(data.size());
        if (constructionMethod == 1) {
          if (!hasIdat)
            continue;
          origin = static_cast<quint64>(idatBox.payloadStart());
          maxEnd = static_cast<quint64>(idatBox.end);
        }
        if (baseOffset > maxEnd || extOffset > maxEnd || origin > maxEnd)
          continue;
        const quint64 absOff = origin + baseOffset + extOffset;
        if (absOff >= maxEnd)
          continue;
        if (extLength == 0 && lengthSize == 0)
          extLength = std::min<quint64>(maxEnd - absOff, 4ULL * 1024 * 1024);
        if (extLength <= maxEnd - absOff &&
            static_cast<quint64>(assembled.size()) + extLength <= 16ULL * 1024 * 1024) {
          assembled.append(data.constData() + static_cast<qsizetype>(absOff), static_cast<qsizetype>(extLength));
        }
      }
    }
    if (want && !assembled.isEmpty())
      payloads.insert(itemId, std::move(assembled));
  }

  for (quint32 id : exifItemIds) {
    if (!payloads.contains(id))
      continue;
    const QByteArray tiff = unwrapExifOffsetBlock(payloads.value(id));
    if (!tiff.isEmpty())
      return tiff;
  }
  return {};
}

QByteArray extractIsobmffExif(const QByteArray &data) {
  qsizetype pos = 0;
  const qsizetype limit = data.size();
  while (pos + 8 <= limit) {
    IsoBox box;
    if (!readIsoBox(data, pos, limit, box) || box.end <= pos)
      break;
    if (box.type == "meta") {
      const QByteArray tiff = extractIsobmffMetaExif(data, box);
      if (!tiff.isEmpty())
        return tiff;
    } else if (box.type == "Exif") {
      const QByteArray tiff = unwrapExifOffsetBlock(data.mid(box.payloadStart(), box.payloadSize()));
      if (!tiff.isEmpty())
        return tiff;
    }
    pos = box.end;
  }
  return {};
}

void populateFromFfprobe(const QString &filePath, ExifDocument &doc) {
  QProcess proc;
  const QStringList args{QStringLiteral("-v"), QStringLiteral("error"), QStringLiteral("-print_format"),
                         QStringLiteral("json"), QStringLiteral("-show_entries"),
                         QStringLiteral("format_tags:stream_tags:frame_tags"), filePath};
  if (!startProcess(proc, resolvedFFprobePath(), args, nullptr))
    return;
  if (!proc.waitForFinished(5000) || proc.exitCode() != 0)
    return;
  const QJsonDocument json = QJsonDocument::fromJson(proc.readAllStandardOutput());
  if (!json.isObject())
    return;

  QVariantMap flat;
  auto collectTags = [&](const QJsonObject &tagsObj) {
    for (auto it = tagsObj.begin(); it != tagsObj.end(); ++it) {
      const QString val = it.value().toVariant().toString().trimmed();
      if (!val.isEmpty())
        flat.insert(it.key(), val);
    }
  };
  const QJsonObject root = json.object();
  if (root.contains(QStringLiteral("format")))
    collectTags(root.value(QStringLiteral("format")).toObject().value(QStringLiteral("tags")).toObject());
  for (const QJsonValue &sv : root.value(QStringLiteral("streams")).toArray())
    collectTags(sv.toObject().value(QStringLiteral("tags")).toObject());
  for (const QJsonValue &fv : root.value(QStringLiteral("frames")).toArray())
    collectTags(fv.toObject().value(QStringLiteral("tags")).toObject());

  auto getTag = [&](const QStringList &keys) -> QString {
    for (const QString &k : keys) {
      if (flat.contains(k))
        return flat.value(k).toString().trimmed();
    }
    return {};
  };

  QVariantMap fields;
  const QString make = getTag({QStringLiteral("Make"), QStringLiteral("make")});
  const QString model = getTag({QStringLiteral("Model"), QStringLiteral("model")});
  const QString lens = getTag({QStringLiteral("ExifIFD/LensModel"), QStringLiteral("LensModel")});
  const QString dt = getTag(
      {QStringLiteral("ExifIFD/DateTimeOriginal"), QStringLiteral("DateTimeOriginal"), QStringLiteral("creation_time")});
  const QString artist = getTag({QStringLiteral("Artist"), QStringLiteral("artist")});
  const QString copy = getTag({QStringLiteral("Copyright"), QStringLiteral("copyright")});
  const QString desc = getTag({QStringLiteral("ImageDescription"), QStringLiteral("description")});
  const QString sw = getTag({QStringLiteral("Software"), QStringLiteral("encoder")});
  if (!make.isEmpty()) fields[QStringLiteral("make")] = make;
  if (!model.isEmpty()) fields[QStringLiteral("model")] = model;
  if (!lens.isEmpty()) fields[QStringLiteral("lensModel")] = lens;
  if (!dt.isEmpty()) fields[QStringLiteral("dateTimeOriginal")] = dt;
  if (!artist.isEmpty()) fields[QStringLiteral("artist")] = artist;
  if (!copy.isEmpty()) fields[QStringLiteral("copyright")] = copy;
  if (!desc.isEmpty()) fields[QStringLiteral("description")] = desc;
  if (!sw.isEmpty()) fields[QStringLiteral("software")] = sw;
  if (!fields.isEmpty())
    applyExifFieldEdits(doc, fields);
}

} // namespace

bool parseTiffExif(const QByteArray &tiffBytes, ExifDocument &outDoc, bool stripImageLayoutTags) {
  outDoc.clear();
  if (tiffBytes.size() < 8)
    return false;

  bool be = false;
  if (tiffBytes[0] == 'I' && tiffBytes[1] == 'I')
    be = false;
  else if (tiffBytes[0] == 'M' && tiffBytes[1] == 'M')
    be = true;
  else
    return false;

  quint16 magic = 0;
  quint32 ifd0Offset = 0;
  if (!readU16(tiffBytes, 2, be, magic) || magic != 42 || !readU32(tiffBytes, 4, be, ifd0Offset))
    return false;

  QSet<quint32> visited;
  quint32 ifd1Offset = 0;
  if (!parseIfdBlock(tiffBytes, ifd0Offset, be, visited, outDoc.ifd0, ifd1Offset))
    return false;

  if (const ExifEntry *exifPtr = findEntry(outDoc.ifd0, kTagExifIfdPointer)) {
    if (exifPtr->data.size() >= 4) {
      quint32 dummy = 0;
      parseIfdBlock(tiffBytes, readU32LE(exifPtr->data), be, visited, outDoc.exifIfd, dummy);
    }
  }
  if (const ExifEntry *gpsPtr = findEntry(outDoc.ifd0, kTagGpsIfdPointer)) {
    if (gpsPtr->data.size() >= 4) {
      quint32 dummy = 0;
      parseIfdBlock(tiffBytes, readU32LE(gpsPtr->data), be, visited, outDoc.gpsIfd, dummy);
    }
  }
  if (const ExifEntry *interopPtr = findEntry(outDoc.exifIfd, kTagInteropIfdPointer)) {
    if (interopPtr->data.size() >= 4) {
      quint32 dummy = 0;
      parseIfdBlock(tiffBytes, readU32LE(interopPtr->data), be, visited, outDoc.interopIfd, dummy);
    }
  }
  if (ifd1Offset > 0) {
    quint32 dummy = 0;
    QVector<ExifEntry> candIfd1;
    if (parseIfdBlock(tiffBytes, ifd1Offset, be, visited, candIfd1, dummy)) {
      const ExifEntry *thumbOff = findEntry(candIfd1, kTagJpegInterchangeFormat);
      const ExifEntry *thumbLen = findEntry(candIfd1, kTagJpegInterchangeLen);
      const bool hasThumb = thumbOff && thumbLen && thumbOff->data.size() >= 4 && thumbLen->data.size() >= 4;
      if (!stripImageLayoutTags || hasThumb) {
        outDoc.ifd1 = std::move(candIfd1);
        if (hasThumb) {
          const quint32 off = readU32LE(thumbOff->data);
          const quint32 len = readU32LE(thumbLen->data);
          if (len > 0 && len < 256 * 1024 &&
              static_cast<quint64>(off) + len <= static_cast<quint64>(tiffBytes.size())) {
            outDoc.thumbnailBytes = tiffBytes.mid(static_cast<qsizetype>(off), static_cast<qsizetype>(len));
          }
        }
      }
    }
  }

  if (stripImageLayoutTags) {
    outDoc.ifd0.erase(
        std::remove_if(outDoc.ifd0.begin(), outDoc.ifd0.end(),
                       [](const ExifEntry &e) { return isImageLayoutTag(e.tag); }),
        outDoc.ifd0.end());
  }
  return true;
}

QByteArray serializeTiffExif(const ExifDocument &doc, int maxBytes) {
  QByteArray res = serializeInternal(doc, true, true);
  if (maxBytes > 0 && res.size() > maxBytes)
    res = serializeInternal(doc, false, true);
  if (maxBytes > 0 && res.size() > maxBytes)
    res = serializeInternal(doc, false, false);
  return res;
}

bool readExifFromImageFile(const QString &filePath, QByteArray &outTiffBytes, ExifDocument &outDoc,
                           bool allowFfprobeFallback) {
  outTiffBytes.clear();
  outDoc.clear();
  if (filePath.isEmpty())
    return false;

  QFile file(filePath);
  if (!file.open(QIODevice::ReadOnly))
    return false;
  // Cap read at 128 MB so even huge files stay safe; for JPEG/PNG/WebP/TIFF
  // metadata is in headers anyway, or we skip files exceeding 128 MB here and
  // let FFprobe read headers.
  if (file.size() > 128LL * 1024 * 1024) {
    file.close();
    if (allowFfprobeFallback)
      populateFromFfprobe(filePath, outDoc);
    return !outDoc.isEmpty();
  }
  const QByteArray bytes = file.readAll();
  file.close();

  const QString ext = QFileInfo(filePath).suffix().toLower();
  static const QByteArray kPngSig("\x89PNG\r\n\x1a\n", 8);
  static const QByteArray kJxlBoxSig("\x00\x00\x00\x0CJXL \r\n\x87\n", 12);

  const bool isJpegMagic =
      bytes.size() >= 2 && static_cast<quint8>(bytes[0]) == 0xFF && static_cast<quint8>(bytes[1]) == 0xD8;
  const bool isPngMagic = bytes.size() >= 8 && bytes.startsWith(kPngSig);
  const bool isWebpMagic = bytes.size() >= 12 && bytes.mid(0, 4) == "RIFF" && bytes.mid(8, 4) == "WEBP";
  const bool isTiffMagic = looksLikeTiffHeader(bytes, 0);
  const bool isIsobmffMagic =
      (bytes.size() >= 12 && bytes.mid(4, 4) == "ftyp") || (bytes.size() >= 12 && bytes.startsWith(kJxlBoxSig));

  if (isJpegMagic) {
    outTiffBytes = extractJpegExif(bytes);
    if (!outTiffBytes.isEmpty())
      parseTiffExif(outTiffBytes, outDoc, false);
  } else if (isPngMagic) {
    outTiffBytes = extractPngExif(bytes, &outDoc);
    if (!outTiffBytes.isEmpty()) {
      ExifDocument parsed;
      if (parseTiffExif(outTiffBytes, parsed, true))
        outDoc = std::move(parsed);
    }
  } else if (isWebpMagic) {
    outTiffBytes = extractWebpExif(bytes);
    if (!outTiffBytes.isEmpty())
      parseTiffExif(outTiffBytes, outDoc, false);
  } else if (isIsobmffMagic) {
    outTiffBytes = extractIsobmffExif(bytes);
    if (!outTiffBytes.isEmpty())
      parseTiffExif(outTiffBytes, outDoc, false);
  } else if (isTiffMagic) {
    if (parseTiffExif(bytes, outDoc, true))
      outTiffBytes = serializeTiffExif(outDoc);
  } else if (ext == QLatin1String("jpg") || ext == QLatin1String("jpeg")) {
    outTiffBytes = extractJpegExif(bytes);
    if (!outTiffBytes.isEmpty())
      parseTiffExif(outTiffBytes, outDoc, false);
  } else if (ext == QLatin1String("png")) {
    outTiffBytes = extractPngExif(bytes, &outDoc);
    if (!outTiffBytes.isEmpty()) {
      ExifDocument parsed;
      if (parseTiffExif(outTiffBytes, parsed, true))
        outDoc = std::move(parsed);
    }
  } else if (ext == QLatin1String("webp")) {
    outTiffBytes = extractWebpExif(bytes);
    if (!outTiffBytes.isEmpty())
      parseTiffExif(outTiffBytes, outDoc, false);
  } else if (ext == QLatin1String("heic") || ext == QLatin1String("heif") || ext == QLatin1String("hif") ||
             ext == QLatin1String("avif") || ext == QLatin1String("avifs") || ext == QLatin1String("jxl")) {
    outTiffBytes = extractIsobmffExif(bytes);
    if (!outTiffBytes.isEmpty())
      parseTiffExif(outTiffBytes, outDoc, false);
  } else if (ext == QLatin1String("tif") || ext == QLatin1String("tiff")) {
    if (parseTiffExif(bytes, outDoc, true))
      outTiffBytes = serializeTiffExif(outDoc);
  }

  if (outDoc.isEmpty() && outTiffBytes.isEmpty() && allowFfprobeFallback) {
    populateFromFfprobe(filePath, outDoc);
    if (!outDoc.isEmpty())
      outTiffBytes = serializeTiffExif(outDoc);
  }
  return !outDoc.isEmpty() || !outTiffBytes.isEmpty();
}

int readExifOrientationFromFile(const QString &filePath) {
  QByteArray tiff;
  ExifDocument doc;
  if (!readExifFromImageFile(filePath, tiff, doc, false))
    return 0;
  if (const ExifEntry *e = findEntry(doc.ifd0, kTagOrientation)) {
    if (e->data.size() >= 2) {
      const int ori = static_cast<int>(readU16LE(e->data, 0));
      if (ori >= 1 && ori <= 8)
        return ori;
    }
  }
  return 0;
}

bool extractAuxiliaryMetadataFromFile(const QString &filePath, AuxiliaryMetadata &outAux) {
  outAux = AuxiliaryMetadata{};
  if (filePath.isEmpty())
    return false;
  QFile file(filePath);
  if (!file.open(QIODevice::ReadOnly) || file.size() > 128LL * 1024 * 1024)
    return false;
  const QByteArray bytes = file.readAll();
  file.close();

  static const QByteArray kPngSig("\x89PNG\r\n\x1a\n", 8);
  const bool isJpeg =
      bytes.size() >= 4 && static_cast<quint8>(bytes[0]) == 0xFF && static_cast<quint8>(bytes[1]) == 0xD8;
  const bool isPng = bytes.size() >= 8 && bytes.startsWith(kPngSig);
  const bool isWebp = bytes.size() >= 12 && bytes.mid(0, 4) == "RIFF" && bytes.mid(8, 4) == "WEBP";
  const bool isTiff = looksLikeTiffHeader(bytes, 0);

  if (isJpeg) {
    static const QByteArray kIccPrefix("ICC_PROFILE\0", 12);
    static const QByteArray kXmpPrefix("http://ns.adobe.com/xap/1.0/\0", 29);
    QMap<int, QByteArray> iccChunks;
    int iccTotal = 0;
    qsizetype pos = 2;
    while (pos + 2 <= bytes.size()) {
      while (pos < bytes.size() && static_cast<quint8>(bytes[pos]) == 0xFF)
        ++pos;
      if (pos >= bytes.size())
        break;
      const quint8 marker = static_cast<quint8>(bytes[pos]);
      ++pos;
      if (marker == 0xDA || marker == 0xD9)
        break;
      if (marker == 0x00 || marker == 0x01 || (marker >= 0xD0 && marker <= 0xD7))
        continue;
      if (pos + 2 > bytes.size())
        break;
      const quint16 segLen =
          (static_cast<quint16>(static_cast<quint8>(bytes[pos])) << 8) | static_cast<quint8>(bytes[pos + 1]);
      if (segLen < 2 || pos + segLen > bytes.size())
        break;
      const QByteArray payload = bytes.mid(pos + 2, segLen - 2);
      if (marker == 0xE2 && payload.size() > 14 && payload.startsWith(kIccPrefix)) {
        const int seq = static_cast<quint8>(payload[12]);
        const int tot = static_cast<quint8>(payload[13]);
        if (seq >= 1 && tot >= 1 && seq <= tot) {
          iccTotal = tot;
          iccChunks.insert(seq, payload.mid(14));
        }
      } else if (marker == 0xE1 && outAux.xmpPacket.isEmpty() && payload.startsWith(kXmpPrefix)) {
        outAux.xmpPacket = payload.mid(kXmpPrefix.size());
      } else if (marker == 0xED && outAux.iptcApp13.isEmpty()) {
        outAux.iptcApp13 = payload;
      } else if (marker == 0xFE && !payload.isEmpty() && !isEncoderGeneratedComment(payload)) {
        outAux.comments.append(payload);
      }
      pos += segLen;
    }
    if (iccTotal > 0 && iccChunks.size() == iccTotal) {
      for (int i = 1; i <= iccTotal; ++i)
        outAux.iccProfile.append(iccChunks.value(i));
    }
    if (outAux.tiffIptc.isEmpty() && !outAux.iptcApp13.isEmpty())
      outAux.tiffIptc = extractIptcIimFromApp13(outAux.iptcApp13);
  } else if (isPng) {
    qsizetype pos = 8;
    while (pos + 12 <= bytes.size()) {
      quint32 len = 0;
      readU32(bytes, pos, true, len);
      const QByteArray type = bytes.mid(pos + 4, 4);
      const qsizetype dataStart = pos + 8;
      if (static_cast<quint64>(dataStart) + len + 4 > static_cast<quint64>(bytes.size()))
        break;
      const QByteArray chunk = bytes.mid(dataStart, static_cast<qsizetype>(len));
      if (type == "iCCP" && outAux.iccProfile.isEmpty()) {
        const qsizetype nul = chunk.indexOf('\0');
        if (nul > 0 && nul + 2 < chunk.size() && chunk[nul + 1] == '\0') {
          outAux.iccProfile = zlibDecompressBytes(chunk.mid(nul + 2));
        }
      } else if (type == "iTXt" && outAux.xmpPacket.isEmpty()) {
        const qsizetype nul = chunk.indexOf('\0');
        if (nul > 0 && chunk.left(nul) == "XML:com.adobe.xmp" && nul + 3 <= chunk.size()) {
          const bool compressed = (chunk[nul + 1] == '\x01');
          const qsizetype lEnd = chunk.indexOf('\0', nul + 3);
          if (lEnd >= nul + 3) {
            const qsizetype tEnd = chunk.indexOf('\0', lEnd + 1);
            if (tEnd >= lEnd + 1) {
              const QByteArray body = chunk.mid(tEnd + 1);
              outAux.xmpPacket = compressed ? zlibDecompressBytes(body) : body;
            }
          }
        }
      } else if ((type == "zTXt" || type == "tEXt") && outAux.iptcApp13.isEmpty() && outAux.tiffIptc.isEmpty()) {
        const qsizetype nul = chunk.indexOf('\0');
        if (nul > 0 && chunk.left(nul) == "Raw profile type iptc") {
          QByteArray body;
          if (type == "tEXt") {
            body = chunk.mid(nul + 1);
          } else if (nul + 2 < chunk.size() && chunk[nul + 1] == '\0') {
            body = zlibDecompressBytes(chunk.mid(nul + 2));
          }
          const QByteArray bin = decodePngRawIptcProfile(body);
          if (!bin.isEmpty()) {
            if (bin.startsWith("8BIM")) {
              outAux.iptcApp13 = QByteArray("Photoshop 3.0\0", 14) + bin;
              outAux.tiffIptc = extractIptcIimFromApp13(bin);
            } else {
              outAux.tiffIptc = bin;
              outAux.iptcApp13 = wrapIptcIimToApp13(bin, true);
            }
          }
        }
      }
      pos = dataStart + static_cast<qsizetype>(len) + 4;
      if (type == "IEND")
        break;
    }
  } else if (isWebp) {
    qsizetype pos = 12;
    while (pos + 8 <= bytes.size()) {
      const QByteArray fourcc = bytes.mid(pos, 4);
      const quint32 chunkSize = readU32LE(bytes, pos + 4);
      const qsizetype dataStart = pos + 8;
      if (static_cast<quint64>(dataStart) + chunkSize > static_cast<quint64>(bytes.size()))
        break;
      if (fourcc == "ICCP" && outAux.iccProfile.isEmpty())
        outAux.iccProfile = bytes.mid(dataStart, static_cast<qsizetype>(chunkSize));
      else if (fourcc == "XMP " && outAux.xmpPacket.isEmpty())
        outAux.xmpPacket = bytes.mid(dataStart, static_cast<qsizetype>(chunkSize));
      pos = dataStart + static_cast<qsizetype>(chunkSize) + (chunkSize & 1u);
    }
  } else if (isTiff) {
    ExifDocument doc;
    if (parseTiffExif(bytes, doc, false)) {
      if (const ExifEntry *icc = findEntry(doc.ifd0, kTagIccProfile))
        outAux.iccProfile = icc->data;
      if (const ExifEntry *xmp = findEntry(doc.ifd0, kTagXmp))
        outAux.xmpPacket = xmp->data;
      if (const ExifEntry *iptc = findEntry(doc.ifd0, kTagIptcNaa)) {
        outAux.tiffIptc = iptc->data;
        if (outAux.iptcApp13.isEmpty() && !outAux.tiffIptc.isEmpty())
          outAux.iptcApp13 = wrapIptcIimToApp13(outAux.tiffIptc, true);
      }
    }
  }
  return !outAux.isEmpty();
}

QVariantMap exifDocumentToVariantMap(const ExifDocument &doc, const QString &filePath) {
  QVariantMap fields;
  auto strIfd = [](const QVector<ExifEntry> &ifd, quint16 tag) -> QString {
    const ExifEntry *e = findEntry(ifd, tag);
    return e ? decodeAscii(e->data) : QString();
  };

  QString desc = strIfd(doc.ifd0, kTagImageDescription);
  if (desc.isEmpty()) {
    if (const ExifEntry *xp = findEntry(doc.ifd0, kTagXpTitle))
      desc = decodeXpUnicode(xp->data);
  }
  QString artist = strIfd(doc.ifd0, kTagArtist);
  if (artist.isEmpty()) {
    if (const ExifEntry *xp = findEntry(doc.ifd0, kTagXpAuthor))
      artist = decodeXpUnicode(xp->data);
  }
  QString comment;
  if (const ExifEntry *uc = findEntry(doc.exifIfd, kTagUserComment))
    comment = decodeUserComment(uc->data);
  if (comment.isEmpty()) {
    if (const ExifEntry *xp = findEntry(doc.ifd0, kTagXpComment))
      comment = decodeXpUnicode(xp->data);
  }

  const QString dtOriginal = strIfd(doc.exifIfd, kTagDateTimeOriginal);
  const QString dtDigitized = strIfd(doc.exifIfd, kTagDateTimeDigitized);
  const QString dtModified = strIfd(doc.ifd0, kTagDateTime);

  QString exposure;
  if (const ExifEntry *e = findEntry(doc.exifIfd, kTagExposureTime)) {
    if (e->data.size() >= 8)
      exposure = formatRationalDouble(readU32LE(e->data, 0), readU32LE(e->data, 4), true);
  }
  QString fNumber;
  if (const ExifEntry *e = findEntry(doc.exifIfd, kTagFNumber)) {
    if (e->data.size() >= 8)
      fNumber = formatRationalDouble(readU32LE(e->data, 0), readU32LE(e->data, 4), false);
  }
  QString iso;
  if (const ExifEntry *e = findEntry(doc.exifIfd, kTagIsoSpeedRatings)) {
    if (e->data.size() >= 2)
      iso = QString::number(readU16LE(e->data, 0));
  } else if (const ExifEntry *e2 = findEntry(doc.exifIfd, kTagRecommendedExposureIndex)) {
    if (e2->data.size() >= 4)
      iso = QString::number(readU32LE(e2->data, 0));
  }
  QString focal;
  if (const ExifEntry *e = findEntry(doc.exifIfd, kTagFocalLength)) {
    if (e->data.size() >= 8)
      focal = formatRationalDouble(readU32LE(e->data, 0), readU32LE(e->data, 4), false);
  }

  int orientation = 0;
  if (const ExifEntry *e = findEntry(doc.ifd0, kTagOrientation)) {
    if (e->data.size() >= 2)
      orientation = qBound(0, static_cast<int>(readU16LE(e->data, 0)), 8);
  }

  QString gpsLat, gpsLon, gpsAlt;
  if (const ExifEntry *latE = findEntry(doc.gpsIfd, kGpsLat)) {
    if (latE->data.size() >= 24) {
      double deg = decodeGpsDms(latE->data);
      const QString ref = strIfd(doc.gpsIfd, kGpsLatRef).toUpper();
      if (ref == QLatin1String("S"))
        deg = -deg;
      gpsLat = trimDecimal(deg, 6);
    }
  }
  if (const ExifEntry *lonE = findEntry(doc.gpsIfd, kGpsLon)) {
    if (lonE->data.size() >= 24) {
      double deg = decodeGpsDms(lonE->data);
      const QString ref = strIfd(doc.gpsIfd, kGpsLonRef).toUpper();
      if (ref == QLatin1String("W"))
        deg = -deg;
      gpsLon = trimDecimal(deg, 6);
    }
  }
  if (const ExifEntry *altE = findEntry(doc.gpsIfd, kGpsAlt)) {
    if (altE->data.size() >= 8) {
      const quint32 n = readU32LE(altE->data, 0);
      const quint32 d = readU32LE(altE->data, 4);
      double alt = d == 0 ? 0.0 : static_cast<double>(n) / static_cast<double>(d);
      if (const ExifEntry *refE = findEntry(doc.gpsIfd, kGpsAltRef)) {
        if (!refE->data.isEmpty() && static_cast<quint8>(refE->data[0]) == 1)
          alt = -alt;
      }
      gpsAlt = trimDecimal(alt, 2);
    }
  }

  fields[QStringLiteral("make")] = strIfd(doc.ifd0, kTagMake);
  fields[QStringLiteral("model")] = strIfd(doc.ifd0, kTagModel);
  fields[QStringLiteral("lensModel")] = strIfd(doc.exifIfd, kTagLensModel);
  fields[QStringLiteral("dateTimeOriginal")] = dtOriginal;
  fields[QStringLiteral("dateTimeDigitized")] = dtDigitized;
  fields[QStringLiteral("dateTime")] = dtModified;
  fields[QStringLiteral("exposureTime")] = exposure;
  fields[QStringLiteral("fNumber")] = fNumber;
  fields[QStringLiteral("iso")] = iso;
  fields[QStringLiteral("focalLength")] = focal;
  fields[QStringLiteral("artist")] = artist;
  fields[QStringLiteral("copyright")] = strIfd(doc.ifd0, kTagCopyright);
  fields[QStringLiteral("description")] = desc;
  fields[QStringLiteral("userComment")] = comment;
  fields[QStringLiteral("software")] = strIfd(doc.ifd0, kTagSoftware);
  fields[QStringLiteral("orientation")] = orientation;
  fields[QStringLiteral("gpsLatitude")] = gpsLat;
  fields[QStringLiteral("gpsLongitude")] = gpsLon;
  fields[QStringLiteral("gpsAltitude")] = gpsAlt;
  fields[QStringLiteral("hasGps")] = !gpsLat.isEmpty() || !gpsLon.isEmpty() || !gpsAlt.isEmpty();

  QVariantList allTags;
  auto collect = [&](const QString &ifdName, const QVector<ExifEntry> &entries) {
    for (const ExifEntry &e : entries) {
      if (e.tag == kTagExifIfdPointer || e.tag == kTagGpsIfdPointer || e.tag == kTagInteropIfdPointer)
        continue;
      bool editable = false;
      const QString rawValue = formatEditableValue(ifdName, e, editable);
      QVariantMap row;
      row[QStringLiteral("ifd")] = ifdName;
      row[QStringLiteral("tag")] = e.tag;
      row[QStringLiteral("tagHex")] = QStringLiteral("0x%1").arg(e.tag, 4, 16, QLatin1Char('0')).toUpper();
      row[QStringLiteral("type")] = typeNameFor(e.type);
      row[QStringLiteral("name")] = tagNameFor(ifdName, e.tag);
      row[QStringLiteral("value")] = formatEntryValue(ifdName, e);
      row[QStringLiteral("rawValue")] = rawValue;
      row[QStringLiteral("editable")] = editable;
      allTags.append(row);
    }
  };
  collect(QStringLiteral("IFD0"), doc.ifd0);
  collect(QStringLiteral("ExifIFD"), doc.exifIfd);
  collect(QStringLiteral("GPS"), doc.gpsIfd);
  collect(QStringLiteral("Interop"), doc.interopIfd);

  const bool hasEditableFields =
      !strIfd(doc.ifd0, kTagMake).isEmpty() || !strIfd(doc.ifd0, kTagModel).isEmpty() ||
      !strIfd(doc.exifIfd, kTagLensModel).isEmpty() || !dtOriginal.isEmpty() || !dtDigitized.isEmpty() ||
      !dtModified.isEmpty() || !exposure.isEmpty() || !fNumber.isEmpty() || !iso.isEmpty() || !focal.isEmpty() ||
      !artist.isEmpty() || !strIfd(doc.ifd0, kTagCopyright).isEmpty() || !desc.isEmpty() || !comment.isEmpty() ||
      !strIfd(doc.ifd0, kTagSoftware).isEmpty() || !gpsLat.isEmpty() || !gpsLon.isEmpty() || !gpsAlt.isEmpty();

  const QString ext = filePath.isEmpty() ? QString() : QFileInfo(filePath).suffix().toLower();
  QVariantMap out;
  out[QStringLiteral("hasExif")] = !doc.isEmpty();
  out[QStringLiteral("hasEditableFields")] = hasEditableFields;
  out[QStringLiteral("canWriteLossless")] = canLosslesslyWriteExifFormat(ext);
  out[QStringLiteral("containerFormat")] = ext.toUpper();
  out[QStringLiteral("tagCount")] = allTags.size();
  out[QStringLiteral("fields")] = fields;
  out[QStringLiteral("allTags")] = allTags;
  return out;
}

void applyExifFieldEdits(ExifDocument &doc, const QVariantMap &fields) {
  auto updateAscii = [](QVector<ExifEntry> &ifd, quint16 tag, const QVariantMap &map, const QString &key) {
    if (!map.contains(key))
      return;
    const QString v = map.value(key).toString().trimmed();
    if (v.isEmpty())
      removeEntry(ifd, tag);
    else
      setOrReplaceEntry(ifd, makeAsciiEntry(tag, v));
  };

  auto updateDateTime = [](QVector<ExifEntry> &ifd, quint16 tag, const QVariantMap &map, const QString &key) {
    if (!map.contains(key))
      return;
    QString dt = map.value(key).toString().trimmed();
    if (dt.isEmpty()) {
      removeEntry(ifd, tag);
      return;
    }
    static const QRegularExpression dtRe(
        QStringLiteral(R"(^(\d{4})[-/:](\d{2})[-/:](\d{2})[ T](\d{2}):(\d{2})(?::(\d{2}))?$)"));
    const QRegularExpressionMatch m = dtRe.match(dt);
    if (m.hasMatch()) {
      dt = QStringLiteral("%1:%2:%3 %4:%5:%6")
               .arg(m.captured(1), m.captured(2), m.captured(3), m.captured(4), m.captured(5),
                    m.captured(6).isEmpty() ? QStringLiteral("00") : m.captured(6));
    }
    setOrReplaceEntry(ifd, makeAsciiEntry(tag, dt));
  };

  updateAscii(doc.ifd0, kTagMake, fields, QStringLiteral("make"));
  updateAscii(doc.ifd0, kTagModel, fields, QStringLiteral("model"));
  updateAscii(doc.exifIfd, kTagLensModel, fields, QStringLiteral("lensModel"));
  updateAscii(doc.ifd0, kTagArtist, fields, QStringLiteral("artist"));
  updateAscii(doc.ifd0, kTagCopyright, fields, QStringLiteral("copyright"));
  updateAscii(doc.ifd0, kTagImageDescription, fields, QStringLiteral("description"));
  updateAscii(doc.ifd0, kTagSoftware, fields, QStringLiteral("software"));

  if (fields.contains(QStringLiteral("artist")) && fields.value(QStringLiteral("artist")).toString().trimmed().isEmpty())
    removeEntry(doc.ifd0, kTagXpAuthor);
  if (fields.contains(QStringLiteral("description")) &&
      fields.value(QStringLiteral("description")).toString().trimmed().isEmpty())
    removeEntry(doc.ifd0, kTagXpTitle);

  updateDateTime(doc.exifIfd, kTagDateTimeOriginal, fields, QStringLiteral("dateTimeOriginal"));
  updateDateTime(doc.exifIfd, kTagDateTimeDigitized, fields, QStringLiteral("dateTimeDigitized"));
  updateDateTime(doc.ifd0, kTagDateTime, fields, QStringLiteral("dateTime"));

  if (fields.contains(QStringLiteral("userComment"))) {
    const QString uc = fields.value(QStringLiteral("userComment")).toString().trimmed();
    if (uc.isEmpty()) {
      removeEntry(doc.exifIfd, kTagUserComment);
      removeEntry(doc.ifd0, kTagXpComment);
    } else {
      setOrReplaceEntry(doc.exifIfd, makeUserCommentEntry(uc));
    }
  }

  if (fields.contains(QStringLiteral("exposureTime"))) {
    const QString v = fields.value(QStringLiteral("exposureTime")).toString().trimmed();
    quint32 num = 0, den = 1;
    if (v.isEmpty())
      removeEntry(doc.exifIfd, kTagExposureTime);
    else if (parseFractionOrDouble(v, num, den))
      setOrReplaceEntry(doc.exifIfd, makeRationalEntry(kTagExposureTime, num, den));
  }

  if (fields.contains(QStringLiteral("fNumber"))) {
    const QString v = fields.value(QStringLiteral("fNumber")).toString().trimmed();
    quint32 num = 0, den = 1;
    if (v.isEmpty())
      removeEntry(doc.exifIfd, kTagFNumber);
    else if (parseFractionOrDouble(v, num, den))
      setOrReplaceEntry(doc.exifIfd, makeRationalEntry(kTagFNumber, num, den));
  }

  if (fields.contains(QStringLiteral("focalLength"))) {
    const QString v = fields.value(QStringLiteral("focalLength")).toString().trimmed();
    quint32 num = 0, den = 1;
    if (v.isEmpty())
      removeEntry(doc.exifIfd, kTagFocalLength);
    else if (parseFractionOrDouble(v, num, den))
      setOrReplaceEntry(doc.exifIfd, makeRationalEntry(kTagFocalLength, num, den));
  }

  if (fields.contains(QStringLiteral("iso"))) {
    const QString v = fields.value(QStringLiteral("iso")).toString().trimmed();
    if (v.isEmpty()) {
      removeEntry(doc.exifIfd, kTagIsoSpeedRatings);
      removeEntry(doc.exifIfd, kTagRecommendedExposureIndex);
    } else {
      bool ok = false;
      const quint32 isoVal = v.toUInt(&ok);
      if (ok && isoVal > 0) {
        if (isoVal <= 65535) {
          setOrReplaceEntry(doc.exifIfd, makeShortEntry(kTagIsoSpeedRatings, static_cast<quint16>(isoVal)));
          removeEntry(doc.exifIfd, kTagRecommendedExposureIndex);
        } else {
          setOrReplaceEntry(doc.exifIfd, makeShortEntry(kTagIsoSpeedRatings, 65535));
          setOrReplaceEntry(doc.exifIfd, makeLongEntry(kTagRecommendedExposureIndex, isoVal));
        }
      }
    }
  }

  if (fields.contains(QStringLiteral("orientation"))) {
    const int ori = fields.value(QStringLiteral("orientation")).toInt();
    if (ori <= 0)
      removeEntry(doc.ifd0, kTagOrientation);
    else if (ori >= 1 && ori <= 8)
      setOrReplaceEntry(doc.ifd0, makeShortEntry(kTagOrientation, static_cast<quint16>(ori)));
  }

  // GPS fields: empty string clears; unparseable non-empty input leaves the
  // existing coordinate intact (consistent with ISO / altitude / rational fields).
  auto setGpsDms = [&](quint16 refTag, quint16 valTag, bool isLat, const QString &rawStr) {
    bool pos = true;
    double absDeg = 0.0;
    if (!parseGpsCoord(rawStr, isLat, pos, absDeg))
      return;
    const double totalSec = absDeg * 3600.0;
    const quint32 d = static_cast<quint32>(std::floor(absDeg + 1e-12));
    const double remMin = (absDeg - d) * 60.0;
    const quint32 m = static_cast<quint32>(std::floor(remMin + 1e-10));
    double sec = std::max(0.0, totalSec - static_cast<double>(d) * 3600.0 - static_cast<double>(m) * 60.0);
    if (sec >= 60.0)
      sec = 59.9999;
    const quint32 secNum = static_cast<quint32>(qRound64(sec * 10000.0));

    setOrReplaceEntry(doc.gpsIfd, makeAsciiEntry(refTag, isLat ? (pos ? QStringLiteral("N") : QStringLiteral("S"))
                                                               : (pos ? QStringLiteral("E") : QStringLiteral("W"))));
    ExifEntry e;
    e.tag = valTag;
    e.type = kTypeRational;
    e.count = 3;
    appendU32LE(e.data, d);
    appendU32LE(e.data, 1);
    appendU32LE(e.data, m);
    appendU32LE(e.data, 1);
    appendU32LE(e.data, secNum);
    appendU32LE(e.data, 10000);
    setOrReplaceEntry(doc.gpsIfd, e);
  };

  if (fields.contains(QStringLiteral("gpsLatitude"))) {
    const QString v = fields.value(QStringLiteral("gpsLatitude")).toString().trimmed();
    if (v.isEmpty()) {
      removeEntry(doc.gpsIfd, kGpsLatRef);
      removeEntry(doc.gpsIfd, kGpsLat);
    } else {
      setGpsDms(kGpsLatRef, kGpsLat, true, v);
    }
  }
  if (fields.contains(QStringLiteral("gpsLongitude"))) {
    const QString v = fields.value(QStringLiteral("gpsLongitude")).toString().trimmed();
    if (v.isEmpty()) {
      removeEntry(doc.gpsIfd, kGpsLonRef);
      removeEntry(doc.gpsIfd, kGpsLon);
    } else {
      setGpsDms(kGpsLonRef, kGpsLon, false, v);
    }
  }
  if (fields.contains(QStringLiteral("gpsAltitude"))) {
    const QString v = fields.value(QStringLiteral("gpsAltitude")).toString().trimmed();
    if (v.isEmpty()) {
      removeEntry(doc.gpsIfd, kGpsAltRef);
      removeEntry(doc.gpsIfd, kGpsAlt);
    } else {
      QString s = v;
      s.remove(QRegularExpression(QStringLiteral(R"(\s*m$)"), QRegularExpression::CaseInsensitiveOption));
      bool ok = false;
      const double alt = s.toDouble(&ok);
      if (ok && std::isfinite(alt)) {
        ExifEntry ref;
        ref.tag = kGpsAltRef;
        ref.type = kTypeByte;
        ref.count = 1;
        ref.data.append(static_cast<char>(alt < 0.0 ? 1 : 0));
        setOrReplaceEntry(doc.gpsIfd, ref);
        setOrReplaceEntry(doc.gpsIfd, makeRationalEntry(kGpsAlt, static_cast<quint32>(qRound64(std::abs(alt) * 100.0)), 100));
      }
    }
  }

  // Apply custom raw-tag edits, additions and deletions after structured fields
  // so explicit raw edits always win.
  const QVariantList rawEdits = fields.value(QStringLiteral("rawEdits")).toList();
  for (const QVariant &itemVar : rawEdits) {
    const QVariantMap item = itemVar.toMap();
    const QString ifdName = item.value(QStringLiteral("ifd"), QStringLiteral("IFD0")).toString().trimmed();
    QVector<ExifEntry> *targetIfd = &doc.ifd0;
    if (ifdName == QLatin1String("ExifIFD"))
      targetIfd = &doc.exifIfd;
    else if (ifdName == QLatin1String("GPS"))
      targetIfd = &doc.gpsIfd;
    else if (ifdName == QLatin1String("Interop"))
      targetIfd = &doc.interopIfd;

    quint16 tagId = 0;
    const QString tagSpec = item.value(QStringLiteral("tagHex")).toString().trimmed();
    if (!parseTagIdFromText(ifdName, tagSpec, tagId)) {
      if (item.contains(QStringLiteral("tag")))
        tagId = static_cast<quint16>(item.value(QStringLiteral("tag")).toUInt());
      else
        continue;
    }
    if (tagId == kTagExifIfdPointer || tagId == kTagGpsIfdPointer || tagId == kTagInteropIfdPointer)
      continue;
    if (targetIfd == &doc.ifd0 && isImageLayoutTag(tagId))
      continue;

    const bool removed = item.value(QStringLiteral("removed"), false).toBool();
    if (removed) {
      removeEntry(*targetIfd, tagId);
      continue;
    }

    const QString valStr = item.value(QStringLiteral("value")).toString().trimmed();
    if (valStr.isEmpty()) {
      removeEntry(*targetIfd, tagId);
      continue;
    }

    quint16 typeId = parseTypeName(item.value(QStringLiteral("type")).toString());
    if (typeId == 0) {
      if (const ExifEntry *existing = findEntry(*targetIfd, tagId))
        typeId = existing->type;
      else
        typeId = kTypeAscii;
    }

    ExifEntry entry;
    if (buildRawExifEntry(tagId, typeId, valStr, entry))
      setOrReplaceEntry(*targetIfd, entry);
  }

  // Keep GPSVersionID when any GPS tag (other than version itself) is present;
  // clear GPS IFD when none remain.
  bool hasGpsContent = false;
  for (const ExifEntry &e : doc.gpsIfd) {
    if (e.tag != kGpsVersionId) {
      hasGpsContent = true;
      break;
    }
  }
  if (hasGpsContent) {
    if (!findEntry(doc.gpsIfd, kGpsVersionId)) {
      ExifEntry ver;
      ver.tag = kGpsVersionId;
      ver.type = kTypeByte;
      ver.count = 4;
      ver.data = QByteArray("\x02\x03\x00\x00", 4);
      setOrReplaceEntry(doc.gpsIfd, ver);
    }
  } else {
    doc.gpsIfd.clear();
  }
}

bool isSoftwareRawEditEntry(const QVariantMap &rawEditItem) {
  const QString ifdName = rawEditItem.value(QStringLiteral("ifd"), QStringLiteral("IFD0")).toString().trimmed();
  if (!ifdName.isEmpty() && ifdName != QLatin1String("IFD0"))
    return false;
  quint16 tagId = 0;
  const QString tagSpec = rawEditItem.value(QStringLiteral("tagHex")).toString().trimmed();
  if (parseTagIdFromText(QStringLiteral("IFD0"), tagSpec, tagId))
    return tagId == kTagSoftware;
  if (rawEditItem.contains(QStringLiteral("tag")))
    return rawEditItem.value(QStringLiteral("tag")).toUInt() == kTagSoftware;
  return false;
}

void normalizeExifOrientationForExport(ExifDocument &doc) {
  if (doc.isEmpty())
    return;
  if (findEntry(doc.ifd0, kTagOrientation))
    setOrReplaceEntry(doc.ifd0, makeShortEntry(kTagOrientation, 1));
  // Re-encoded / edited pixels no longer match any old embedded thumbnail.
  doc.ifd1.clear();
  doc.thumbnailBytes.clear();
}

bool canLosslesslyWriteExifFormat(const QString &ext) {
  const QString lower = ext.toLower();
  return lower == QLatin1String("jpg") || lower == QLatin1String("jpeg") || lower == QLatin1String("png") ||
         lower == QLatin1String("webp") || lower == QLatin1String("tif") || lower == QLatin1String("tiff");
}

bool injectMetadataIntoBytes(const QByteArray &fileBytes, const QString &ext, const QByteArray &tiffBytes,
                             const AuxiliaryMetadata &aux, bool clearMetadata, QByteArray &outBytes,
                             QString *outError) {
  const QString lower = ext.toLower();
  if (lower == QLatin1String("jpg") || lower == QLatin1String("jpeg"))
    return injectJpegExif(fileBytes, tiffBytes, aux, clearMetadata, outBytes, outError);
  if (lower == QLatin1String("png"))
    return injectPngExif(fileBytes, tiffBytes, aux, clearMetadata, outBytes, outError);
  if (lower == QLatin1String("webp"))
    return injectWebpExif(fileBytes, tiffBytes, aux, clearMetadata, outBytes, outError);
  if (lower == QLatin1String("tif") || lower == QLatin1String("tiff"))
    return injectTiffExif(fileBytes, tiffBytes, aux, clearMetadata, outBytes, outError);
  if (outError)
    *outError = localizeText(QStringLiteral("当前格式不支持无损写入 EXIF：%1")).arg(ext.toUpper());
  return false;
}

bool injectExifIntoBytes(const QByteArray &fileBytes, const QString &ext, const QByteArray &tiffBytes,
                         bool clearMetadata, QByteArray &outBytes, QString *outError) {
  return injectMetadataIntoBytes(fileBytes, ext, tiffBytes, AuxiliaryMetadata{}, clearMetadata, outBytes, outError);
}

bool writeExifLosslessToFile(const QString &sourcePath, const QString &targetPath, const QByteArray &tiffBytes,
                             bool clearMetadata, QString *outError) {
  if (sourcePath.isEmpty() || targetPath.isEmpty()) {
    if (outError)
      *outError = localizeText(QStringLiteral("文件路径不能为空"));
    return false;
  }

  auto canonicalExt = [](const QString &ext) -> QString {
    const QString l = ext.toLower();
    if (l == QLatin1String("jpeg"))
      return QStringLiteral("jpg");
    if (l == QLatin1String("tif"))
      return QStringLiteral("tiff");
    return l;
  };

  const QString srcExt = QFileInfo(sourcePath).suffix().toLower();
  if (!canLosslesslyWriteExifFormat(srcExt)) {
    if (outError)
      *outError = localizeText(QStringLiteral("当前格式（%1）不支持无损写回 EXIF，请通过「导出图片」转换格式后写入"))
                      .arg(srcExt.toUpper());
    return false;
  }
  const QString dstExt = QFileInfo(targetPath).suffix().toLower();
  if (!dstExt.isEmpty() && canonicalExt(dstExt) != canonicalExt(srcExt)) {
    if (outError)
      *outError = localizeText(QStringLiteral("无损写回要求目标格式（%1）与源文件（%2）一致"))
                      .arg(dstExt.toUpper(), srcExt.toUpper());
    return false;
  }

  QFile inFile(sourcePath);
  if (!inFile.open(QIODevice::ReadOnly)) {
    if (outError)
      *outError = localizeText(QStringLiteral("无法读取原图片文件"));
    return false;
  }
  const QByteArray srcBytes = inFile.readAll();
  inFile.close();

  QByteArray outBytes;
  if (!injectExifIntoBytes(srcBytes, srcExt, tiffBytes, clearMetadata, outBytes, outError))
    return false;

  const QFileInfo targetInfo(targetPath);
  const QString dir = targetInfo.absolutePath();
  QTemporaryFile temp(dir + QStringLiteral("/.ffchan_exif_XXXXXX.") + tempOutputSuffix(srcExt));
  if (!temp.open()) {
    if (outError)
      *outError = localizeText(QStringLiteral("无法在目标目录创建临时文件：%1")).arg(QDir::toNativeSeparators(dir));
    return false;
  }
  if (temp.write(outBytes) != outBytes.size() || !temp.flush()) {
    if (outError)
      *outError = localizeText(QStringLiteral("写入临时文件失败"));
    return false;
  }
  const QString tempPath = temp.fileName();
  temp.setAutoRemove(false);
  temp.close();

  const QFile::Permissions preservePerms =
      QFileInfo::exists(targetPath) ? QFile::permissions(targetPath) : QFile::permissions(sourcePath);
  if (preservePerms != QFile::Permissions{}) {
    QFile::setPermissions(tempPath, preservePerms);
  }

  if (!commitTempOutput(tempPath, targetPath)) {
    QFile::remove(tempPath);
    if (outError)
      *outError = localizeText(QStringLiteral("无法保存文件：%1")).arg(QDir::toNativeSeparators(targetPath));
    return false;
  }
  return true;
}

} // namespace image_detail
} // namespace FFChan
