#include "services/image/ImageExifInternal.h"
#include <QStringList>

namespace FFChan {
namespace image_detail {

namespace {

qint32 readI32LE(const QByteArray &b, qsizetype off = 0) {
  return static_cast<qint32>(readU32LE(b, off));
}

} // namespace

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

} // namespace image_detail
} // namespace FFChan
