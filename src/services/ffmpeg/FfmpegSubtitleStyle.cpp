#include "services/ffmpeg/FfmpegSubtitleStyle.h"

#include <QFontDatabase>
#include <QMap>
#include <QRegularExpression>
#include <QString>
#include <QStringList>
#include <QVariantMap>

namespace FFChan {
namespace ffmpeg {

// Subtitle muxers that FFmpeg can actually produce from an external SRT/ASS
// file.  TS/AVI/FLV/WMV/RM have no portable soft-subtitle codec here.
QString softSubtitleCodecFor(const QString &container) {
  const QString c = container.toLower();
  if (c == "mp4" || c == "m4v" || c == "mov")
    return QStringLiteral("mov_text");
  if (c == "mkv" || c == "mka" || c == "nut")
    return QStringLiteral("srt");
  if (c == "webm")
    return QStringLiteral("webvtt");
  if (c == "m3u8" || c == "m3u")
    return QStringLiteral("webvtt");
  return {};
}

namespace {

// Escapes a filesystem path for use inside the `subtitles` filter option.
//
// FFmpeg parses the filtergraph *and* the libass filename option, so both `\`
// and `:` need a backslash in the generated graph (Windows drive letters such
// as `C:/x.srt` otherwise split the option list at the colon).  A single quote
// cannot be represented reliably by either parser: `\'` loses the quote and
// `'\''` collapses to nothing, so callers must stage such names to a safe temp
// path instead of relying on this escape (see FFmpegService::stageBurnSubtitle).
QString escapeSubtitleFilterPath(QString path) {
  path.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
  path.replace(QLatin1Char(':'), QStringLiteral("\\:"));
  path.replace(QLatin1Char('\''), QStringLiteral("\\'"));
  return path;
}

// --- Subtitle style helpers ------------------------------------------------
//
// Colors come from three different worlds:
//   * QML / CSS:    "#RRGGBB" or "#AARRGGBB" (AA = opacity, FF = opaque)
//   * ASS/libass:   "&HAABBGGRR" (AA = transparency, 00 = opaque)
//   * plain names:  white, black, yellow, ...
// force_style only understands the ASS form, so everything is normalised here.
QString assColorFromString(const QString &raw) {
  QString s = raw.trimmed();
  if (s.isEmpty())
    return {};
  static const QMap<QString, QString> named = {
      {QStringLiteral("white"), QStringLiteral("FFFFFF")},  {QStringLiteral("black"), QStringLiteral("000000")},
      {QStringLiteral("yellow"), QStringLiteral("FFFF00")}, {QStringLiteral("red"), QStringLiteral("FF0000")},
      {QStringLiteral("green"), QStringLiteral("00FF00")},  {QStringLiteral("blue"), QStringLiteral("0000FF")},
      {QStringLiteral("cyan"), QStringLiteral("00FFFF")},   {QStringLiteral("magenta"), QStringLiteral("FF00FF")},
      {QStringLiteral("orange"), QStringLiteral("FFA500")}, {QStringLiteral("gray"), QStringLiteral("808080")},
      {QStringLiteral("grey"), QStringLiteral("808080")}};
  const auto namedIt = named.constFind(s.toLower());
  if (namedIt != named.constEnd())
    s = QLatin1Char('#') + namedIt.value();

  // ASS colour: keep the author's alpha channel as-is.
  if (s.startsWith(QStringLiteral("&H"), Qt::CaseInsensitive) || s.startsWith(QStringLiteral("&h"))) {
    QString hex = s.mid(2).remove(QLatin1Char('&')).trimmed().toUpper();
    if (hex.size() == 6)
      hex.prepend(QStringLiteral("00")); // legacy &HBBGGRR is opaque
    if (hex.size() != 8 || !QRegularExpression(QStringLiteral("^[0-9A-F]{8}$")).match(hex).hasMatch()) {
      return {};
    }
    return QStringLiteral("&H") + hex;
  }
  if (s.startsWith(QStringLiteral("0x"), Qt::CaseInsensitive))
    s = QLatin1Char('#') + s.mid(2);
  if (s.startsWith(QLatin1Char('#')))
    s = s.mid(1);
  if (!QRegularExpression(QStringLiteral("^[0-9A-Fa-f]{3,8}$")).match(s).hasMatch())
    return {};
  if (s.size() == 3) {
    // #RGB -> #RRGGBB
    s = QString(s.at(0)) + s.at(0) + s.at(1) + s.at(1) + s.at(2) + s.at(2);
  }
  if (s.size() == 6) {
    const QString rr = s.mid(0, 2);
    const QString gg = s.mid(2, 2);
    const QString bb = s.mid(4, 2);
    return QStringLiteral("&H00") + (bb + gg + rr).toUpper();
  }
  if (s.size() == 8) {
    // QML's #AARRGGBB: CSS alpha is inverted versus ASS transparency.
    const int cssAlpha = s.mid(0, 2).toInt(nullptr, 16);
    const QString rr = s.mid(2, 2);
    const QString gg = s.mid(4, 2);
    const QString bb = s.mid(6, 2);
    const int assAlpha = 255 - cssAlpha;
    return QStringLiteral("&H%1").arg(assAlpha, 2, 16, QLatin1Char('0')).toUpper() + (bb + gg + rr).toUpper();
  }
  return {};
}

QString assColorFromVariant(const QVariant &value, const QString &fallback) {
  const QString parsed = assColorFromString(value.toString());
  return parsed.isEmpty() ? fallback : parsed;
}

// force_style is a comma-separated key=value list *inside* a single-quoted
// filter option: commas, quotes, backslashes and control characters in a font
// family would split it.  Fold them to spaces instead of failing at encode time.
QString sanitizeForceStyleValue(QString value) {
  for (QChar &ch : value) {
    if (ch == QLatin1Char(',') || ch == QLatin1Char('\'') || ch == QLatin1Char('\\') || ch == QLatin1Char(';') ||
        ch == QLatin1Char('\n') || ch == QLatin1Char('\r') || ch.category() == QChar::Other_Control) {
      ch = QLatin1Char(' ');
    }
  }
  return value.simplified();
}

QString pickInstalledFont(const QStringList &families, const QStringList &candidates, const QString &fallback) {
  for (const QString &candidate : candidates) {
    for (const QString &family : families) {
      if (family.compare(candidate, Qt::CaseInsensitive) == 0)
        return family;
    }
  }
  return fallback;
}

} // namespace

QString defaultSubtitleFontForLanguage(const QString &language) {
  const QString lang = language.trimmed().toLower();
  const QStringList families = QFontDatabase::families();
  if (lang == "chi" || lang == "zho" || lang == "zh" || lang.startsWith("zh-") || lang.startsWith("zh_") ||
      lang == "chs" || lang == "cht") {
    static const QStringList zhCandidates = {
        QStringLiteral("Noto Sans CJK SC"),
        QStringLiteral("Source Han Sans SC"),
        QStringLiteral("Source Han Sans CN"),
        QStringLiteral("PingFang SC"),
        QStringLiteral("苹方-简"),
        QStringLiteral("Microsoft YaHei UI"),
        QStringLiteral("Microsoft YaHei"),
        QStringLiteral("微软雅黑"),
        QStringLiteral("HarmonyOS Sans SC"),
        QStringLiteral("Harmony Sans SC"),
        QStringLiteral("HarmonyOS Sans"),
        QStringLiteral("MiSans"),
        QStringLiteral("Sarasa Gothic SC"),
        QStringLiteral("更纱黑体 SC"),
        QStringLiteral("WenQuanYi Micro Hei"),
        QStringLiteral("DengXian"),
        QStringLiteral("SimHei"),
        QStringLiteral("黑体"),
    };
    return pickInstalledFont(families, zhCandidates, QStringLiteral("Noto Sans CJK SC"));
  }
  if (lang == "jpn" || lang == "ja" || lang == "jp") {
    static const QStringList jaCandidates = {
        QStringLiteral("Noto Sans CJK JP"), QStringLiteral("Source Han Sans JP"),
        QStringLiteral("Hiragino Sans"),    QStringLiteral("Hiragino Kaku Gothic ProN"),
        QStringLiteral("Yu Gothic UI"),     QStringLiteral("Yu Gothic"),
        QStringLiteral("Meiryo"),           QStringLiteral("MS Gothic"),
    };
    return pickInstalledFont(families, jaCandidates, QStringLiteral("Noto Sans CJK JP"));
  }
  if (lang == "kor" || lang == "ko" || lang == "kr") {
    static const QStringList koCandidates = {
        QStringLiteral("Noto Sans CJK KR"), QStringLiteral("Source Han Sans K"), QStringLiteral("Apple SD Gothic Neo"),
        QStringLiteral("Malgun Gothic"),    QStringLiteral("NanumGothic"),       QStringLiteral("Gulim"),
    };
    return pickInstalledFont(families, koCandidates, QStringLiteral("Noto Sans CJK KR"));
  }
  static const QStringList latinCandidates = {
      QStringLiteral("DejaVu Sans"), QStringLiteral("Noto Sans"),       QStringLiteral("Segoe UI"),
      QStringLiteral("Inter"),       QStringLiteral("Liberation Sans"), QStringLiteral("Arial"),
      QStringLiteral("Helvetica"),
  };
  return pickInstalledFont(families, latinCandidates, QStringLiteral("DejaVu Sans"));
}

// Builds the complete libass force_style body for one burn-in track.  When
// `isSecondary` is true and the track does not pin its own MarginV, the line is
// stacked above the primary one (primaryMarginV + primaryFontSize + gap).
QString subtitleForceStyle(const QVariantMap &style, const QString &language, int defaultFontSize, bool isSecondary,
                           int primaryFontSize, int primaryMarginV) {
  QStringList out;
  QString font = style.value(QStringLiteral("font")).toString().trimmed();
  if (font.isEmpty())
    font = defaultSubtitleFontForLanguage(language);
  font = sanitizeForceStyleValue(font);
  if (!font.isEmpty())
    out << QStringLiteral("FontName=%1").arg(font);

  int fontSize = style.value(QStringLiteral("fontSize"), defaultFontSize).toInt();
  if (fontSize <= 0)
    fontSize = defaultFontSize;
  if (fontSize <= 0)
    fontSize = 24;
  fontSize = qBound(4, fontSize, 200);
  out << QStringLiteral("FontSize=%1").arg(fontSize);

  out << QStringLiteral("PrimaryColour=%1")
             .arg(assColorFromVariant(style.value(QStringLiteral("color")), QStringLiteral("&H00FFFFFF")));
  out << QStringLiteral("OutlineColour=%1")
             .arg(assColorFromVariant(style.value(QStringLiteral("outlineColor")), QStringLiteral("&H00000000")));

  double outline = 0.0;
  bool hasOutline = false;
  if (style.contains(QStringLiteral("outlineWidth"))) {
    outline = qBound(0.0, style.value(QStringLiteral("outlineWidth")).toDouble(), 20.0);
    hasOutline = true;
    out << QStringLiteral("Outline=%1").arg(outline, 0, 'f', 1);
  }
  if (style.contains(QStringLiteral("shadow"))) {
    const double shadow = qBound(0.0, style.value(QStringLiteral("shadow")).toDouble(), 20.0);
    out << QStringLiteral("Shadow=%1").arg(shadow, 0, 'f', 1);
  }

  const QString backColor = assColorFromString(style.value(QStringLiteral("backColor")).toString());
  if (!backColor.isEmpty()) {
    // BorderStyle=4 draws an opaque box behind the text using BackColour;
    // Outline then acts as the box padding.
    out << QStringLiteral("BackColour=%1").arg(backColor) << QStringLiteral("BorderStyle=4");
    if (!hasOutline)
      out << QStringLiteral("Outline=1");
  }

  const int marginH =
      style.contains(QStringLiteral("marginH")) ? qBound(0, style.value(QStringLiteral("marginH")).toInt(), 1000) : -1;
  if (marginH >= 0)
    out << QStringLiteral("MarginL=%1").arg(marginH) << QStringLiteral("MarginR=%1").arg(marginH);

  int marginV = -1;
  if (style.contains(QStringLiteral("marginV"))) {
    marginV = qBound(0, style.value(QStringLiteral("marginV")).toInt(), 1000);
  } else if (isSecondary) {
    marginV = qMax(0, primaryMarginV) + qMax(4, primaryFontSize) + 2;
  } else {
    marginV = 20; // libass' script-resolution default, pinned for stable stacking
  }
  out << QStringLiteral("MarginV=%1").arg(marginV);

  const int alignment = qBound(1, style.value(QStringLiteral("alignment"), 2).toInt(), 9);
  out << QStringLiteral("Alignment=%1").arg(alignment);
  if (style.value(QStringLiteral("bold")).toBool())
    out << QStringLiteral("Bold=-1");
  if (style.value(QStringLiteral("italic")).toBool())
    out << QStringLiteral("Italic=-1");
  return out.join(QLatin1Char(','));
}

QString subtitleBurnFilter(const QString &subtitlePath, int streamIndex, const QString &forceStyle) {
  QString filter = QStringLiteral("subtitles=filename='%1'").arg(escapeSubtitleFilterPath(subtitlePath));
  if (streamIndex >= 0)
    filter += QStringLiteral(":si=%1").arg(streamIndex);
  if (!forceStyle.trimmed().isEmpty())
    filter += QStringLiteral(":force_style='%1'").arg(forceStyle);
  return filter;
}

} // namespace ffmpeg
} // namespace FFChan
