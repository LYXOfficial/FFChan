#include "services/document/ofd/OfdModel.h"

#include <QRegularExpression>
#include <QStringList>
#include <QtMath>
#include <algorithm>
#include <cmath>

namespace FFChan {
namespace document {
namespace ofd {

namespace {

int clampByte(double v, double maxRange) {
  if (maxRange <= 0.0)
    return 0;
  const int scaled = qRound((v / maxRange) * 255.0);
  return qBound(0, scaled, 255);
}

// Convert SVG/OFD endpoint arc parameterization to cubic Bezier curves.
// Follows W3C SVG 1.1 Appendix F.6.5-F.6.6 so circles, rounded corners, and seals match spec.
void appendEllipticalArc(QPainterPath &path, double x1, double y1, double rx, double ry, double phiDeg,
                         bool largeArc, bool sweep, double x2, double y2) {
  if (qFuzzyCompare(x1, x2) && qFuzzyCompare(y1, y2))
    return;
  rx = std::abs(rx);
  ry = std::abs(ry);
  if (rx < 1e-6 || ry < 1e-6) {
    path.lineTo(x2, y2);
    return;
  }

  const double phi = qDegreesToRadians(phiDeg);
  const double cosPhi = std::cos(phi);
  const double sinPhi = std::sin(phi);

  const double dx2 = (x1 - x2) * 0.5;
  const double dy2 = (y1 - y2) * 0.5;
  const double x1p = cosPhi * dx2 + sinPhi * dy2;
  const double y1p = -sinPhi * dx2 + cosPhi * dy2;

  double rx2 = rx * rx;
  double ry2 = ry * ry;
  const double x1p2 = x1p * x1p;
  const double y1p2 = y1p * y1p;

  const double lambda = x1p2 / rx2 + y1p2 / ry2;
  if (lambda > 1.0) {
    const double s = std::sqrt(lambda);
    rx *= s;
    ry *= s;
    rx2 = rx * rx;
    ry2 = ry * ry;
  }

  const double num = std::max(0.0, rx2 * ry2 - rx2 * y1p2 - ry2 * x1p2);
  const double den = rx2 * y1p2 + ry2 * x1p2;
  double coef = (den > 1e-12) ? std::sqrt(num / den) : 0.0;
  if (largeArc == sweep)
    coef = -coef;

  const double cxp = coef * (rx * y1p / ry);
  const double cyp = coef * (-ry * x1p / rx);

  const double cx = cosPhi * cxp - sinPhi * cyp + (x1 + x2) * 0.5;
  const double cy = sinPhi * cxp + cosPhi * cyp + (y1 + y2) * 0.5;

  auto vecAngle = [](double ux, double uy, double vx, double vy) {
    const double dot = ux * vx + uy * vy;
    const double len = std::sqrt((ux * ux + uy * uy) * (vx * vx + vy * vy));
    if (len < 1e-12)
      return 0.0;
    const double c = qBound(-1.0, dot / len, 1.0);
    double ang = std::acos(c);
    if (ux * vy - uy * vx < 0.0)
      ang = -ang;
    return ang;
  };

  const double vx1 = (x1p - cxp) / rx;
  const double vy1 = (y1p - cyp) / ry;
  const double vx2 = (-x1p - cxp) / rx;
  const double vy2 = (-y1p - cyp) / ry;

  double theta1 = vecAngle(1.0, 0.0, vx1, vy1);
  double dTheta = vecAngle(vx1, vy1, vx2, vy2);
  if (!sweep && dTheta > 0.0)
    dTheta -= 2.0 * M_PI;
  else if (sweep && dTheta < 0.0)
    dTheta += 2.0 * M_PI;

  const int segments = std::max(1, static_cast<int>(std::ceil(std::abs(dTheta) / (M_PI * 0.5))));
  const double delta = dTheta / segments;
  const double alpha = (4.0 / 3.0) * std::tan(delta * 0.25);

  for (int i = 0; i < segments; ++i) {
    const double t1 = theta1 + i * delta;
    const double t2 = theta1 + (i + 1) * delta;
    const double cos1 = std::cos(t1), sin1 = std::sin(t1);
    const double cos2 = std::cos(t2), sin2 = std::sin(t2);

    const double p1x = cos1 - alpha * sin1;
    const double p1y = sin1 + alpha * cos1;
    const double p2x = cos2 + alpha * sin2;
    const double p2y = sin2 - alpha * cos2;

    auto mapPt = [&](double ux, double uy) -> QPointF {
      const double ex = rx * ux;
      const double ey = ry * uy;
      return QPointF(cosPhi * ex - sinPhi * ey + cx, sinPhi * ex + cosPhi * ey + cy);
    };

    path.cubicTo(mapPt(p1x, p1y), mapPt(p2x, p2y), mapPt(cos2, sin2));
  }
}

bool looksLikeSealImageOrOfd(const QByteArray &data, bool &isOfd) {
  isOfd = false;
  if (data.size() < 8)
    return false;
  if (data.startsWith(QByteArrayLiteral("\x89PNG\r\n\x1a\n")))
    return true;
  if (data.startsWith(QByteArrayLiteral("\xFF\xD8\xFF")))
    return true;
  if (data.startsWith(QByteArrayLiteral("GIF87a")) || data.startsWith(QByteArrayLiteral("GIF89a")))
    return true;
  if (data.startsWith(QByteArrayLiteral("BM")))
    return true;
  if (data.startsWith(QByteArrayLiteral("RIFF")) && data.mid(8, 4) == QByteArrayLiteral("WEBP"))
    return true;
  if (data.startsWith(QByteArrayLiteral("PK\x03\x04"))) {
    isOfd = true;
    return true;
  }
  return false;
}

QByteArray scanDerForSealMedia(const QByteArray &buf, int offset, int end, int depth, bool &isOfdOut) {
  if (depth > 16 || offset >= end)
    return {};
  int pos = offset;
  while (pos + 2 <= end) {
    const quint32 tag = static_cast<quint8>(buf.at(pos++));
    if (tag == 0x00u)
      continue;
    if ((tag & 0x1Fu) == 0x1Fu) {
      while (pos < end && (static_cast<quint32>(static_cast<quint8>(buf.at(pos))) & 0x80u) != 0u)
        ++pos;
      if (pos >= end)
        return {};
      ++pos;
    }
    if (pos >= end)
      return {};

    const quint32 lenByte = static_cast<quint8>(buf.at(pos++));
    quint32 uLen = 0;
    if ((lenByte & 0x80u) == 0u) {
      uLen = lenByte;
    } else {
      const quint32 numOctets = lenByte & 0x7Fu;
      if (numOctets == 0u || numOctets > 4u || pos + static_cast<int>(numOctets) > end)
        return {};
      for (quint32 i = 0; i < numOctets; ++i) {
        uLen = (uLen << 8u) | static_cast<quint32>(static_cast<quint8>(buf.at(pos++)));
      }
    }
    if (uLen > static_cast<quint32>(end - pos))
      return {};
    const int len = static_cast<int>(uLen);

    const bool constructed = (tag & 0x20u) != 0u;
    if (tag == 0x04u) { // OCTET STRING
      QByteArray payload = buf.mid(pos, len);
      bool isOfd = false;
      if (looksLikeSealImageOrOfd(payload, isOfd)) {
        isOfdOut = isOfd;
        return payload;
      }
      // Some SESeal versions wrap nested DER inside an OCTET STRING
      if (len > 16 && (static_cast<quint32>(static_cast<quint8>(payload.at(0))) & 0x20u) != 0u) {
        const QByteArray nested = scanDerForSealMedia(payload, 0, payload.size(), depth + 1, isOfdOut);
        if (!nested.isEmpty())
          return nested;
      }
    } else if (constructed) {
      const QByteArray nested = scanDerForSealMedia(buf, pos, pos + len, depth + 1, isOfdOut);
      if (!nested.isEmpty())
        return nested;
    }
    pos += len;
  }
  return {};
}

} // namespace

QList<double> parseOfdDoubleList(const QString &str) {
  QList<double> out;
  static const QRegularExpression sepRe(QStringLiteral("[ ,;\\t\\r\\n]+"));
  const QStringList parts = str.trimmed().split(sepRe, Qt::SkipEmptyParts);
  out.reserve(parts.size());
  for (const QString &p : parts) {
    bool ok = false;
    const double v = p.toDouble(&ok);
    if (ok && std::isfinite(v))
      out << v;
  }
  return out;
}

OfdBox parseOfdBox(const QString &str) {
  const QList<double> nums = parseOfdDoubleList(str);
  if (nums.size() < 4)
    return OfdBox{};
  return OfdBox{nums[0], nums[1], nums[2], nums[3], true};
}

bool parseOfdCtm(const QString &str, QTransform &out) {
  const QList<double> m = parseOfdDoubleList(str);
  if (m.size() < 6)
    return false;
  // OFD row-vector matrix [a b 0; c d 0; e f 1] matches Qt's QTransform(m11, m12, m21, m22, dx, dy).
  out = QTransform(m[0], m[1], m[2], m[3], m[4], m[5]);
  return true;
}

QList<double> parseOfdDeltaArray(const QString &str) {
  QList<double> out;
  static const QRegularExpression sepRe(QStringLiteral("[ ,;\\t\\r\\n]+"));
  const QStringList tokens = str.trimmed().split(sepRe, Qt::SkipEmptyParts);
  for (int i = 0; i < tokens.size(); ++i) {
    if (tokens[i] == QLatin1String("g") && i + 2 < tokens.size()) {
      bool okCount = false;
      bool okVal = false;
      const int repeat = qBound(0, tokens[i + 1].toInt(&okCount), 10000);
      const double val = tokens[i + 2].toDouble(&okVal);
      if (okCount && okVal && std::isfinite(val)) {
        for (int r = 0; r < repeat; ++r)
          out << val;
      }
      i += 2;
      continue;
    }
    bool ok = false;
    const double val = tokens[i].toDouble(&ok);
    if (ok && std::isfinite(val))
      out << val;
  }
  return out;
}

OfdColor resolveOfdColor(const OfdColor &raw, const QMap<int, OfdColorSpace> &colorSpaces, int defaultCsId) {
  OfdColor out = raw;
  if (!out.valid)
    return out;

  const int csId = (out.colorSpaceId >= 0) ? out.colorSpaceId : defaultCsId;
  const OfdColorSpace cs = colorSpaces.value(csId);

  if (out.paletteIndex >= 0 && out.paletteIndex < cs.palette.size()) {
    out.color = cs.palette.at(out.paletteIndex);
    out.color.setAlpha(qBound(0, out.alpha, 255));
    return out;
  }

  const QString trimmed = out.rawValue.trimmed();
  if (trimmed.startsWith(QLatin1Char('#'))) {
    const QColor parsed(trimmed);
    if (parsed.isValid()) {
      out.color = parsed;
      out.color.setAlpha(qBound(0, out.alpha, 255));
      return out;
    }
  }

  const QList<double> comps = parseOfdDoubleList(trimmed);
  const double maxRange = (cs.bitsPerComponent > 0 && cs.bitsPerComponent <= 16)
                              ? static_cast<double>((1u << static_cast<unsigned>(cs.bitsPerComponent)) - 1u)
                              : 255.0;

  if (comps.size() == 1) {
    const int g = clampByte(comps[0], maxRange);
    out.color = QColor(g, g, g);
  } else if (comps.size() == 3) {
    out.color = QColor(clampByte(comps[0], maxRange), clampByte(comps[1], maxRange), clampByte(comps[2], maxRange));
  } else if (comps.size() >= 4) {
    // CMYK values in OFD are usually 0..255 (8-bit) or 0..100 if explicitly scaled; BitsPerComponent=8 -> 0..255.
    const double cmykRange =
        (cs.type.compare(QLatin1String("CMYK"), Qt::CaseInsensitive) == 0) ? maxRange : 255.0;
    out.color = QColor::fromCmyk(clampByte(comps[0], cmykRange), clampByte(comps[1], cmykRange),
                                 clampByte(comps[2], cmykRange), clampByte(comps[3], cmykRange));
  }
  out.color.setAlpha(qBound(0, out.alpha, 255));
  return out;
}

QPainterPath parseOfdAbbreviatedData(const QString &data) {
  QPainterPath path;
  static const QRegularExpression tokRe(QStringLiteral("([A-Za-z])|([-+]?(?:\\d+\\.?\\d*|\\.\\d+)(?:[eE][-+]?\\d+)?)"));
  QStringList tokens;
  QRegularExpressionMatchIterator it = tokRe.globalMatch(data);
  while (it.hasNext()) {
    tokens << it.next().captured(0);
  }
  if (tokens.isEmpty())
    return path;

  auto nextNum = [&](int &idx, double &val) -> bool {
    if (idx >= tokens.size())
      return false;
    bool ok = false;
    val = tokens[idx].toDouble(&ok);
    if (!ok || !std::isfinite(val))
      return false;
    ++idx;
    return true;
  };

  QChar cmd;
  double curX = 0.0;
  double curY = 0.0;
  int i = 0;
  while (i < tokens.size()) {
    const QString &t = tokens[i];
    if (t.size() == 1 && t.at(0).isLetter()) {
      cmd = t.at(0).toUpper();
      ++i;
      if (cmd == QLatin1Char('C')) {
        path.closeSubpath();
        curX = path.currentPosition().x();
        curY = path.currentPosition().y();
      }
      continue;
    }
    if (cmd.isNull()) {
      ++i;
      continue;
    }

    if (cmd == QLatin1Char('S') || cmd == QLatin1Char('M')) {
      double x = 0.0, y = 0.0;
      if (!nextNum(i, x) || !nextNum(i, y))
        break;
      path.moveTo(x, y);
      curX = x;
      curY = y;
      // Implicit subsequent coordinate pairs after M act as LineTo
      if (cmd == QLatin1Char('M'))
        cmd = QLatin1Char('L');
    } else if (cmd == QLatin1Char('L')) {
      double x = 0.0, y = 0.0;
      if (!nextNum(i, x) || !nextNum(i, y))
        break;
      path.lineTo(x, y);
      curX = x;
      curY = y;
    } else if (cmd == QLatin1Char('Q')) {
      double x1 = 0.0, y1 = 0.0, x2 = 0.0, y2 = 0.0;
      if (!nextNum(i, x1) || !nextNum(i, y1) || !nextNum(i, x2) || !nextNum(i, y2))
        break;
      path.quadTo(x1, y1, x2, y2);
      curX = x2;
      curY = y2;
    } else if (cmd == QLatin1Char('B')) {
      double x1 = 0.0, y1 = 0.0, x2 = 0.0, y2 = 0.0, x3 = 0.0, y3 = 0.0;
      if (!nextNum(i, x1) || !nextNum(i, y1) || !nextNum(i, x2) || !nextNum(i, y2) || !nextNum(i, x3) ||
          !nextNum(i, y3))
        break;
      path.cubicTo(x1, y1, x2, y2, x3, y3);
      curX = x3;
      curY = y3;
    } else if (cmd == QLatin1Char('A')) {
      double rx = 0.0, ry = 0.0, angle = 0.0, large = 0.0, sweep = 0.0, x = 0.0, y = 0.0;
      if (!nextNum(i, rx) || !nextNum(i, ry) || !nextNum(i, angle) || !nextNum(i, large) || !nextNum(i, sweep) ||
          !nextNum(i, x) || !nextNum(i, y))
        break;
      appendEllipticalArc(path, curX, curY, rx, ry, angle, large > 0.5, sweep > 0.5, x, y);
      curX = x;
      curY = y;
    } else {
      ++i;
    }
  }
  return path;
}

QList<uint> utf8ToCodePoints(const QString &text) {
  QList<uint> cps;
  cps.reserve(text.size());
  for (int i = 0; i < text.size(); ++i) {
    const QChar c = text.at(i);
    if (c.isHighSurrogate() && i + 1 < text.size() && text.at(i + 1).isLowSurrogate()) {
      cps << QChar::surrogateToUcs4(c, text.at(i + 1));
      ++i;
    } else {
      cps << c.unicode();
    }
  }
  return cps;
}

QByteArray extractSealMediaFromSignedValue(const QByteArray &bytes, bool &isOfdSealOut) {
  isOfdSealOut = false;
  if (bytes.isEmpty())
    return {};
  if (looksLikeSealImageOrOfd(bytes, isOfdSealOut))
    return bytes;
  return scanDerForSealMedia(bytes, 0, bytes.size(), 0, isOfdSealOut);
}

} // namespace ofd
} // namespace document
} // namespace FFChan
