#include "services/image/ImageExifInternal.h"
#include <QRegularExpression>
#include <QStringEncoder>
#include <QStringList>
#include <algorithm>
#include <cmath>
#include <numeric>
#include <utility>

namespace FFChan {
namespace image_detail {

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
    outEntry.data = std::move(data);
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
    outEntry.data = std::move(raw);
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
    outEntry.data = std::move(data);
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
    outEntry.data = std::move(data);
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
    outEntry.data = std::move(data);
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

} // namespace image_detail
} // namespace FFChan
