#include "services/image/ImageContainer.h"
#include "services/image/ImageExifInternal.h"
#include <QFileInfo>
#include <QRegularExpression>
#include <algorithm>
#include <cmath>

namespace FFChan {
namespace image_detail {

namespace {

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

} // namespace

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

  const ImageContainerInfo probe = filePath.isEmpty() ? ImageContainerInfo{} : probeImageContainer(filePath);
  const QString displayFmt = !probe.innerFormat.isEmpty()
                                 ? probe.innerFormat.toUpper()
                                 : (!probe.magicFormat.isEmpty() ? probe.magicFormat.toUpper() : probe.extFormat.toUpper());
  QVariantMap out;
  out[QStringLiteral("hasExif")] = !doc.isEmpty();
  out[QStringLiteral("hasEditableFields")] = hasEditableFields;
  out[QStringLiteral("canWriteLossless")] = probe.losslessSupported;
  out[QStringLiteral("containerFormat")] = displayFmt;
  out[QStringLiteral("extFormat")] = probe.extFormat.toUpper();
  out[QStringLiteral("magicFormat")] = probe.magicFormat.toUpper();
  out[QStringLiteral("formatMismatch")] = probe.mismatch;
  out[QStringLiteral("isLivePhoto")] = probe.isLivePhotoArchive || probe.hasEmbeddedVideo;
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

} // namespace image_detail
} // namespace FFChan
