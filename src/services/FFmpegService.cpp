#include "services/FFmpegService.h"
#include "core/AppPaths.h"
#include "services/AudioPreviewEngine.h"
#include "app/Settings.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QStringDecoder>
#include <QThread>
#include <QtMath>

#include <utility>

#if defined(Q_OS_WIN)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <dxgi.h>
#else
#include <cerrno>
#include <signal.h>
#endif

namespace FFChan {

namespace {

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

// Burn-in always re-encodes, so a "direct copy" selection must be replaced by
// a software encoder the container actually accepts: WebM only takes
// VP8/VP9/AV1, OGV only Theora/VP8, raw M1V only MPEG-1 and AMV only AMV.
QString containerSoftwareVideoCodec(const QString &container) {
  const QString c = container.toLower();
  if (c == "webm")
    return QStringLiteral("libvpx-vp9");
  if (c == "ogv")
    return QStringLiteral("libtheora");
  if (c == "m1v")
    return QStringLiteral("mpeg1video");
  if (c == "amv")
    return QStringLiteral("amv");
  if (c == "rm" || c == "rmvb")
    return QStringLiteral("rv10");
  if (c == "mpg" || c == "vob")
    return QStringLiteral("mpeg2video");
  if (c == "wmv" || c == "asf")
    return QStringLiteral("wmv2");
  if (c == "mxf")
    return QStringLiteral("mpeg2video");
  return QStringLiteral("libx264");
}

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

QString defaultSubtitleFontForLanguage(const QString &language) {
  const QString lang = language.trimmed().toLower();
  if (lang == "chi" || lang == "zho" || lang == "zh" || lang.startsWith("zh-") || lang.startsWith("zh_") ||
      lang == "chs" || lang == "cht")
    return QStringLiteral("Noto Sans CJK SC");
  if (lang == "jpn" || lang == "ja" || lang == "jp")
    return QStringLiteral("Noto Sans CJK JP");
  if (lang == "kor" || lang == "ko" || lang == "kr")
    return QStringLiteral("Noto Sans CJK KR");
  return QStringLiteral("DejaVu Sans");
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

// Characters that must never appear in an image2 output template: `%` is a
// printf directive, separators escape the output directory and control
// characters break the path.  Everything is folded to `_` in place.
QString sanitizeBatchPrefix(QString prefix) {
  prefix = prefix.trimmed();
  if (prefix.isEmpty())
    return QStringLiteral("frame");
  QString out;
  out.reserve(prefix.size());
  for (const QChar ch : prefix) {
    if (ch == QLatin1Char('%') || ch == QLatin1Char('/') || ch == QLatin1Char('\\') || ch == QLatin1Char(':') ||
        ch == QLatin1Char('*') || ch == QLatin1Char('?') || ch == QLatin1Char('"') || ch == QLatin1Char('<') ||
        ch == QLatin1Char('>') || ch == QLatin1Char('|') || ch.category() == QChar::Other_Control) {
      out += QLatin1Char('_');
    } else {
      out += ch;
    }
  }
  // `..` or a leading dot would let the template escape outputDir or create a
  // hidden file; strip both after the character folding above.
  out.replace(QStringLiteral(".."), QStringLiteral("__"));
  while (out.startsWith(QLatin1Char('.')))
    out.remove(0, 1);
  if (out.isEmpty())
    out = QStringLiteral("frame");
  return out;
}

// POSIX shell single-quote escaping: `'` -> `'\''`.  Quoting every argument
// keeps `$(...)`, backticks, quotes and `-vf scale='…'` graphs intact when the
// copied command is pasted into a shell.
QString shellQuotePosix(const QString &arg) {
  if (arg.isEmpty())
    return QStringLiteral("''");
  static const QString safe =
      QStringLiteral("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_@%+=:,./-");
  bool needsQuotes = false;
  for (const QChar ch : arg) {
    if (!safe.contains(ch)) {
      needsQuotes = true;
      break;
    }
  }
  if (!needsQuotes)
    return arg;
  QString quoted = QStringLiteral("'");
  for (const QChar ch : arg) {
    if (ch == QLatin1Char('\'')) {
      quoted += QStringLiteral("'\\''");
    } else {
      quoted += ch;
    }
  }
  quoted += QLatin1Char('\'');
  return quoted;
}

// cmd.exe has no equivalent of POSIX single quotes: wrap in double quotes and
// escape embedded quotes for the CRT/ffmpeg argument parser.  `%VAR%` expands
// even inside double quotes; there is no portable escape, so this is the best
// interactive-command text available (the actual encode never goes through a
// shell at all).
QString shellQuoteWindows(const QString &arg) {
  if (arg.isEmpty())
    return QStringLiteral("\"\"");
  static const QString safe = QStringLiteral("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_@+=:,./-");
  bool needsQuotes = false;
  for (const QChar ch : arg) {
    if (!safe.contains(ch)) {
      needsQuotes = true;
      break;
    }
  }
  if (!needsQuotes)
    return arg;
  QString quoted = arg;
  quoted.replace(QLatin1Char('"'), QStringLiteral("\\\""));
  return QLatin1Char('"') + quoted + QLatin1Char('"');
}

QString shellQuoteArgument(const QString &arg) {
#if defined(Q_OS_WIN)
  return shellQuoteWindows(arg);
#else
  return shellQuotePosix(arg);
#endif
}

// Pixel formats whose encoders reject odd frame dimensions.  The explicit
// `pix_fmt` on the command line is what makes an odd scale/crop fail, so only
// those selections justify appending an even-alignment scale.
bool pixFmtNeedsEvenDimensions(const QString &pixFmt) {
  static const QSet<QString> evenOnly{
      QStringLiteral("yuv420p"),     QStringLiteral("yuvj420p"),    QStringLiteral("yuv422p"),
      QStringLiteral("yuv420p10le"), QStringLiteral("yuv422p10le"), QStringLiteral("yuv411p"),
      QStringLiteral("yuv410p"),     QStringLiteral("nv12"),        QStringLiteral("nv21"),
      QStringLiteral("p010le"),      QStringLiteral("p012le"),      QStringLiteral("p010be")};
  return evenOnly.contains(pixFmt);
}

// Hardware encoders that reject odd dimensions but do not run an internal
// VA-API-style alignment pass.  VA-API/Vulkan are excluded because the current
// pipeline lets them align/pad internally (covered by tst_hw_params).
bool hwEncoderNeedsEvenDimensions(const QString &videoCodec) {
  return videoCodec.endsWith(QStringLiteral("_nvenc")) || videoCodec.endsWith(QStringLiteral("_qsv")) ||
         videoCodec.endsWith(QStringLiteral("_amf")) || videoCodec.endsWith(QStringLiteral("_videotoolbox")) ||
         videoCodec.endsWith(QStringLiteral("_vulkan"));
}

// Software encoders whose *automatic* pixel format is a subsampled YUV layout
// (yuv420p/422p/…) and therefore rejects odd dimensions.  RGB-only retro
// codecs (qtrle, rpza, zmbv, flashsv, …) accept 1x1 and must keep it.
bool codecAutoPixFmtNeedsEven(const QString &videoCodec) {
  static const QSet<QString> codecs{
      QStringLiteral("libx264"),    QStringLiteral("libx265"),    QStringLiteral("libsvtav1"),
      QStringLiteral("libaom-av1"), QStringLiteral("librav1e"),   QStringLiteral("libvpx-vp9"),
      QStringLiteral("libvpx"),     QStringLiteral("libtheora"),  QStringLiteral("libvvenc"),
      QStringLiteral("mpeg1video"), QStringLiteral("mpeg2video"), QStringLiteral("mpeg4"),
      QStringLiteral("msmpeg4"),    QStringLiteral("msmpeg4v2"),  QStringLiteral("wmv1"),
      QStringLiteral("wmv2"),       QStringLiteral("flv"),        QStringLiteral("h263"),
      QStringLiteral("h263p"),      QStringLiteral("rv10"),       QStringLiteral("rv20"),
      QStringLiteral("dnxhd"),      QStringLiteral("prores_ks"),  QStringLiteral("cfhd")};
  return codecs.contains(videoCodec);
}

QVariantMap makeOption(const QString &id, const QString &label) {
  QVariantMap m;
  m["id"] = id;
  m["label"] = label;
  m["uncommon"] = false;
  return m;
}

// Marks an option that still works but is legacy/niche enough that the UI
// should show a small "not recommended" badge next to it.
QVariantMap makeUncommonOption(const QString &id, const QString &label) {
  QVariantMap m = makeOption(id, label);
  m["uncommon"] = true;
  return m;
}

double parseRationalFps(const QString &rateStr) {
  const QStringList parts = rateStr.split('/');
  if (parts.size() == 2) {
    const double num = parts[0].toDouble();
    const double den = parts[1].toDouble();
    if (den > 0.0)
      return num / den;
  }
  return rateStr.toDouble();
}

QString sanitizeScaleAlgo(const QString &algo) {
  if (algo == "single_pixel")
    return QStringLiteral("neighbor");
  if (algo == "box_average")
    return QStringLiteral("area");
  static const QStringList valid = {QStringLiteral("lanczos"),  QStringLiteral("bicubic"), QStringLiteral("bilinear"),
                                    QStringLiteral("neighbor"), QStringLiteral("spline"),  QStringLiteral("area")};
  return valid.contains(algo) ? algo : QStringLiteral("lanczos");
}

// --- Classic / retro video encoder helpers --------------------------------
//
// These encoders predate modern rate-control APIs.  Their constraints are
// hard-coded by the bitstream formats themselves (macroblock alignment, fixed
// DV/H.261 frame geometries, RGB-only pixel formats), so the argument builder
// has to satisfy them before the user's "auto" settings reach FFmpeg.
bool isRetroVideoCodec(const QString &codec) {
  static const QStringList codecs = {QStringLiteral("cinepak"), QStringLiteral("msvideo1"), QStringLiteral("qtrle"),
                                     QStringLiteral("rpza"),    QStringLiteral("svq1"),     QStringLiteral("msmpeg4v2"),
                                     QStringLiteral("msmpeg4"), QStringLiteral("wmv1"),     QStringLiteral("h263"),
                                     QStringLiteral("h263p"),   QStringLiteral("zmbv"),     QStringLiteral("flashsv"),
                                     QStringLiteral("rv10"),    QStringLiteral("rv20"),     QStringLiteral("dvvideo"),
                                     QStringLiteral("h261"),    QStringLiteral("amv")};
  return codecs.contains(codec);
}

// True for lossless / fixed-quantizer encoders that expose neither a CRF nor
// a usable target bitrate.
bool isRetroFixedRateVideo(const QString &codec) {
  static const QStringList codecs = {QStringLiteral("cinepak"), QStringLiteral("msvideo1"), QStringLiteral("qtrle"),
                                     QStringLiteral("rpza"),    QStringLiteral("svq1"),     QStringLiteral("zmbv"),
                                     QStringLiteral("flashsv"), QStringLiteral("dvvideo"),  QStringLiteral("h261"),
                                     QStringLiteral("amv")};
  return codecs.contains(codec);
}

// Old MPEG-4 / H.263 / RealVideo encoders only accept a target bitrate.
bool isRetroBitrateOnlyVideo(const QString &codec) {
  static const QStringList codecs = {QStringLiteral("msmpeg4v2"), QStringLiteral("msmpeg4"), QStringLiteral("wmv1"),
                                     QStringLiteral("h263"),      QStringLiteral("h263p"),   QStringLiteral("rv10"),
                                     QStringLiteral("rv20")};
  return codecs.contains(codec);
}

struct RetroVideoTune {
  QVariantMap opts;
  QString pixFmt;
  QString fpsArg;
  QStringList filters;
  bool forcePixFmt = false;
};

// Align a requested dimension down to a macroblock boundary.  Dimensions the
// UI leaves at 0 ("keep source") are aligned by the appended scale filter.
RetroVideoTune tuneRetroVideo(const QString &codec, const QVariantMap &opts) {
  RetroVideoTune tune;
  tune.opts = opts;
  int w = opts.value("width", 0).toInt();
  int h = opts.value("height", 0).toInt();
  double fps = opts.value("fps", 0.0).toDouble();

  const auto alignDown = [](int value, int align) { return qMax(align, (value / align) * align); };
  const auto setFilter = [&tune](int align) {
    tune.filters << QStringLiteral("scale='max(%1,trunc(iw/%1)*%1)':'max(%1,trunc(ih/%1)*%1)'").arg(align);
  };

  if (codec == QStringLiteral("h261") || codec == QStringLiteral("h263")) {
    // H.261 and baseline H.263 only accept the standard picture formats
    // (QCIF/CIF/...).  CIF 352x288 is the common 3GP/MOV baseline and what the
    // UI hint advertises; the picture is re-scaled to it.
    w = 352;
    h = 288;
    if (fps <= 0.0)
      fps = 25.0;
    tune.pixFmt = QStringLiteral("yuv420p");
  } else if (codec == QStringLiteral("dvvideo")) {
    // DV is a fixed-format tape codec: NTSC 720x480@30000/1001 (4:1:1) or PAL
    // 720x576@25 (4:2:0).  Pick PAL when the user asked for 576 lines/25 fps,
    // otherwise default to NTSC.
    const bool pal = (h == 576) || (h <= 0 && fps > 24.5 && fps < 25.5);
    if (pal) {
      w = 720;
      h = 576;
      fps = 25.0;
      tune.pixFmt = QStringLiteral("yuv420p");
    } else {
      w = 720;
      h = 480;
      tune.fpsArg = QStringLiteral("30000/1001");
      tune.pixFmt = QStringLiteral("yuv411p");
    }
    tune.forcePixFmt = true;
  } else if (codec == QStringLiteral("h263p") || codec == QStringLiteral("rv10") || codec == QStringLiteral("rv20")) {
    // H.263+ and RealVideo are 16x16-macroblock codecs.  H.263 tops out at
    // 2048x1152.  FFmpeg's RealVideo encoder writes 64 kB *packets*, which the
    // default 4000k target exceeds at 1280x720 ("Muxing packets larger than
    // 64 kB"), so RealVideo is capped at 1280x720 for low bitrates and at
    // 960x544 (largest 16-aligned frame that fits the packet limit) for the
    // default/high bitrates.
    const bool realVideo = codec != QStringLiteral("h263p");
    const int targetKbps = opts.value("videoBitrateKbps", 4000).toInt();
    const bool realVideoHighBitrate = realVideo && targetKbps > 2000;
    const int maxW = realVideo ? (realVideoHighBitrate ? 960 : 1280) : 2048;
    const int maxH = realVideo ? (realVideoHighBitrate ? 544 : 720) : 1152;
    if (w > maxW || h > maxH) {
      double factor = 1.0;
      if (w > 0)
        factor = qMin(factor, static_cast<double>(maxW) / w);
      if (h > 0)
        factor = qMin(factor, static_cast<double>(maxH) / h);
      if (w > 0)
        w = static_cast<int>(w * factor);
      if (h > 0)
        h = static_cast<int>(h * factor);
    }
    if (w > 0)
      w = alignDown(w, 16);
    if (h > 0)
      h = alignDown(h, 16);
    if (w <= 0 || h <= 0) {
      // No explicit target: cap the source while preserving its aspect ratio,
      // then align the result to the 16x16 macroblock grid.
      tune.filters
          << QStringLiteral("scale='min(%1,iw)':'min(%2,ih)':force_original_aspect_ratio=decrease").arg(maxW).arg(maxH);
      setFilter(16);
    }
    tune.pixFmt = QStringLiteral("yuv420p");
  } else if (codec == QStringLiteral("svq1")) {
    // SVQ1's only supported format is 4:1:0, so both dimensions need /4.
    // Its bit writer also aborts above roughly 3200x1800; stay at the 2K
    // boundary to keep 4K sources exportable instead of crashing FFmpeg.
    constexpr int maxW = 2560;
    constexpr int maxH = 1440;
    if (w > maxW || h > maxH) {
      double factor = 1.0;
      if (w > 0)
        factor = qMin(factor, static_cast<double>(maxW) / w);
      if (h > 0)
        factor = qMin(factor, static_cast<double>(maxH) / h);
      if (w > 0)
        w = static_cast<int>(w * factor);
      if (h > 0)
        h = static_cast<int>(h * factor);
    }
    if (w > 0)
      w = alignDown(w, 4);
    if (h > 0)
      h = alignDown(h, 4);
    if (w <= 0 || h <= 0) {
      tune.filters
          << QStringLiteral("scale='min(%1,iw)':'min(%2,ih)':force_original_aspect_ratio=decrease").arg(maxW).arg(maxH);
      setFilter(4);
    }
    tune.pixFmt = QStringLiteral("yuv410p");
  } else if (codec == QStringLiteral("amv")) {
    // AMV's encoder is a 16x16-block H.263 variant and the muxer derives the
    // ADPCM block size from the frame rate (22050/25 = 882 samples).  Pin both
    // so the fixed audio block size always matches a usable picture format.
    if (w > 0)
      w = alignDown(w, 16);
    if (h > 0)
      h = alignDown(h, 16);
    if (w <= 0 || h <= 0)
      setFilter(16);
    fps = 25.0;
    tune.pixFmt = QStringLiteral("yuvj420p");
  } else if (codec == QStringLiteral("msmpeg4v2") || codec == QStringLiteral("msmpeg4") ||
             codec == QStringLiteral("wmv1")) {
    if (w > 0)
      w = alignDown(w, 2);
    if (h > 0)
      h = alignDown(h, 2);
    if (w <= 0 || h <= 0)
      setFilter(2);
    tune.pixFmt = QStringLiteral("yuv420p");
  } else if (codec == QStringLiteral("cinepak") || codec == QStringLiteral("msvideo1")) {
    // Both encoders process 4x4 blocks and reject other frame sizes.
    if (w > 0)
      w = alignDown(w, 4);
    if (h > 0)
      h = alignDown(h, 4);
    if (w <= 0 || h <= 0)
      setFilter(4);
    tune.pixFmt = codec == QStringLiteral("cinepak") ? QStringLiteral("rgb24") : QStringLiteral("rgb555le");
  } else if (codec == QStringLiteral("qtrle")) {
    tune.pixFmt = QStringLiteral("rgb24");
  } else if (codec == QStringLiteral("rpza")) {
    // RPZA stores 16-bit RGB.  FFmpeg accepts RGB555BE input and converts to
    // the encoder's native byte order, matching QuickTime's reference files.
    tune.pixFmt = QStringLiteral("rgb555be");
  } else if (codec == QStringLiteral("zmbv")) {
    tune.pixFmt = QStringLiteral("bgr0");
  } else if (codec == QStringLiteral("flashsv")) {
    tune.pixFmt = QStringLiteral("bgr24");
  }

  if (w != opts.value("width", 0).toInt())
    tune.opts[QStringLiteral("width")] = w;
  if (h != opts.value("height", 0).toInt())
    tune.opts[QStringLiteral("height")] = h;
  if (!qFuzzyCompare(fps, opts.value("fps", 0.0).toDouble())) {
    tune.opts[QStringLiteral("fps")] = fps;
  }
  return tune;
}

bool isProcessAlive(qint64 pid) {
  if (pid <= 0)
    return false;
#if defined(Q_OS_WIN)
  HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, static_cast<DWORD>(pid));
  if (!h) {
    return GetLastError() == ERROR_ACCESS_DENIED;
  }
  DWORD code = 0;
  const BOOL ok = GetExitCodeProcess(h, &code);
  CloseHandle(h);
  return ok && code == STILL_ACTIVE;
#else
  return ::kill(static_cast<pid_t>(pid), 0) == 0 || errno == EPERM;
#endif
}

} // namespace

FFmpegService::FFmpegService(QObject *parent) : QObject(parent) {
  m_audioEngine = new AudioPreviewEngine(this);
  connect(m_audioEngine, &AudioPreviewEngine::activeChanged, this, &FFmpegService::liveMixActiveChanged);
  // Without this forwarding the live-mix error signal is dangling and a
  // failed mix (bad filter, missing device) is completely silent in the UI.
  connect(m_audioEngine, &AudioPreviewEngine::errorOccurred, this, [this](const QString &message) {
    const QString reason = message.trimmed().isEmpty() ? QStringLiteral("live mix audio failed") : message.trimmed();
    appendLog(QStringLiteral("\n[live-mix] %1\n").arg(reason));
    emit liveMixError(reason);
  });
  cleanupStaleTempFiles();
}

FFmpegService::~FFmpegService() {
  if (m_process && m_process->state() != QProcess::NotRunning) {
    m_process->kill();
    m_process->waitForFinished(1000);
  }
  stopLiveMixAudio();
  cancelCompatProxy();
  cancelPreview();
  for (const QString &copy : std::as_const(m_burnSubtitleCopies)) {
    if (!copy.isEmpty())
      QFile::remove(copy);
  }
  m_burnSubtitleCopies.clear();
  cleanupTempFiles();
}

bool FFmpegService::liveMixActive() const { return m_audioEngine && m_audioEngine->active(); }

void FFmpegService::cleanupTempFiles() {
  QStringList remaining;
  for (const QString &p : m_tempFiles) {
    if (!p.isEmpty() && QFileInfo::exists(p)) {
      if (!QFile::remove(p)) {
        remaining << p;
      }
    }
  }
  m_tempFiles = remaining;
}

void FFmpegService::cleanupStaleTempFiles() {
  const QDir tempDir = QDir::temp();
  const QStringList filters = {
      QStringLiteral("ffchan_compat_*"),
      QStringLiteral("ffchan_poster_*"),
      QStringLiteral("ffchan_preview_*"),
      QStringLiteral("ffchan_sub_*"),
  };
  const QFileInfoList entries = tempDir.entryInfoList(filters, QDir::Files | QDir::NoSymLinks);
  if (entries.isEmpty())
    return;

  static const QRegularExpression pidRe(QStringLiteral("^ffchan_(?:compat|poster|preview|sub)_(\\d+)_\\d+\\..+$"));
  static const QRegularExpression legacyRe(QStringLiteral("^ffchan_(?:compat|poster|preview|sub)_\\d+\\..+$"));
  const qint64 selfPid = QCoreApplication::applicationPid();
  const QDateTime now = QDateTime::currentDateTimeUtc();

  for (const QFileInfo &fi : entries) {
    const QString name = fi.fileName();
    const QRegularExpressionMatch m = pidRe.match(name);
    if (m.hasMatch()) {
      bool ok = false;
      const qint64 pid = m.captured(1).toLongLong(&ok);
      if (ok && pid != selfPid && !isProcessAlive(pid)) {
        QFile::remove(fi.absoluteFilePath());
      }
    } else if (legacyRe.match(name).hasMatch()) {
      if (fi.lastModified().toUTC().secsTo(now) > 3600) {
        QFile::remove(fi.absoluteFilePath());
      }
    }
  }
}

QString FFmpegService::bundledFfmpegPath() const {
#if defined(Q_OS_WIN)
  const QString ffName = QStringLiteral("ffmpeg.exe");
#else
  const QString ffName = QStringLiteral("ffmpeg");
#endif
  const QString appDir = QCoreApplication::applicationDirPath();
  QStringList dirs{
      QDir(appDir).filePath(QStringLiteral("ffmpeg")),
      appDir,
      QDir(appDir).filePath(QStringLiteral("bin")),
      QDir(appDir).filePath(QStringLiteral("ffmpeg/bin")),
  };
  // Portable extras: an ffmpeg/ folder next to the .AppImage (or the AppImage
  // itself) lets users swap in their own build without repacking the image.
  const QString appImageDir = AppPaths::appImageDirectory();
  if (!appImageDir.isEmpty()) {
    dirs << QDir(appImageDir).filePath(QStringLiteral("ffmpeg")) << appImageDir;
  }
  for (const QString &dir : dirs) {
    const QString candidate = QDir(dir).filePath(ffName);
    const QFileInfo fi(candidate);
    if (fi.exists() && fi.isFile() &&
#if defined(Q_OS_WIN)
        true
#else
        fi.isExecutable()
#endif
    ) {
      return fi.absoluteFilePath();
    }
  }
  return QString();
}

QString FFmpegService::stageBurnSubtitle(const QString &subtitlePath) const {
  if (subtitlePath.isEmpty())
    return QString();
  const bool hostile = subtitlePath.contains(QLatin1Char('\'')) || subtitlePath.contains(QLatin1Char('\n')) ||
                       subtitlePath.contains(QLatin1Char('\r'));
  // Ordinary names are escaped in place: no temp copy, no surprises when the
  // user inspects the generated command.
  if (!hostile)
    return subtitlePath;

  const auto cached = m_burnSubtitleCopies.constFind(subtitlePath);
  if (cached != m_burnSubtitleCopies.constEnd() && QFileInfo::exists(cached.value())) {
    return cached.value();
  }

  QString ext = QFileInfo(subtitlePath).suffix().toLower();
  if (ext.isEmpty() || !ext.contains(QRegularExpression(QStringLiteral("^[a-z0-9]+$")))) {
    ext = QStringLiteral("srt");
  }
  QString staged = QDir::temp().filePath(
      QStringLiteral("ffchan_sub_%1_%2.%3").arg(QCoreApplication::applicationPid()).arg(++m_subtitleCopySeq).arg(ext));
  if (!QFile::copy(subtitlePath, staged)) {
    // Last resort: keep the (imperfectly escaped) original path so the user
    // gets a plain "unable to open" error rather than silence.
    return subtitlePath;
  }
  m_burnSubtitleCopies.insert(subtitlePath, staged);
  return staged;
}

QString FFmpegService::validatedConfiguredFfmpeg() const {
  const QString configured = getSetting(QStringLiteral("ffmpeg-path")).trimmed();
  if (configured.isEmpty())
    return QString();

  QString candidate = configured;
  // A bare command name is resolved through PATH, exactly like the OS would.
  if (!candidate.contains(QLatin1Char('/')) && !candidate.contains(QLatin1Char('\\'))) {
    candidate = QStandardPaths::findExecutable(candidate);
    if (candidate.isEmpty())
      return QString();
  }
  const QFileInfo info(candidate);
  if (!info.exists() || !info.isFile())
    return QString();
#if !defined(Q_OS_WIN)
  // On Windows executability is implied by the extension/writable ACL.
  if (!info.isExecutable())
    return QString();
#endif

  const QString canonical = info.canonicalFilePath();
  // `-version` is the canonical FFmpeg probe (`--version` is rejected with
  // exit code 8).  Cache the verdict by path+size+mtime so ffmpegPath() stays
  // cheap even though refreshVersion() consults it many times.
  const QString key = canonical + QLatin1Char('|') + QString::number(info.size()) + QLatin1Char('|') +
                      QString::number(info.lastModified().toMSecsSinceEpoch());
  if (key == m_configuredFfmpegProbeKey) {
    return m_configuredFfmpegProbeOk ? canonical : QString();
  }

  QProcess probe;
  probe.start(canonical, QStringList() << QStringLiteral("-version"));
  bool ok = probe.waitForFinished(1500) && probe.exitCode() == 0;
  if (ok) {
    ok = QString::fromUtf8(probe.readAllStandardOutput())
             .contains(QStringLiteral("ffmpeg version"), Qt::CaseInsensitive);
  }
  m_configuredFfmpegProbeKey = key;
  m_configuredFfmpegProbeOk = ok;
  return ok ? canonical : QString();
}

QString FFmpegService::ffmpegPath() const {
  // 1) Prefer the FFmpeg shipped with the app unless the user explicitly
  //    disabled it (ffmpeg/use-bundled=false) or wants a custom path.
  if (getSetting(QStringLiteral("ffmpeg/use-bundled"), QStringLiteral("true")) != QStringLiteral("false")) {
    QString bundled = bundledFfmpegPath();
    if (!bundled.isEmpty())
      return bundled;
  }
  // 2) User-configured path, but only when it is actually a runnable FFmpeg;
  //    a stale/deleted/permission-denied setting must fall back instead of
  //    turning every probe and encode into a failure.
  QString configured = validatedConfiguredFfmpeg();
  if (!configured.isEmpty())
    return configured;
  // 3) System PATH.
  const QString found = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
  return found.isEmpty() ? QStringLiteral("ffmpeg") : found;
}

QString FFmpegService::ffprobePath() const {
  const QString ff = ffmpegPath();
  QFileInfo ffInfo(ff);
  if (ffInfo.isAbsolute()) {
    QString suffix = ffInfo.suffix();
    QString probeName = suffix.isEmpty() ? QStringLiteral("ffprobe") : QStringLiteral("ffprobe.%1").arg(suffix);
    QString candidate = ffInfo.dir().filePath(probeName);
    if (QFileInfo::exists(candidate)) {
      return candidate;
    }
  }
  // Bundled apps always ship ffprobe next to ffmpeg; use it even if the
  // configured path above is a bare command name.
  const QString bundled = bundledFfmpegPath();
  if (!bundled.isEmpty()) {
    const QFileInfo bi(bundled);
    const QString probeName =
        bi.suffix().isEmpty() ? QStringLiteral("ffprobe") : QStringLiteral("ffprobe.%1").arg(bi.suffix());
    const QString candidate = bi.dir().filePath(probeName);
    if (QFileInfo::exists(candidate))
      return candidate;
  }
  const QString found = QStandardPaths::findExecutable(QStringLiteral("ffprobe"));
  return found.isEmpty() ? QStringLiteral("ffprobe") : found;
}

void FFmpegService::clearCapabilityCache() {
  const bool changed = !m_availableEncoders.isEmpty() || !m_hwEncoders.isEmpty() || !m_availableHwApis.isEmpty() ||
                       m_apvInputAvailable || m_apvOutputAvailable || m_subtitlesFilterAvailable;
  m_availableEncoders.clear();
  m_hwEncoders.clear();
  m_availableHwApis.clear();
  m_apvInputAvailable = false;
  m_apvOutputAvailable = false;
  m_subtitlesFilterAvailable = false;
  if (changed)
    emit hwEncodersChanged();
}

void FFmpegService::refreshVersion() {
  QProcess proc;
  proc.start(ffmpegPath(), QStringList() << QStringLiteral("-version"));
  if (!proc.waitForFinished(1500) || proc.exitCode() != 0) {
    // A failed `-version` means every cached capability belongs to the old
    // binary (or to a build that no longer exists): never keep advertising
    // encoders/hardware the current FFmpeg cannot actually run.
    if (!m_ffmpegVersion.isEmpty()) {
      m_ffmpegVersion.clear();
      emit ffmpegVersionChanged();
    }
    clearCapabilityCache();
    return;
  }

  const QString firstLine = QString::fromUtf8(proc.readAllStandardOutput()).section('\n', 0, 0).trimmed();
  if (firstLine != m_ffmpegVersion) {
    m_ffmpegVersion = firstLine;
    emit ffmpegVersionChanged();
  }

  // 1. Detect ACTUAL GPU vendors on this machine (so AMD users never see CUDA/NVENC!)
  QStringList vendors;
#if defined(Q_OS_MAC)
  vendors << QStringLiteral("Apple");
#elif defined(Q_OS_WIN)
  {
    // Native Windows DXGI enumeration (<1ms, zero subprocesses, skips software renderer!)
    IDXGIFactory1 *factory = nullptr;
    if (SUCCEEDED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), reinterpret_cast<void **>(&factory))) && factory) {
      IDXGIAdapter1 *adapter = nullptr;
      for (UINT i = 0; factory->EnumAdapters1(i, &adapter) != DXGI_ERROR_NOT_FOUND; ++i) {
        DXGI_ADAPTER_DESC1 desc{};
        if (SUCCEEDED(adapter->GetDesc1(&desc)) && !(desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) {
          if (desc.VendorId == 0x1002 && !vendors.contains(QStringLiteral("AMD")))
            vendors << QStringLiteral("AMD");
          else if (desc.VendorId == 0x10DE && !vendors.contains(QStringLiteral("NVIDIA")))
            vendors << QStringLiteral("NVIDIA");
          else if (desc.VendorId == 0x8086 && !vendors.contains(QStringLiteral("Intel")))
            vendors << QStringLiteral("Intel");
        }
        adapter->Release();
      }
      factory->Release();
    }
  }
#else
  {
    QDir drmDir(QStringLiteral("/sys/class/drm"));
    const QStringList cards =
        drmDir.entryList(QStringList() << QStringLiteral("card*"), QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &card : cards) {
      if (card.contains('-'))
        continue; // skip connector entries like card1-DP-1
      QFile vf(drmDir.filePath(card + QStringLiteral("/device/vendor")));
      if (vf.open(QIODevice::ReadOnly)) {
        const QString hex = QString::fromUtf8(vf.readAll()).trimmed().toLower();
        if (hex == QStringLiteral("0x1002") && !vendors.contains(QStringLiteral("AMD")))
          vendors << QStringLiteral("AMD");
        else if (hex == QStringLiteral("0x10de") && !vendors.contains(QStringLiteral("NVIDIA")))
          vendors << QStringLiteral("NVIDIA");
        else if (hex == QStringLiteral("0x8086") && !vendors.contains(QStringLiteral("Intel")))
          vendors << QStringLiteral("Intel");
      }
    }
  }
#endif
  m_gpuVendors = vendors;

  // 2. Query FFmpeg compiled hwaccels and encoders
  QString hwaccelsOut;
  {
    QProcess hwProc;
    hwProc.start(ffmpegPath(), QStringList() << QStringLiteral("-hide_banner") << QStringLiteral("-hwaccels"));
    if (hwProc.waitForFinished(1500) && hwProc.exitCode() == 0) {
      hwaccelsOut = QString::fromUtf8(hwProc.readAllStandardOutput());
    }
  }
  QString encodersOut;
  {
    QProcess encProc;
    encProc.start(ffmpegPath(), QStringList() << QStringLiteral("-hide_banner") << QStringLiteral("-encoders"));
    if (encProc.waitForFinished(1500) && encProc.exitCode() == 0) {
      encodersOut = QString::fromUtf8(encProc.readAllStandardOutput());
    }
  }

  const bool hasAmd = vendors.contains(QStringLiteral("AMD"));
  const bool hasNvidia = vendors.contains(QStringLiteral("NVIDIA"));
  const bool hasIntel = vendors.contains(QStringLiteral("Intel"));
  const bool unknownGpu = vendors.isEmpty();

  const QString vaDev = getSetting("ffmpeg/vaapi-device", "/dev/dri/renderD128");
  const QString effectiveVaDev = vaDev.isEmpty() ? QStringLiteral("/dev/dri/renderD128") : vaDev;

  auto probeEncoder = [&](const QString &enc) -> bool {
    if (!encodersOut.contains(QStringLiteral(" ") + enc + QStringLiteral(" ")))
      return false;
    QStringList args;
    args << QStringLiteral("-hide_banner") << QStringLiteral("-v") << QStringLiteral("error");
    if (enc.endsWith(QStringLiteral("_vaapi"))) {
      if (!QFileInfo::exists(effectiveVaDev))
        return false;
      args << QStringLiteral("-vaapi_device") << effectiveVaDev << QStringLiteral("-f") << QStringLiteral("lavfi")
           << QStringLiteral("-i") << QStringLiteral("color=black:s=256x256:d=0.05") << QStringLiteral("-vf")
           << QStringLiteral("format=nv12,hwupload");
    } else {
      args << QStringLiteral("-f") << QStringLiteral("lavfi") << QStringLiteral("-i")
           << QStringLiteral("color=black:s=256x256:d=0.05");
      if (enc.endsWith(QStringLiteral("_amf")) || enc.endsWith(QStringLiteral("_qsv")) ||
          enc.endsWith(QStringLiteral("_nvenc"))) {
        args << QStringLiteral("-pix_fmt") << QStringLiteral("nv12");
      }
    }
    args << QStringLiteral("-c:v") << enc << QStringLiteral("-f") << QStringLiteral("null") << QStringLiteral("-");
    QProcess p;
    p.start(ffmpegPath(), args);
    return p.waitForFinished(2500) && p.exitCode() == 0;
  };

  QStringList candidates;
  QStringList apis;
#if defined(Q_OS_MAC)
  apis << QStringLiteral("videotoolbox");
  candidates << QStringLiteral("h264_videotoolbox") << QStringLiteral("hevc_videotoolbox");
#elif defined(Q_OS_WIN)
  if (hasAmd || unknownGpu) {
    candidates << QStringLiteral("h264_amf") << QStringLiteral("hevc_amf") << QStringLiteral("av1_amf");
  }
  if (hasNvidia || unknownGpu) {
    candidates << QStringLiteral("h264_nvenc") << QStringLiteral("hevc_nvenc") << QStringLiteral("av1_nvenc");
  }
  if (hasIntel || unknownGpu) {
    candidates << QStringLiteral("h264_qsv") << QStringLiteral("hevc_qsv") << QStringLiteral("av1_qsv")
               << QStringLiteral("vp9_qsv");
  }
#else
  if ((hasAmd || hasIntel || unknownGpu) && hwaccelsOut.contains(QStringLiteral("vaapi")) &&
      QFileInfo::exists(effectiveVaDev)) {
    apis << QStringLiteral("vaapi");
    candidates << QStringLiteral("h264_vaapi") << QStringLiteral("hevc_vaapi") << QStringLiteral("av1_vaapi")
               << QStringLiteral("vp9_vaapi");
  }
  if (hasAmd && hwaccelsOut.contains(QStringLiteral("amf"))) {
    candidates << QStringLiteral("h264_amf") << QStringLiteral("hevc_amf") << QStringLiteral("av1_amf");
  }
  if (hasNvidia && hwaccelsOut.contains(QStringLiteral("cuda"))) {
    apis << QStringLiteral("cuda");
    candidates << QStringLiteral("h264_nvenc") << QStringLiteral("hevc_nvenc") << QStringLiteral("av1_nvenc");
  }
  if (hasIntel && hwaccelsOut.contains(QStringLiteral("qsv"))) {
    apis << QStringLiteral("qsv");
    candidates << QStringLiteral("h264_qsv") << QStringLiteral("hevc_qsv") << QStringLiteral("av1_qsv")
               << QStringLiteral("vp9_qsv");
  }
  // NOTE: Vulkan Video is decode-only in practice; there is no verified
  // Vulkan encoder here. Exposing it in the hardware-encode API list made the
  // UI claim hardware encoding while silently falling back to CPU.
#endif

  QStringList detected;
  for (const QString &enc : candidates) {
    if (probeEncoder(enc)) {
      detected << enc;
    }
  }

  // Expose ONLY APIs verified to have working hardware encoders (or D3D11VA decode on Windows)
  auto hasSuffix = [&](const QString &suf) {
    for (const QString &e : detected)
      if (e.endsWith(suf))
        return true;
    return false;
  };
#if defined(Q_OS_WIN)
  if (hasSuffix(QStringLiteral("_amf")))
    apis << QStringLiteral("amf");
  if (hasSuffix(QStringLiteral("_nvenc")))
    apis << QStringLiteral("cuda");
  if (hasSuffix(QStringLiteral("_qsv")))
    apis << QStringLiteral("qsv");
  if (hwaccelsOut.contains(QStringLiteral("d3d11va")))
    apis << QStringLiteral("d3d11va");
#else
  if (hasSuffix(QStringLiteral("_amf")) && !apis.contains(QStringLiteral("amf"))) {
    apis << QStringLiteral("amf");
  }
#endif

  // Cache the complete encoder list so the UI never advertises an encoder the
  // local FFmpeg build did not compile in (e.g. Ubuntu omits libopencore_amrnb).
  m_availableEncoders.clear();
  {
    QProcess encProc;
    encProc.start(ffmpegPath(), QStringList() << QStringLiteral("-hide_banner") << QStringLiteral("-encoders"));
    if (encProc.waitForFinished(2500) && encProc.exitCode() == 0) {
      const QStringList lines = QString::fromUtf8(encProc.readAllStandardOutput()).split(QLatin1Char('\n'));
      for (const QString &line : lines) {
        const QStringList parts = line.simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (parts.size() < 2 || parts.first().size() != 6)
          continue;
        const QChar kind = parts.first().at(0);
        if (kind != QLatin1Char('V') && kind != QLatin1Char('A') && kind != QLatin1Char('S'))
          continue;
        m_availableEncoders.insert(parts.at(1));
      }
    }
  }

  // APV is capability-gated: hide import/export unless the local FFmpeg has
  // the APV decoder / a working APV encoder (currently apv_vulkan only).
  m_apvInputAvailable = false;
  {
    QProcess decProc;
    decProc.start(ffmpegPath(), QStringList() << QStringLiteral("-hide_banner") << QStringLiteral("-decoders"));
    if (decProc.waitForFinished(2500) && decProc.exitCode() == 0) {
      const QStringList lines = QString::fromUtf8(decProc.readAllStandardOutput()).split(QLatin1Char('\n'));
      for (const QString &line : lines) {
        const QStringList parts = line.simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (parts.size() >= 2 && parts.first().size() == 6 &&
            (parts.first().at(0) == QLatin1Char('V') || parts.first().at(0) == QLatin1Char('A') ||
             parts.first().at(0) == QLatin1Char('S')) &&
            parts.at(1) == QStringLiteral("apv")) {
          m_apvInputAvailable = true;
          break;
        }
      }
    }
  }

  m_apvOutputAvailable = false;
  if (m_availableEncoders.contains(QStringLiteral("apv_vulkan"))) {
    QProcess apvProc;
    apvProc.start(ffmpegPath(), QStringList()
                                    << QStringLiteral("-hide_banner") << QStringLiteral("-v") << QStringLiteral("error")
                                    << QStringLiteral("-init_hw_device") << QStringLiteral("vulkan")
                                    << QStringLiteral("-f") << QStringLiteral("lavfi") << QStringLiteral("-i")
                                    << QStringLiteral("color=black:s=64x64:d=0.05")
                                    // APV only accepts 4:2:2 10-bit; uploading nv12
                                    // fails with "Unsupported sw_format nv12 for APV".
                                    << QStringLiteral("-vf") << QStringLiteral("format=yuv422p10le,hwupload")
                                    << QStringLiteral("-c:v") << QStringLiteral("apv_vulkan") << QStringLiteral("-f")
                                    << QStringLiteral("null") << QStringLiteral("-"));
    m_apvOutputAvailable = apvProc.waitForFinished(5000) && apvProc.exitCode() == 0;
  }

  // Burn-in subtitles need the libass-backed `subtitles` filter.  Distro
  // builds without --enable-libass reject the whole graph at encode time, so
  // probe it up-front and let the UI hide the burn mode (soft subs remain).
  m_subtitlesFilterAvailable = false;
  {
    QProcess filtersProc;
    filtersProc.start(ffmpegPath(), QStringList() << QStringLiteral("-hide_banner") << QStringLiteral("-filters"));
    if (filtersProc.waitForFinished(2500) && filtersProc.exitCode() == 0) {
      const QStringList lines = QString::fromUtf8(filtersProc.readAllStandardOutput()).split(QLatin1Char('\n'));
      for (const QString &line : lines) {
        const QStringList parts = line.simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (parts.size() >= 2 && parts.at(1) == QStringLiteral("subtitles")) {
          m_subtitlesFilterAvailable = true;
          break;
        }
      }
    }
  }

  m_availableHwApis = apis;
  m_hwEncoders = detected;
  emit hwEncodersChanged();
}

QVariantList FFmpegService::hwAccelModes() const {
  QVariantList list;
  list << makeOption("auto", "Auto · best available hardware API");
  for (const QString &api : m_availableHwApis) {
    if (api == "vaapi")
      list << makeOption("vaapi", "VA-API · AMD / Intel");
    else if (api == "amf")
      list << makeOption("amf", "AMD AMF");
    else if (api == "cuda")
      list << makeOption("cuda", "NVIDIA CUDA / NVENC");
    else if (api == "qsv")
      list << makeOption("qsv", "Intel QuickSync · QSV");
    else if (api == "d3d11va")
      list << makeOption("d3d11va", "Direct3D 11 · Windows");
    else if (api == "videotoolbox")
      list << makeOption("videotoolbox", "Apple VideoToolbox");
  }
  return list;
}

QString FFmpegService::activeHwApi() const {
  QString pref = getSetting("ffmpeg/hwaccel", "auto");
  // "none" is an explicit opt-out, not "unset": it must disable hardware
  // encoding entirely instead of falling through to the auto priority list.
  if (pref == QStringLiteral("none"))
    return QString();
  if (!pref.isEmpty() && pref != "auto" && m_availableHwApis.contains(pref)) {
    return pref;
  }
  // Auto-select best working API on this machine
  static const QStringList priority = {
      QStringLiteral("vaapi"),        QStringLiteral("amf"),     QStringLiteral("cuda"),  QStringLiteral("qsv"),
      QStringLiteral("videotoolbox"), QStringLiteral("d3d11va"), QStringLiteral("vulkan")};
  for (const QString &api : priority) {
    if (m_availableHwApis.contains(api))
      return api;
  }
  return QString();
}

void FFmpegService::applyPlaybackHwDecode(bool enable) {
  if (!enable || !hwAccelAvailable()) {
    // Passing a non-matching token instructs Qt 6's FFmpeg backend to decode in software.
    qputenv("QT_FFMPEG_DECODING_HW_DEVICE_TYPES", "none");
    return;
  }
  const QString api = activeHwApi();
#if defined(Q_OS_WIN)
  if (api == QLatin1String("amf")) {
    qputenv("QT_FFMPEG_DECODING_HW_DEVICE_TYPES", "d3d11va,dxva2");
    return;
  }
#endif
  if (api == QLatin1String("vaapi") || api == QLatin1String("cuda") || api == QLatin1String("qsv") ||
      api == QLatin1String("d3d11va") || api == QLatin1String("videotoolbox") || api == QLatin1String("vulkan")) {
    qputenv("QT_FFMPEG_DECODING_HW_DEVICE_TYPES", api.toUtf8());
  } else {
    qunsetenv("QT_FFMPEG_DECODING_HW_DEVICE_TYPES");
  }
}

QString FFmpegService::resolveHwEncoder(const QString &videoCodec, const QString &apiOverride) const {
  if (videoCodec.isEmpty() || videoCodec == "none" || videoCodec == "copy")
    return videoCodec;
  const QString api = apiOverride.isEmpty() ? activeHwApi() : apiOverride;
  if (api.isEmpty())
    return videoCodec;

  QString family;
  if (videoCodec == "libx264" || videoCodec == "h264")
    family = QStringLiteral("h264");
  else if (videoCodec == "libx265" || videoCodec == "hevc")
    family = QStringLiteral("hevc");
  else if (videoCodec == "libsvtav1" || videoCodec == "libaom-av1" || videoCodec == "av1")
    family = QStringLiteral("av1");
  else if (videoCodec == "libvpx-vp9" || videoCodec == "vp9")
    family = QStringLiteral("vp9");
  else
    return videoCodec;

  QStringList suffixes;
  if (api == "vaapi")
    suffixes << QStringLiteral("_vaapi");
  else if (api == "amf")
    suffixes << QStringLiteral("_amf");
  else if (api == "cuda")
    suffixes << QStringLiteral("_nvenc");
  else if (api == "qsv")
    suffixes << QStringLiteral("_qsv");
  else if (api == "videotoolbox")
    suffixes << QStringLiteral("_videotoolbox");
  else if (api == "d3d11va")
    suffixes << QStringLiteral("_nvenc") << QStringLiteral("_amf") << QStringLiteral("_qsv");
  else
    return videoCodec;

  for (const QString &suf : suffixes) {
    const QString candidate = family + suf;
    if (m_hwEncoders.contains(candidate)) {
      return candidate;
    }
  }
  return videoCodec;
}

bool FFmpegService::isImageFile(const QString &filePath) const {
  static const QStringList imageExts = {
      QStringLiteral("png"),  QStringLiteral("jpg"),  QStringLiteral("jpeg"), QStringLiteral("webp"),
      QStringLiteral("avif"), QStringLiteral("gif"),  QStringLiteral("bmp"),  QStringLiteral("ico"),
      QStringLiteral("tiff"), QStringLiteral("tif"),  QStringLiteral("tga"),  QStringLiteral("ppm"),
      QStringLiteral("pgm"),  QStringLiteral("pbm"),  QStringLiteral("pnm"),  QStringLiteral("jp2"),
      QStringLiteral("j2k"),  QStringLiteral("qoi"),  QStringLiteral("hdr"),  QStringLiteral("exr"),
      QStringLiteral("heic"), QStringLiteral("heif"), QStringLiteral("svg"),  QStringLiteral("dds"),
      QStringLiteral("pcx"),  QStringLiteral("xbm"),  QStringLiteral("xpm")};
  return imageExts.contains(QFileInfo(filePath).suffix().toLower());
}

bool FFmpegService::isDocumentFile(const QString &filePath) const {
  static const QStringList docExts = {
      QStringLiteral("pdf"),  QStringLiteral("doc"),  QStringLiteral("docx"),     QStringLiteral("docm"),
      QStringLiteral("dotx"), QStringLiteral("dotm"), QStringLiteral("dot"),      QStringLiteral("wps"),
      QStringLiteral("wpt"),  QStringLiteral("ofd"),  QStringLiteral("odt"),      QStringLiteral("ott"),
      QStringLiteral("fodt"), QStringLiteral("rtf"),  QStringLiteral("ppt"),      QStringLiteral("pptx"),
      QStringLiteral("pptm"), QStringLiteral("ppsx"), QStringLiteral("ppsm"),     QStringLiteral("pps"),
      QStringLiteral("potx"), QStringLiteral("potm"), QStringLiteral("pot"),      QStringLiteral("ppam"),
      QStringLiteral("sldx"), QStringLiteral("sldm"), QStringLiteral("odp"),      QStringLiteral("otp"),
      QStringLiteral("fodp"), QStringLiteral("dps"),  QStringLiteral("dpt"),      QStringLiteral("xls"),
      QStringLiteral("xlsx"), QStringLiteral("xlsm"), QStringLiteral("xlsb"),     QStringLiteral("xltx"),
      QStringLiteral("xltm"), QStringLiteral("xlam"), QStringLiteral("xlt"),      QStringLiteral("ods"),
      QStringLiteral("ots"),  QStringLiteral("fods"), QStringLiteral("et"),       QStringLiteral("ett"),
      QStringLiteral("xps"),  QStringLiteral("oxps"), QStringLiteral("csv"),      QStringLiteral("tsv"),
      QStringLiteral("txt"),  QStringLiteral("md"),   QStringLiteral("markdown"), QStringLiteral("html"),
      QStringLiteral("htm"),  QStringLiteral("epub"), QStringLiteral("rst"),      QStringLiteral("tex"),
      QStringLiteral("org"),  QStringLiteral("adoc"), QStringLiteral("json"),     QStringLiteral("yaml"),
      QStringLiteral("yml"),  QStringLiteral("xml")};
  return docExts.contains(QFileInfo(filePath).suffix().toLower());
}

bool FFmpegService::isSubtitleFile(const QString &filePath) const {
  static const QStringList subtitleExts = {QStringLiteral("srt"), QStringLiteral("ass"),   QStringLiteral("ssa"),
                                           QStringLiteral("vtt"), QStringLiteral("sub"),   QStringLiteral("webvtt")};
  return subtitleExts.contains(QFileInfo(filePath).suffix().toLower());
}

bool FFmpegService::isMediaFile(const QString &filePath) const {
  const QString ext = QFileInfo(filePath).suffix().toLower();
  if (ext.isEmpty())
    return false;
  // Explicitly reject static images and documents so users cannot drop PNG/DOCX into Media Studio
  if (isImageFile(filePath) && ext != QStringLiteral("gif"))
    return false;
  if (isDocumentFile(filePath))
    return false;
  if (isSubtitleFile(filePath))
    return false;

  static const QStringList mediaExts = {
      QStringLiteral("mp4"),  QStringLiteral("mkv"),  QStringLiteral("webm"), QStringLiteral("mov"),
      QStringLiteral("flv"),  QStringLiteral("avi"),  QStringLiteral("ts"),   QStringLiteral("m2ts"),
      QStringLiteral("mts"),  QStringLiteral("m4v"),  QStringLiteral("3gp"),  QStringLiteral("3g2"),
      QStringLiteral("ogv"),  QStringLiteral("wmv"),  QStringLiteral("asf"),  QStringLiteral("mpg"),
      QStringLiteral("mpeg"), QStringLiteral("vob"),  QStringLiteral("m1v"),  QStringLiteral("m2v"),
      QStringLiteral("mxf"),  QStringLiteral("f4v"),  QStringLiteral("nut"),  QStringLiteral("rm"),
      QStringLiteral("rmvb"), QStringLiteral("divx"), QStringLiteral("y4m"),  QStringLiteral("wtv"),
      QStringLiteral("dav"),  QStringLiteral("gif"),  QStringLiteral("mp3"),  QStringLiteral("m4a"),
      QStringLiteral("m4b"),  QStringLiteral("flac"), QStringLiteral("wav"),  QStringLiteral("ogg"),
      QStringLiteral("oga"),  QStringLiteral("opus"), QStringLiteral("aac"),  QStringLiteral("ac3"),
      QStringLiteral("eac3"), QStringLiteral("aiff"), QStringLiteral("aif"),  QStringLiteral("wma"),
      QStringLiteral("amr"),  QStringLiteral("wv"),   QStringLiteral("mka"),  QStringLiteral("caf"),
      QStringLiteral("au"),   QStringLiteral("ape"),  QStringLiteral("mpc"),  QStringLiteral("dts"),
      QStringLiteral("spx"),  QStringLiteral("alac"), QStringLiteral("tak"),  QStringLiteral("tta"),
      QStringLiteral("dsf"),  QStringLiteral("dff"),  QStringLiteral("mlp"),  QStringLiteral("thd"),
      QStringLiteral("mp2"),  QStringLiteral("ra"),   QStringLiteral("voc"),  QStringLiteral("gsm"),
      QStringLiteral("m3u"),  QStringLiteral("m3u8")};
  if (mediaExts.contains(ext))
    return true;
  if (ext == QStringLiteral("apv"))
    return m_apvInputAvailable;

  // Fallback for uncommon extensions: probe and verify there's audio or multi-frame video
  const QVariantMap info = probeMedia(filePath);
  return info.value("valid").toBool() &&
         (info.value("hasAudio").toBool() ||
          (info.value("hasVideo").toBool() && info.value("duration").toDouble() > 0.05));
}

QVariantMap FFmpegService::probeMedia(const QString &filePath) const {
  QVariantMap result;
  result["valid"] = false;
  result["hasVideo"] = false;
  result["hasAudio"] = false;
  result["duration"] = 0.0;

  if (filePath.isEmpty() || !QFileInfo::exists(filePath)) {
    return result;
  }

  QProcess proc;
  proc.start(ffprobePath(), QStringList()
                                << QStringLiteral("-v") << QStringLiteral("quiet") << QStringLiteral("-print_format")
                                << QStringLiteral("json") << QStringLiteral("-show_format")
                                << QStringLiteral("-show_streams") << filePath);
  if (!proc.waitForFinished(3000) || proc.exitCode() != 0) {
    return result;
  }

  const QJsonDocument doc = QJsonDocument::fromJson(proc.readAllStandardOutput());
  if (!doc.isObject()) {
    return result;
  }

  const QJsonObject root = doc.object();
  const QJsonObject format = root.value("format").toObject();
  result["valid"] = true;
  double duration = format.value("duration").toString().toDouble();
  result["formatName"] = format.value("format_name").toString();
  result["size"] = format.value("size").toString().toLongLong();
  result["bitRate"] = format.value("bit_rate").toString().toLongLong();

  auto parseTagDur = [](const QString &s) -> double {
    const QStringList p = s.trimmed().split(':');
    if (p.size() != 3)
      return 0.0;
    return p[0].toDouble() * 3600.0 + p[1].toDouble() * 60.0 + p[2].toDouble();
  };

  const QJsonArray streams = root.value("streams").toArray();
  for (const auto &val : streams) {
    const QJsonObject stream = val.toObject();
    const QString codecType = stream.value("codec_type").toString();
    const QJsonObject disp = stream.value("disposition").toObject();
    const bool isAttachedPic = disp.value("attached_pic").toInt() == 1;

    // Fallback duration extraction for WebM / AVI / MKV files missing format.duration
    if (duration <= 0.0) {
      const double sd = stream.value("duration").toString().toDouble();
      if (sd > 0.0)
        duration = sd;
    }
    if (duration <= 0.0) {
      const QJsonObject tags = stream.value("tags").toObject();
      for (const QString &k : {QStringLiteral("DURATION"), QStringLiteral("duration")}) {
        if (tags.contains(k)) {
          const double td = parseTagDur(tags.value(k).toString());
          if (td > 0.0) {
            duration = td;
            break;
          }
        }
      }
    }

    if (codecType == "video" && !isAttachedPic && !result["hasVideo"].toBool()) {
      result["hasVideo"] = true;
      result["videoCodec"] = stream.value("codec_name").toString();
      result["videoBitRate"] = stream.value("bit_rate").toString().toLongLong();
      const int rawW = stream.value("width").toInt();
      const int rawH = stream.value("height").toInt();
      result["width"] = rawW;
      result["height"] = rawH;
      result["pixFmt"] = stream.value("pix_fmt").toString();

      // Detect display-matrix / tag rotation (e.g. vertical smartphone videos)
      int displayRot = 0;
      const QJsonObject vTags = stream.value("tags").toObject();
      if (vTags.contains("rotate")) {
        displayRot = vTags.value("rotate").toString().toInt();
      }
      if (displayRot == 0) {
        const QJsonArray sideData = stream.value("side_data_list").toArray();
        for (const auto &sdVal : sideData) {
          const QJsonObject sd = sdVal.toObject();
          if (sd.contains("rotation")) {
            displayRot = static_cast<int>(qRound(sd.value("rotation").toDouble()));
            break;
          }
        }
      }
      const bool rotSwap = (qAbs(displayRot) % 180) == 90;
      result["displayRotation"] = displayRot;
      result["displayWidth"] = rotSwap ? rawH : rawW;
      result["displayHeight"] = rotSwap ? rawW : rawH;

      double fps = parseRationalFps(stream.value("avg_frame_rate").toString());
      if (fps <= 0.0) {
        fps = parseRationalFps(stream.value("r_frame_rate").toString());
      }
      result["fps"] = fps;
      if (duration <= 0.0 && fps > 0.0) {
        const double nbFrames = stream.value("nb_frames").toString().toDouble();
        if (nbFrames > 0.0)
          duration = nbFrames / fps;
      }
    } else if (codecType == "audio" && !result["hasAudio"].toBool()) {
      result["hasAudio"] = true;
      result["audioCodec"] = stream.value("codec_name").toString();
      result["audioBitRate"] = stream.value("bit_rate").toString().toLongLong();
      result["sampleRate"] = stream.value("sample_rate").toString().toInt();
      result["channels"] = stream.value("channels").toInt();
    }
  }
  result["duration"] = duration;

  // APV is only exposed when the local FFmpeg has the APV decoder. This also
  // covers APV carried inside MP4/MKV/MOV, not just raw .apv files.
  if (result["videoCodec"].toString().compare(QStringLiteral("apv"), Qt::CaseInsensitive) == 0 &&
      !m_apvInputAvailable) {
    result["valid"] = false;
    result["error"] = QStringLiteral("APV decoder is not available in this FFmpeg build");
  }

  return result;
}

QStringList FFmpegService::availableContainers() const {
  QStringList list = {
      // Video containers (ordered by everyday popularity: mainstream -> broadcast/niche)
      QStringLiteral("mp4"), QStringLiteral("mkv"), QStringLiteral("mov"), QStringLiteral("webm"),
      QStringLiteral("avi"), QStringLiteral("flv"), QStringLiteral("ts"), QStringLiteral("m4v"), QStringLiteral("wmv"),
      QStringLiteral("mpg"), QStringLiteral("3gp"), QStringLiteral("ogv"), QStringLiteral("vob"), QStringLiteral("asf"),
      QStringLiteral("mxf"), QStringLiteral("f4v"), QStringLiteral("nut"), QStringLiteral("rm"), QStringLiteral("rmvb"),
      QStringLiteral("amv"), QStringLiteral("m1v"), QStringLiteral("m3u8"), QStringLiteral("m3u"),
      // Audio containers (ordered by everyday popularity: mainstream -> lossless/niche)
      QStringLiteral("mp3"), QStringLiteral("m4a"), QStringLiteral("flac"), QStringLiteral("wav"),
      QStringLiteral("opus"), QStringLiteral("aac"), QStringLiteral("ogg"), QStringLiteral("ac3"),
      QStringLiteral("aiff"), QStringLiteral("wma"), QStringLiteral("mka"), QStringLiteral("wv"), QStringLiteral("caf"),
      QStringLiteral("amr"), QStringLiteral("au"), QStringLiteral("mp2"), QStringLiteral("spx"), QStringLiteral("dts")};

  // Do not advertise output containers we cannot encode. AMR is hidden on
  // distro FFmpeg builds without libopencore_amrnb (e.g. Ubuntu 24.04); APV
  // raw output only appears when a working apv_vulkan encoder was probed.
  if (!m_availableEncoders.contains(QStringLiteral("libopencore_amrnb"))) {
    list.removeAll(QStringLiteral("amr"));
  }
  if (m_apvOutputAvailable)
    list << QStringLiteral("apv");
  return list;
}

bool FFmpegService::softSubtitleSupported(const QString &container) const {
  return !softSubtitleCodecFor(container).isEmpty();
}

bool FFmpegService::isUncommonContainer(const QString &container) const {
  static const QSet<QString> uncommon{
      QStringLiteral("rm"),   QStringLiteral("rmvb"), QStringLiteral("amv"), QStringLiteral("m1v"),
      QStringLiteral("mp2"),  QStringLiteral("spx"),  QStringLiteral("dts"), QStringLiteral("nut"),
      QStringLiteral("f4v"),  QStringLiteral("ogv"),  QStringLiteral("vob"), QStringLiteral("mxf"),
      QStringLiteral("au"),   QStringLiteral("caf"),  QStringLiteral("wv"),  QStringLiteral("amr"),
      QStringLiteral("wmv"),  QStringLiteral("asf"),  QStringLiteral("wma"), QStringLiteral("ac3"),
      QStringLiteral("aiff"), QStringLiteral("mka"),  QStringLiteral("flv"), QStringLiteral("m4v"),
      QStringLiteral("3gp"),  QStringLiteral("apv")};
  return uncommon.contains(container.trimmed().toLower());
}

namespace {

// SRT/VTT timestamps: [HH:]MM:SS[,.]mmm.  Returns seconds.
double parseSubtitleTimestamp(const QString &raw) {
  QString text = raw.trimmed();
  text.replace(QLatin1Char(','), QLatin1Char('.'));
  const QStringList parts = text.split(QLatin1Char(':'));
  double seconds = 0.0;
  for (const QString &part : parts) {
    bool ok = false;
    const double value = part.toDouble(&ok);
    if (!ok)
      return 0.0;
    seconds = seconds * 60.0 + value;
  }
  return seconds;
}

// Cue text is shown in the live preview, not rendered by libass, so ASS
// override blocks and simple HTML tags are stripped to plain text.
QString stripSubtitleMarkup(QString text) {
  static const QRegularExpression overrideRe(QStringLiteral("\\{\\\\[^}]*\\}"));
  static const QRegularExpression tagRe(QStringLiteral("<[^<>]{1,40}>"));
  text.remove(overrideRe);
  text.remove(tagRe);
  text.replace(QStringLiteral("&nbsp;"), QStringLiteral(" "));
  text.replace(QStringLiteral("&amp;"), QStringLiteral("&"));
  text.replace(QStringLiteral("&lt;"), QStringLiteral("<"));
  text.replace(QStringLiteral("&gt;"), QStringLiteral(">"));
  return text.trimmed();
}

// Parses the SRT / WebVTT text representation shared by external files and
// ffmpeg-extracted embedded tracks.
QVariantList parseSubtitleCueText(const QString &text, int limit) {
  QVariantList cues;
  QString normalized = text;
  normalized.remove(QChar(0xFEFF));
  normalized.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
  normalized.replace(QLatin1Char('\r'), QLatin1Char('\n'));
  const QStringList lines = normalized.split(QLatin1Char('\n'));
  int i = 0;
  while (i < lines.size() && cues.size() < limit) {
    const QString &line = lines.at(i);
    if (!line.contains(QStringLiteral("-->"))) {
      ++i;
      continue;
    }
    const int arrow = line.indexOf(QStringLiteral("-->"));
    const QString startToken = line.left(arrow).trimmed().section(QRegularExpression(QStringLiteral("\\s+")), -1);
    const QString endToken = line.mid(arrow + 3).trimmed().section(QRegularExpression(QStringLiteral("\\s+")), 0, 0);
    double start = parseSubtitleTimestamp(startToken);
    double end = parseSubtitleTimestamp(endToken);
    if (end < start)
      std::swap(start, end);
    ++i;
    QStringList textLines;
    while (i < lines.size()) {
      const QString &body = lines.at(i);
      if (body.trimmed().isEmpty() || body.contains(QStringLiteral("-->")))
        break;
      textLines << body;
      ++i;
    }
    QVariantMap cue;
    cue[QStringLiteral("start")] = start;
    cue[QStringLiteral("end")] = end;
    cue[QStringLiteral("text")] = stripSubtitleMarkup(textLines.join(QLatin1Char('\n')));
    cues << cue;
    ++i; // blank separator between cues
  }
  return cues;
}

} // namespace

QVariantList FFmpegService::probeSubtitleStreams(const QString &path) const {
  QVariantList streams;
  if (path.isEmpty() || !QFileInfo::exists(path))
    return streams;
  QProcess probe;
  probe.start(ffprobePath(), QStringList()
                                 << QStringLiteral("-v") << QStringLiteral("error") << QStringLiteral("-select_streams")
                                 << QStringLiteral("s") << QStringLiteral("-show_entries")
                                 << QStringLiteral("stream=index,codec_name:stream_tags=language,title:"
                                                   "stream_disposition=default,forced")
                                 << QStringLiteral("-of") << QStringLiteral("json") << path);
  if (!probe.waitForFinished(6000) || probe.exitCode() != 0)
    return streams;
  const QJsonObject root = QJsonDocument::fromJson(probe.readAllStandardOutput()).object();
  const QJsonArray array = root.value(QStringLiteral("streams")).toArray();
  int relativeIndex = 0;
  for (const auto &value : array) {
    const QJsonObject stream = value.toObject();
    const QJsonObject tags = stream.value(QStringLiteral("tags")).toObject();
    const QJsonObject disposition = stream.value(QStringLiteral("disposition")).toObject();
    QVariantMap entry;
    // `index` is the N of `-map 0:s:N`; the absolute ffprobe stream index is
    // kept separately so the UI can show the real stream number.
    entry[QStringLiteral("index")] = relativeIndex++;
    entry[QStringLiteral("absoluteIndex")] = stream.value(QStringLiteral("index")).toInt(-1);
    entry[QStringLiteral("codec")] = stream.value(QStringLiteral("codec_name")).toString();
    entry[QStringLiteral("language")] = tags.value(QStringLiteral("language")).toString();
    entry[QStringLiteral("title")] = tags.value(QStringLiteral("title")).toString();
    entry[QStringLiteral("default")] = disposition.value(QStringLiteral("default")).toInt() != 0;
    entry[QStringLiteral("forced")] = disposition.value(QStringLiteral("forced")).toInt() != 0;
    streams << entry;
  }
  return streams;
}

namespace {

QString mapSubtitleLanguageToken(const QString &raw, bool allowShortCodes) {
  QString token = raw.trimmed().toLower();
  token.replace(QLatin1Char('_'), QLatin1Char('-'));
  if (token.isEmpty())
    return QString();

  // Unambiguous ISO 639-2/B/T, BCP 47 region tags, and common language names.
  static const QHash<QString, QString> exactMap = {
      {QStringLiteral("zho"), QStringLiteral("zho")},        {QStringLiteral("chi"), QStringLiteral("zho")},
      {QStringLiteral("chs"), QStringLiteral("zho")},        {QStringLiteral("cht"), QStringLiteral("zho")},
      {QStringLiteral("zh-cn"), QStringLiteral("zho")},      {QStringLiteral("zh-tw"), QStringLiteral("zho")},
      {QStringLiteral("zh-hk"), QStringLiteral("zho")},      {QStringLiteral("zh-sg"), QStringLiteral("zho")},
      {QStringLiteral("zh-mo"), QStringLiteral("zho")},      {QStringLiteral("zh-hans"), QStringLiteral("zho")},
      {QStringLiteral("zh-hant"), QStringLiteral("zho")},    {QStringLiteral("chinese"), QStringLiteral("zho")},
      {QStringLiteral("中文"), QStringLiteral("zho")},       {QStringLiteral("简中"), QStringLiteral("zho")},
      {QStringLiteral("繁中"), QStringLiteral("zho")},       {QStringLiteral("简体"), QStringLiteral("zho")},
      {QStringLiteral("繁体"), QStringLiteral("zho")},       {QStringLiteral("双语"), QStringLiteral("zho")},
      {QStringLiteral("eng"), QStringLiteral("eng")},        {QStringLiteral("english"), QStringLiteral("eng")},
      {QStringLiteral("en-us"), QStringLiteral("eng")},      {QStringLiteral("en-gb"), QStringLiteral("eng")},
      {QStringLiteral("en-au"), QStringLiteral("eng")},      {QStringLiteral("en-ca"), QStringLiteral("eng")},
      {QStringLiteral("英文"), QStringLiteral("eng")},       {QStringLiteral("英语"), QStringLiteral("eng")},
      {QStringLiteral("jpn"), QStringLiteral("jpn")},        {QStringLiteral("japanese"), QStringLiteral("jpn")},
      {QStringLiteral("ja-jp"), QStringLiteral("jpn")},      {QStringLiteral("日语"), QStringLiteral("jpn")},
      {QStringLiteral("日文"), QStringLiteral("jpn")},       {QStringLiteral("kor"), QStringLiteral("kor")},
      {QStringLiteral("korean"), QStringLiteral("kor")},     {QStringLiteral("ko-kr"), QStringLiteral("kor")},
      {QStringLiteral("韩语"), QStringLiteral("kor")},       {QStringLiteral("韩文"), QStringLiteral("kor")},
      {QStringLiteral("fra"), QStringLiteral("fra")},        {QStringLiteral("fre"), QStringLiteral("fra")},
      {QStringLiteral("french"), QStringLiteral("fra")},     {QStringLiteral("fr-fr"), QStringLiteral("fra")},
      {QStringLiteral("fr-ca"), QStringLiteral("fra")},      {QStringLiteral("法语"), QStringLiteral("fra")},
      {QStringLiteral("deu"), QStringLiteral("deu")},        {QStringLiteral("ger"), QStringLiteral("deu")},
      {QStringLiteral("german"), QStringLiteral("deu")},     {QStringLiteral("de-de"), QStringLiteral("deu")},
      {QStringLiteral("德语"), QStringLiteral("deu")},       {QStringLiteral("spa"), QStringLiteral("spa")},
      {QStringLiteral("spanish"), QStringLiteral("spa")},    {QStringLiteral("es-es"), QStringLiteral("spa")},
      {QStringLiteral("es-419"), QStringLiteral("spa")},     {QStringLiteral("西班牙语"), QStringLiteral("spa")},
      {QStringLiteral("rus"), QStringLiteral("rus")},        {QStringLiteral("russian"), QStringLiteral("rus")},
      {QStringLiteral("ru-ru"), QStringLiteral("rus")},      {QStringLiteral("俄语"), QStringLiteral("rus")},
      {QStringLiteral("por"), QStringLiteral("por")},        {QStringLiteral("portuguese"), QStringLiteral("por")},
      {QStringLiteral("pt-br"), QStringLiteral("por")},      {QStringLiteral("pt-pt"), QStringLiteral("por")},
      {QStringLiteral("葡萄牙语"), QStringLiteral("por")},   {QStringLiteral("ita"), QStringLiteral("ita")},
      {QStringLiteral("italian"), QStringLiteral("ita")},    {QStringLiteral("it-it"), QStringLiteral("ita")},
      {QStringLiteral("意大利语"), QStringLiteral("ita")},   {QStringLiteral("ara"), QStringLiteral("ara")},
      {QStringLiteral("arabic"), QStringLiteral("ara")},     {QStringLiteral("ar-sa"), QStringLiteral("ara")},
      {QStringLiteral("阿拉伯语"), QStringLiteral("ara")},   {QStringLiteral("hin"), QStringLiteral("hin")},
      {QStringLiteral("hindi"), QStringLiteral("hin")},      {QStringLiteral("hi-in"), QStringLiteral("hin")},
      {QStringLiteral("印地语"), QStringLiteral("hin")},     {QStringLiteral("tha"), QStringLiteral("tha")},
      {QStringLiteral("thai"), QStringLiteral("tha")},       {QStringLiteral("th-th"), QStringLiteral("tha")},
      {QStringLiteral("泰语"), QStringLiteral("tha")},       {QStringLiteral("vie"), QStringLiteral("vie")},
      {QStringLiteral("vietnamese"), QStringLiteral("vie")}, {QStringLiteral("vi-vn"), QStringLiteral("vie")},
      {QStringLiteral("越南语"), QStringLiteral("vie")},     {QStringLiteral("und"), QStringLiteral("und")},
  };
  const auto exact = exactMap.constFind(token);
  if (exact != exactMap.constEnd())
    return exact.value();

  if (!allowShortCodes)
    return QString();

  static const QHash<QString, QString> shortMap = {
      {QStringLiteral("zh"), QStringLiteral("zho")}, {QStringLiteral("cn"), QStringLiteral("zho")},
      {QStringLiteral("sc"), QStringLiteral("zho")}, {QStringLiteral("tc"), QStringLiteral("zho")},
      {QStringLiteral("gb"), QStringLiteral("zho")}, {QStringLiteral("big5"), QStringLiteral("zho")},
      {QStringLiteral("en"), QStringLiteral("eng")}, {QStringLiteral("ja"), QStringLiteral("jpn")},
      {QStringLiteral("jp"), QStringLiteral("jpn")}, {QStringLiteral("ko"), QStringLiteral("kor")},
      {QStringLiteral("kr"), QStringLiteral("kor")}, {QStringLiteral("fr"), QStringLiteral("fra")},
      {QStringLiteral("de"), QStringLiteral("deu")}, {QStringLiteral("es"), QStringLiteral("spa")},
      {QStringLiteral("ru"), QStringLiteral("rus")}, {QStringLiteral("pt"), QStringLiteral("por")},
      {QStringLiteral("it"), QStringLiteral("ita")}, {QStringLiteral("ar"), QStringLiteral("ara")},
      {QStringLiteral("hi"), QStringLiteral("hin")}, {QStringLiteral("th"), QStringLiteral("tha")},
      {QStringLiteral("vi"), QStringLiteral("vie")},
  };
  return shortMap.value(token);
}

} // namespace

QString FFmpegService::normalizeSubtitleLanguageCode(const QString &code) const {
  const QString trimmed = code.trimmed();
  if (trimmed.isEmpty())
    return QString();
  QString mapped = mapSubtitleLanguageToken(trimmed, true);
  if (!mapped.isEmpty())
    return mapped;
  return trimmed.toLower();
}

QString FFmpegService::detectSubtitleLanguageFromPath(const QString &path) const {
  const QString stem = QFileInfo(path).completeBaseName().trimmed();
  if (stem.isEmpty())
    return QString();

  // 1) Check bracketed segments like [CHS], [zh-CN], (eng) from right to left.
  static const QRegularExpression bracketRe(QStringLiteral(R"([\[\(\{]([^\]\)\}]+)[\]\)\}])"));
  QStringList bracketContents;
  auto it = bracketRe.globalMatch(stem);
  while (it.hasNext())
    bracketContents << it.next().captured(1);
  for (int i = bracketContents.size() - 1; i >= 0; --i) {
    QString whole = mapSubtitleLanguageToken(bracketContents.at(i), true);
    if (!whole.isEmpty() && whole != QStringLiteral("und"))
      return whole;
    const QStringList inner =
        bracketContents.at(i).split(QRegularExpression(QStringLiteral(R"([\s\._,&/|]+)")), Qt::SkipEmptyParts);
    for (int j = inner.size() - 1; j >= 0; --j) {
      QString found = mapSubtitleLanguageToken(inner.at(j), true);
      if (!found.isEmpty() && found != QStringLiteral("und"))
        return found;
    }
  }

  // 2) Inspect trailing filename tokens separated by '.', '_', ' ', or '-'
  // from right to left.  Compound tags (e.g. zh-CN / en_US) are checked before
  // single tokens, and short 2-letter codes only match on the final token so
  // movie titles like "It.2017.1080p.srt" do not falsely match Italian ("it").
  const QStringList primaryTokens =
      stem.split(QRegularExpression(QStringLiteral(R"([\.\s_\[\]\(\)\{\}]+)")), Qt::SkipEmptyParts);
  if (!primaryTokens.isEmpty()) {
    const int lastIdx = primaryTokens.size() - 1;
    const int startIdx = qMax(0, lastIdx - 2);
    for (int i = lastIdx; i >= startIdx; --i) {
      const bool isLast = (i == lastIdx);
      const QString &tok = primaryTokens.at(i);
      QString direct = mapSubtitleLanguageToken(tok, isLast);
      if (!direct.isEmpty() && direct != QStringLiteral("und"))
        return direct;

      // Also check '-' sub-tokens inside the token (e.g. "movie-zh-cn" or "ep01-eng").
      const QStringList dashParts = tok.split(QLatin1Char('-'), Qt::SkipEmptyParts);
      if (dashParts.size() >= 2) {
        const QString tailPair = dashParts.at(dashParts.size() - 2) + QLatin1Char('-') + dashParts.last();
        QString pairMatch = mapSubtitleLanguageToken(tailPair, true);
        if (!pairMatch.isEmpty() && pairMatch != QStringLiteral("und"))
          return pairMatch;
        QString tailSingle = mapSubtitleLanguageToken(dashParts.last(), isLast);
        if (!tailSingle.isEmpty() && tailSingle != QStringLiteral("und"))
          return tailSingle;
      }
    }
    if (primaryTokens.size() >= 2) {
      const QString compoundTail =
          primaryTokens.at(lastIdx - 1) + QLatin1Char('-') + primaryTokens.at(lastIdx);
      QString compoundMatch = mapSubtitleLanguageToken(compoundTail, true);
      if (!compoundMatch.isEmpty() && compoundMatch != QStringLiteral("und"))
        return compoundMatch;
    }
  }
  return QString();
}

QVariantList FFmpegService::subtitleCues(const QString &path, int streamIndex, int maxCues) const {
  QVariantList cues;
  if (path.isEmpty() || !QFileInfo::exists(path))
    return cues;
  const int limit = qBound(1, maxCues, 5000);
  const QString suffix = QFileInfo(path).suffix().toLower();
  const bool plainText =
      (suffix == QStringLiteral("srt") || suffix == QStringLiteral("vtt") || suffix == QStringLiteral("webvtt"));
  if (plainText) {
    QFile file(path);
    if (file.open(QIODevice::ReadOnly)) {
      const QByteArray data = file.read(8 * 1024 * 1024);
      file.close();
      QStringDecoder decoder(QStringDecoder::Utf8);
      const QString text = decoder.decode(data);
      if (!decoder.hasError()) {
        cues = parseSubtitleCueText(text, limit);
        if (!cues.isEmpty())
          return cues;
      }
    }
  }
  // Embedded tracks (and ASS/SSA or non-UTF-8 external files) are converted to
  // SRT by FFmpeg, which keeps the parser above as the single implementation.
  QProcess extract;
  QStringList args{QStringLiteral("-hide_banner"),
                   QStringLiteral("-v"),
                   QStringLiteral("error"),
                   QStringLiteral("-i"),
                   path,
                   QStringLiteral("-map"),
                   QStringLiteral("0:s:%1").arg(qMax(0, streamIndex)),
                   QStringLiteral("-c:s"),
                   QStringLiteral("srt"),
                   QStringLiteral("-f"),
                   QStringLiteral("srt"),
                   QStringLiteral("-")};
  extract.start(ffmpegPath(), args);
  if (!extract.waitForFinished(20000) || extract.exitCode() != 0)
    return cues;
  QByteArray data = extract.readAllStandardOutput();
  if (data.size() > 8 * 1024 * 1024)
    data.truncate(8 * 1024 * 1024);
  return parseSubtitleCueText(QString::fromUtf8(data), limit);
}

QVariantList FFmpegService::planSubtitleTracks(const QVariantMap &opts, const QString &container,
                                               bool keepVideo) const {
  const QString c = container.trimmed().toLower();
  const QString softCodec = softSubtitleCodecFor(c);
  const bool libass = m_subtitlesFilterAvailable;
  const bool hls = (c == QStringLiteral("m3u8") || c == QStringLiteral("m3u"));

  QVariantList rawTracks;
  const QVariant explicitTracks = opts.value(QStringLiteral("subtitleTracks"));
  if (explicitTracks.isValid() && explicitTracks.canConvert<QVariantList>())
    rawTracks = explicitTracks.toList();
  if (rawTracks.isEmpty()) {
    // Legacy single-subtitle history/rerun compatibility: map the old keys to
    // exactly one external track.  "sidecar" and unknown modes resolve to none.
    const QString legacyPath = opts.value(QStringLiteral("subtitlePath")).toString();
    const QString legacyMode =
        opts.value(QStringLiteral("subtitleMode"), QStringLiteral("none")).toString().trimmed().toLower();
    if (!legacyPath.isEmpty() && (legacyMode == QStringLiteral("soft") || legacyMode == QStringLiteral("burn"))) {
      QVariantMap style;
      style[QStringLiteral("font")] = opts.value(QStringLiteral("subtitleFont"), QString());
      style[QStringLiteral("fontSize")] = opts.value(QStringLiteral("subtitleFontSize"), 24);
      QVariantMap track;
      track[QStringLiteral("source")] = QStringLiteral("external");
      track[QStringLiteral("path")] = legacyPath;
      track[QStringLiteral("language")] = opts.value(QStringLiteral("subtitleLanguage")).toString();
      track[QStringLiteral("title")] = opts.value(QStringLiteral("subtitleTitle")).toString();
      track[QStringLiteral("default")] = false;
      track[QStringLiteral("forced")] = false;
      track[QStringLiteral("mode")] =
          legacyMode == QStringLiteral("soft") ? QStringLiteral("soft") : QStringLiteral("burnMain");
      track[QStringLiteral("style")] = style;
      rawTracks << track;
    }
  }

  QVariantList plan;
  for (const QVariant &entry : std::as_const(rawTracks)) {
    const QVariantMap input = entry.toMap();
    if (input.isEmpty())
      continue;
    QString source = input.value(QStringLiteral("source")).toString().trimmed().toLower();
    const QString path = input.value(QStringLiteral("path")).toString().trimmed();
    const int streamIndex = input.value(QStringLiteral("streamIndex"), -1).toInt();
    if (source != QStringLiteral("external") && source != QStringLiteral("embedded"))
      source = path.isEmpty() ? QStringLiteral("embedded") : QStringLiteral("external");

    const QString modeKey = input.value(QStringLiteral("mode"), QStringLiteral("none")).toString().trimmed().toLower();
    QString requestedMode;
    QString reason;
    if (modeKey.isEmpty() || modeKey == QStringLiteral("none"))
      requestedMode = QStringLiteral("none");
    else if (modeKey == QStringLiteral("soft"))
      requestedMode = QStringLiteral("soft");
    else if (modeKey == QStringLiteral("burnmain") || modeKey == QStringLiteral("burn_main") ||
             modeKey == QStringLiteral("burn"))
      requestedMode = QStringLiteral("burnMain");
    else if (modeKey == QStringLiteral("burnsub") || modeKey == QStringLiteral("burn_sub"))
      requestedMode = QStringLiteral("burnSub");
    else {
      requestedMode = QStringLiteral("none");
      reason = QStringLiteral("unknown-mode");
    }

    QString effectiveMode = requestedMode;
    if (requestedMode != QStringLiteral("none")) {
      if (!keepVideo) {
        effectiveMode = QStringLiteral("none");
        reason = QStringLiteral("no-video-stream");
      } else if (source == QStringLiteral("external") && (path.isEmpty() || !QFileInfo::exists(path))) {
        effectiveMode = QStringLiteral("none");
        reason = QStringLiteral("subtitle-file-missing");
      } else if (source == QStringLiteral("embedded") && streamIndex < 0) {
        effectiveMode = QStringLiteral("none");
        reason = QStringLiteral("invalid-stream-index");
      } else if (requestedMode == QStringLiteral("soft")) {
        if (softCodec.isEmpty()) {
          // No portable soft-subtitle codec for this container: burn-in is the
          // only way to keep the subtitle, and it needs libass.
          if (libass) {
            effectiveMode = QStringLiteral("burnPending");
            reason = QStringLiteral("no-soft-subtitle-codec");
          } else {
            effectiveMode = QStringLiteral("none");
            reason = QStringLiteral("no-soft-subtitle-codec,libass-unavailable");
          }
        }
      } else if (!libass) {
        // Burn-in is libass-only: prefer a soft track, otherwise drop it.
        if (!softCodec.isEmpty()) {
          effectiveMode = QStringLiteral("soft");
          reason = QStringLiteral("libass-unavailable");
        } else {
          effectiveMode = QStringLiteral("none");
          reason = QStringLiteral("libass-unavailable,no-soft-subtitle-codec");
        }
      }
    }

    QVariantMap track;
    track[QStringLiteral("source")] = source;
    track[QStringLiteral("path")] = path;
    track[QStringLiteral("streamIndex")] = streamIndex;
    track[QStringLiteral("language")] = input.value(QStringLiteral("language")).toString().trimmed();
    track[QStringLiteral("title")] = input.value(QStringLiteral("title")).toString().trimmed();
    track[QStringLiteral("default")] = input.value(QStringLiteral("default"), false).toBool();
    track[QStringLiteral("forced")] = input.value(QStringLiteral("forced"), false).toBool();
    track[QStringLiteral("requestedMode")] = requestedMode;
    track[QStringLiteral("mode")] = effectiveMode;
    track[QStringLiteral("reason")] = reason;
    track[QStringLiteral("style")] = input.value(QStringLiteral("style")).toMap();
    plan << track;
  }

  // Burn-in is limited to a primary and one secondary line.  The first
  // explicit burnMain (or a soft -> burn fallback when no main was requested)
  // becomes the primary; the first explicit burnSub becomes the secondary.
  // Everything else is dropped with an explicit reason.
  QList<int> primaryBurn;
  QList<int> secondaryBurn;
  QList<int> fallbackBurn;
  for (int i = 0; i < plan.size(); ++i) {
    const QVariantMap track = plan.at(i).toMap();
    const QString mode = track.value(QStringLiteral("mode")).toString();
    if (mode == QStringLiteral("burnMain"))
      primaryBurn << i;
    else if (mode == QStringLiteral("burnSub"))
      secondaryBurn << i;
    else if (mode == QStringLiteral("burnPending"))
      fallbackBurn << i;
  }
  QList<int> primaryCandidates = primaryBurn + fallbackBurn;
  QList<int> secondaryCandidates = secondaryBurn;
  QList<int> burnOrder;
  if (!primaryCandidates.isEmpty())
    burnOrder << primaryCandidates.takeFirst();
  if (!secondaryCandidates.isEmpty()) {
    burnOrder << secondaryCandidates.takeFirst();
  } else if (!primaryCandidates.isEmpty()) {
    burnOrder << primaryCandidates.takeFirst();
  }
  if (burnOrder.size() < 2 && !secondaryCandidates.isEmpty())
    burnOrder << secondaryCandidates.takeFirst();
  for (int position = 0; position < burnOrder.size(); ++position) {
    const int index = burnOrder.at(position);
    QVariantMap track = plan.at(index).toMap();
    track[QStringLiteral("mode")] = position == 0 ? QStringLiteral("burnMain") : QStringLiteral("burnSub");
    plan[index] = track;
  }
  QList<int> droppedCandidates = primaryCandidates;
  droppedCandidates += secondaryCandidates;
  for (const int index : std::as_const(droppedCandidates)) {
    QVariantMap track = plan.at(index).toMap();
    track[QStringLiteral("mode")] = QStringLiteral("none");
    const QString existing = track.value(QStringLiteral("reason")).toString();
    track[QStringLiteral("reason")] =
        existing.isEmpty() ? QStringLiteral("burn-track-limit") : existing + QStringLiteral(",burn-track-limit");
    plan[index] = track;
  }

  // HLS can only reference one subtitle rendition per variant playlist.
  if (hls) {
    bool firstSoft = true;
    for (int i = 0; i < plan.size(); ++i) {
      QVariantMap track = plan.at(i).toMap();
      if (track.value(QStringLiteral("mode")).toString() != QStringLiteral("soft"))
        continue;
      if (firstSoft) {
        firstSoft = false;
        continue;
      }
      track[QStringLiteral("mode")] = QStringLiteral("none");
      track[QStringLiteral("reason")] = QStringLiteral("hls-multiple-subtitle-tracks-unsupported");
      plan[i] = track;
    }
  }
  return plan;
}

QVariantMap FFmpegService::resolveSubtitlePlan(const QVariantMap &opts) const {
  QString container = opts.value(QStringLiteral("container")).toString().trimmed().toLower();
  if (container.isEmpty())
    container = QFileInfo(opts.value(QStringLiteral("outputPath")).toString()).suffix().toLower();
  const QString videoCodec = opts.value(QStringLiteral("videoCodec"), QStringLiteral("libx264")).toString();
  const bool keepVideo = !container.isEmpty() && !isAudioOnlyContainer(container) && !videoCodec.isEmpty() &&
                         videoCodec != QStringLiteral("none");
  const QVariantList tracks = planSubtitleTracks(opts, container, keepVideo);
  QVariantList reasons;
  for (const QVariant &entry : tracks) {
    const QString raw = entry.toMap().value(QStringLiteral("reason")).toString();
    if (raw.isEmpty())
      continue;
    const QStringList tokens = raw.split(QLatin1Char(','), Qt::SkipEmptyParts);
    for (const QString &token : tokens) {
      if (!reasons.contains(token))
        reasons << token;
    }
  }
  QVariantMap plan;
  plan[QStringLiteral("tracks")] = tracks;
  plan[QStringLiteral("reasons")] = reasons;
  return plan;
}

QVariantMap FFmpegService::codecSpecConstraints(const QString &container, const QString &videoCodec) const {
  const QString c = container.trimmed().toLower();
  const QString codec = videoCodec.trimmed().toLower();
  QVariantMap spec;
  const auto fill = [&spec](int maxWidth, int maxHeight, double maxFps, int audioRate, int audioChannels,
                            const QString &hint) {
    spec[QStringLiteral("maxWidth")] = maxWidth;
    spec[QStringLiteral("maxHeight")] = maxHeight;
    spec[QStringLiteral("maxFps")] = maxFps;
    spec[QStringLiteral("audioRate")] = audioRate;
    spec[QStringLiteral("audioChannels")] = audioChannels;
    spec[QStringLiteral("hint")] = hint;
  };

  if (codec == QStringLiteral("h261")) {
    fill(352, 288, 30.0, 0, 0,
         QStringLiteral("H.261: fixed CIF 352x288 (QCIF 176x144); 25/30 fps. The source is rescaled to CIF."));
  } else if (codec == QStringLiteral("h263")) {
    fill(352, 288, 30.0, 0, 0,
         QStringLiteral("H.263 baseline: valid sizes 128x96 / 176x144 / 352x288 / 704x576 / 1408x1152; "
                        "the encoder is pinned to CIF 352x288 and 25 fps."));
  } else if (codec == QStringLiteral("h263p")) {
    fill(2048, 1152, 30.0, 0, 0, QStringLiteral("H.263+: 16x16 macroblock grid, max 2048x1152, max 30 fps."));
  } else if (codec == QStringLiteral("dvvideo") || codec == QStringLiteral("dv")) {
    fill(720, 576, 30.0, 48000, 2,
         QStringLiteral("DV: fixed 720x480 at 29.97 fps (NTSC) or 720x576 at 25 fps (PAL); "
                        "48 kHz stereo PCM audio."));
  } else if (codec == QStringLiteral("amv")) {
    fill(320, 240, 25.0, 22050, 1,
         QStringLiteral("AMV: designed for 160x120, keep <= 320x240; 25 fps; audio is fixed 22050 Hz mono "
                        "ADPCM (adpcm_ima_amv)."));
  } else if (codec == QStringLiteral("svq1")) {
    fill(2560, 1440, 30.0, 0, 0, QStringLiteral("SVQ1: 4:1:0 dimensions (multiples of 4), max 2560x1440."));
  } else if (codec == QStringLiteral("svq3")) {
    fill(1920, 1080, 30.0, 0, 0,
         QStringLiteral("SVQ3: 1920x1080 max; FFmpeg usually offers decode-only support for this codec."));
  } else if (codec == QStringLiteral("rv10") || codec == QStringLiteral("rv20")) {
    fill(1280, 720, 30.0, 0, 0,
         QStringLiteral("RealVideo: 16x16 macroblock grid; 1280x720 max at <= 2000 kbps, 960x544 above."));
  } else if (codec == QStringLiteral("mpeg1video")) {
    fill(720, 576, 30.0, 48000, 2,
         QStringLiteral("MPEG-1 main level: 720x576 at 25 fps / 720x480 at 30 fps; 48 kHz stereo audio."));
  } else if (codec == QStringLiteral("mpeg2video")) {
    fill(1920, 1080, 30.0, 48000, 6, QStringLiteral("MPEG-2 Main@High: 1920x1080 at 30 fps; 48 kHz audio."));
  } else if (codec == QStringLiteral("dnxhd")) {
    fill(3840, 2160, 60.0, 48000, 0,
         QStringLiteral("DNxHD/DNxHR: profile follows the pixel format (yuv422p -> HQ, 10-bit 4:2:2 -> HQX, "
                        "10-bit 4:4:4 -> 444); MXF requires 48 kHz PCM audio."));
  } else if (c == QStringLiteral("mxf")) {
    fill(0, 0, 0.0, 48000, 0, QStringLiteral("MXF: 48 kHz PCM audio only (any other rate is rejected)."));
  }
  return spec;
}

QVariantList FFmpegService::validateCombinationItems(const QVariantMap &opts) const {
  QVariantList items;
  QStringList seenMessages;
  const auto pushIssue = [&](const QString &code, const QVariantList &args, const QString &message) {
    if (seenMessages.contains(message))
      return;
    seenMessages << message;
    QVariantMap item;
    item[QStringLiteral("code")] = code;
    item[QStringLiteral("args")] = args;
    item[QStringLiteral("message")] = message;
    items << item;
  };

  const QString container = opts.value(QStringLiteral("container")).toString().trimmed().toLower();
  const QString inputPath = opts.value(QStringLiteral("inputPath")).toString();
  const QString outputPath = opts.value(QStringLiteral("outputPath")).toString();
  const QString videoCodec =
      opts.value(QStringLiteral("videoCodec"), QStringLiteral("libx264")).toString().trimmed().toLower();
  const QString audioCodec =
      opts.value(QStringLiteral("audioCodec"), QStringLiteral("aac")).toString().trimmed().toLower();
  const int width = opts.value(QStringLiteral("width"), 0).toInt();
  const int height = opts.value(QStringLiteral("height"), 0).toInt();
  const double fps = opts.value(QStringLiteral("fps"), 0.0).toDouble();

  if (inputPath.isEmpty() || outputPath.isEmpty())
    pushIssue(QStringLiteral("missingPaths"), {}, QStringLiteral("inputPath/outputPath is missing"));
  if (container.isEmpty())
    pushIssue(QStringLiteral("noContainer"), {}, QStringLiteral("No output container was selected"));

  const bool keepVideo = !container.isEmpty() && !isAudioOnlyContainer(container) && !videoCodec.isEmpty() &&
                         videoCodec != QStringLiteral("none");
  const bool keepAudio = !audioCodec.isEmpty() && audioCodec != QStringLiteral("none");

  // Subtitle plan: surface blocking/capability failures; non-blocking track-cap
  // fallbacks (burn-track-limit, hls-multiple-subtitle-tracks-unsupported) are
  // surfaced via resolveSubtitlePlan() as localized yellow warnings instead.
  const QVariantList plan = planSubtitleTracks(opts, container, keepVideo);
  for (int i = 0; i < plan.size(); ++i) {
    const QVariantMap track = plan.at(i).toMap();
    const QString reason = track.value(QStringLiteral("reason")).toString();
    if (reason.isEmpty())
      continue;
    const QString effective = track.value(QStringLiteral("mode")).toString();
    const int trackNumber = i + 1;
    if (reason.startsWith(QStringLiteral("subtitle-file-missing"))) {
      pushIssue(QStringLiteral("subtitleMissing"), {trackNumber},
                QStringLiteral("subtitle file #%1 does not exist").arg(trackNumber));
    } else if (reason.startsWith(QStringLiteral("invalid-stream-index"))) {
      pushIssue(QStringLiteral("subtitleInvalidStream"), {trackNumber},
                QStringLiteral("subtitle track #%1 has no embedded stream index").arg(trackNumber));
    } else if (reason.contains(QStringLiteral("no-soft-subtitle-codec"))) {
      pushIssue(QStringLiteral("subtitleNoSoft"), {container, trackNumber},
                QStringLiteral("%1 has no soft-subtitle codec; subtitle track #%2 must use burn-in or be removed")
                    .arg(container)
                    .arg(trackNumber));
    } else if (reason.contains(QStringLiteral("libass-unavailable"))) {
      const QString fallback = effective == QStringLiteral("soft") ? QStringLiteral("soft") : QStringLiteral("none");
      pushIssue(QStringLiteral("subtitleNoLibass"), {trackNumber, fallback},
                QStringLiteral("this FFmpeg build has no libass 'subtitles' filter; burn-in for subtitle track #%1 "
                               "is unavailable (it will fall back to %2)")
                    .arg(trackNumber)
                    .arg(fallback == QStringLiteral("soft") ? QStringLiteral("soft subtitles")
                                                            : QStringLiteral("no subtitles")));
    } else if (reason.contains(QStringLiteral("no-video-stream"))) {
      pushIssue(QStringLiteral("subtitleNoVideo"), {trackNumber},
                QStringLiteral("subtitle track #%1 needs a video stream, but this output is audio-only")
                    .arg(trackNumber));
    } else if (reason.contains(QStringLiteral("unknown-mode"))) {
      pushIssue(QStringLiteral("subtitleUnknownMode"), {trackNumber},
                QStringLiteral("subtitle track #%1 has an unknown mode").arg(trackNumber));
    }
  }

  if (container == QStringLiteral("mxf") && videoCodec == QStringLiteral("vc2"))
    pushIssue(QStringLiteral("mxfVc2"), {},
              QStringLiteral("MXF has no VC-2 essence container UL; use MOV/MKV or MPEG-2/DNxHD"));
  if (container == QStringLiteral("m1v") && keepAudio)
    pushIssue(QStringLiteral("m1vAudio"), {}, QStringLiteral("raw MPEG-1 video (.m1v) cannot carry an audio stream"));
  if (container == QStringLiteral("amv") || videoCodec == QStringLiteral("amv")) {
    if (audioCodec != QStringLiteral("adpcm_ima_amv"))
      pushIssue(QStringLiteral("amvAudio"), {audioCodec},
                QStringLiteral("AMV requires adpcm_ima_amv audio (22050 Hz mono); '%1' will fail").arg(audioCodec));
    if (width > 320 || height > 240)
      pushIssue(QStringLiteral("amvSize"), {},
                QStringLiteral("AMV is designed for up to 320x240; larger frames are not portable"));
    if (fps > 25.001)
      pushIssue(QStringLiteral("amvFps"), {},
                QStringLiteral("AMV forces 25 fps (the requested rate is overridden)"));
  }
  if (videoCodec == QStringLiteral("h261")) {
    const bool validSize = (width <= 0 || height <= 0) || (width == 176 && height == 144) ||
                           (width == 128 && height == 96) || (width == 352 && height == 288);
    if (!validSize)
      pushIssue(QStringLiteral("h261Size"), {},
                QStringLiteral("H.261 accepts only QCIF 176x144, 128x96 or CIF 352x288; the frame is rescaled to CIF"));
    if (fps > 30.001)
      pushIssue(QStringLiteral("h261Fps"), {}, QStringLiteral("H.261 is limited to 25/30 fps"));
  } else if (videoCodec == QStringLiteral("h263")) {
    const bool validSize = (width <= 0 || height <= 0) || (width == 128 && height == 96) ||
                           (width == 176 && height == 144) || (width == 352 && height == 288) ||
                           (width == 704 && height == 576) || (width == 1408 && height == 1152);
    if (!validSize)
      pushIssue(QStringLiteral("h263Size"), {},
                QStringLiteral("H.263 baseline accepts only 128x96 / 176x144 / 352x288 / 704x576 / 1408x1152; "
                               "the frame is rescaled to CIF"));
    if (fps > 30.001)
      pushIssue(QStringLiteral("h263Fps"), {}, QStringLiteral("H.263 is limited to 30 fps"));
  } else if (videoCodec == QStringLiteral("h263p")) {
    if (width > 2048 || height > 1152)
      pushIssue(QStringLiteral("h263pSize"), {}, QStringLiteral("H.263+ is limited to 2048x1152"));
    if (fps > 30.001)
      pushIssue(QStringLiteral("h263pFps"), {}, QStringLiteral("H.263+ is limited to 30 fps"));
  }
  if (videoCodec == QStringLiteral("dnxhd")) {
    const QString pixFmt = opts.value(QStringLiteral("pixFmt")).toString().trimmed().toLower();
    if (!pixFmt.isEmpty() && pixFmt != QStringLiteral("auto")) {
      const bool legal = pixFmt == QStringLiteral("yuv422p") || pixFmt == QStringLiteral("yuv422p10le") ||
                         pixFmt == QStringLiteral("yuv444p10le");
      if (!legal)
        pushIssue(QStringLiteral("dnxhdPixFmt"), {pixFmt},
                  QStringLiteral("DNxHD/DNxHR does not support pix_fmt %1; use yuv422p, yuv422p10le or yuv444p10le")
                      .arg(pixFmt));
      if (pixFmt == QStringLiteral("yuv444p"))
        pushIssue(QStringLiteral("dnxhr444"), {},
                  QStringLiteral("the DNxHR 444 profile requires 10-bit yuv444p10le, not 8-bit yuv444p"));
    }
  }
  if (videoCodec == QStringLiteral("vc2") && (container == QStringLiteral("mp4") || container == QStringLiteral("mov")))
    pushIssue(QStringLiteral("vc2Mp4Mov"), {}, QStringLiteral("the MP4/MOV muxer cannot tag VC-2; use MKV"));
  if (videoCodec == QStringLiteral("apv_vulkan") && !m_apvOutputAvailable)
    pushIssue(QStringLiteral("apvUnavailable"), {},
              QStringLiteral("APV output is not available in this FFmpeg build or on this GPU"));

  return items;
}

QString FFmpegService::validateCombination(const QVariantMap &opts) const {
  const QVariantList items = validateCombinationItems(opts);
  QStringList reasons;
  reasons.reserve(items.size());
  for (const QVariant &entry : items)
    reasons << entry.toMap().value(QStringLiteral("message")).toString();
  return reasons.join(QStringLiteral("; "));
}

bool FFmpegService::isAudioOnlyContainer(const QString &container) const {
  static const QStringList audioOnly = {QStringLiteral("mp3"),  QStringLiteral("mp2"), QStringLiteral("m4a"),
                                        QStringLiteral("flac"), QStringLiteral("wav"), QStringLiteral("ogg"),
                                        QStringLiteral("opus"), QStringLiteral("aac"), QStringLiteral("ac3"),
                                        QStringLiteral("aiff"), QStringLiteral("wma"), QStringLiteral("amr"),
                                        QStringLiteral("wv"),   QStringLiteral("mka"), QStringLiteral("caf"),
                                        QStringLiteral("au"),   QStringLiteral("spx"), QStringLiteral("dts")};
  return audioOnly.contains(container.toLower());
}

QVariantList FFmpegService::filterAvailableCodecs(const QVariantList &list) const {
  QVariantList out;
  out.reserve(list.size());
  const bool probeSucceeded = !m_availableEncoders.isEmpty();
  // An empty encoder cache means the capability probe never ran or failed.
  // Falling back to "everything is allowed" contradicted the rule that the UI
  // must never advertise an encoder the local FFmpeg did not compile in, so
  // only container-neutral choices (copy / no stream) survive in that state.
  for (const QVariant &item : list) {
    const QString id = item.toMap().value(QStringLiteral("id")).toString();
    // Container-neutral choices are always safe; real encoders need a
    // successful capability probe first.
    if (id.isEmpty() || id == QStringLiteral("copy") || id == QStringLiteral("none") ||
        (probeSucceeded && m_availableEncoders.contains(id))) {
      out << item;
    }
  }
  return out;
}

QVariantList FFmpegService::compatibleVideoCodecs(const QString &container) const {
  const QString c = container.toLower();
  QVariantList list;
  if (isAudioOnlyContainer(c)) {
    list << makeOption("none", "No video stream");
    return filterAvailableCodecs(list);
  }

  if (c == "webm") {
    list << makeOption("libvpx-vp9", "VP9 · libvpx-vp9") << makeOption("libvpx", "VP8 · libvpx")
         << makeOption("libsvtav1", "AV1 · libsvtav1") << makeOption("libaom-av1", "AV1 · libaom-av1")
         << makeOption("librav1e", "AV1 · librav1e") << makeOption("copy", "Stream copy · Copy")
         << makeOption("none", "No video stream");
  } else if (c == "flv") {
    list << makeOption("libx264", "H.264 · libx264")
         << makeOption("flv", "FLV1 · Sorenson")
         // Flash Screen Video is FLV's own lossless codec. H.263+ is *not*
         // muxable into FLV (only Sorenson H.263 / H.264 / VP6 / ScreenVideo
         // are legal FLV video tags), so h263p is offered for MOV/AVI only.
         << makeUncommonOption("flashsv", "Flash Screen Video · flashsv lossless")
         << makeOption("copy", "Stream copy · Copy") << makeOption("none", "No video stream");
  } else if (c == "f4v") {
    list << makeOption("libx264", "H.264 · libx264") << makeOption("copy", "Stream copy · Copy")
         << makeOption("none", "No video stream");
  } else if (c == "ogv") {
    list << makeOption("libtheora", "Theora · libtheora") << makeOption("libvpx", "VP8 · libvpx")
         << makeOption("copy", "Stream copy · Copy") << makeOption("none", "No video stream");
  } else if (c == "wmv" || c == "asf") {
    list << makeOption("wmv2", "WMV2") << makeUncommonOption("wmv1", "WMV1 · wmv1")
         << makeOption("libx264", "H.264 · libx264") << makeOption("mpeg4", "MPEG-4")
         << makeUncommonOption("msmpeg4", "MS MPEG-4 v3 · msmpeg4")
         << makeUncommonOption("msmpeg4v2", "MS MPEG-4 v2 · msmpeg4v2") << makeOption("copy", "Stream copy · Copy")
         << makeOption("none", "No video stream");
  } else if (c == "mpg" || c == "vob") {
    list << makeUncommonOption("mpeg2video", "MPEG-2") << makeUncommonOption("mpeg1video", "MPEG-1")
         << makeOption("copy", "Stream copy · Copy") << makeOption("none", "No video stream");
  } else if (c == "3gp") {
    list << makeOption("libx264", "H.264 · libx264") << makeOption("mpeg4", "MPEG-4")
         << makeUncommonOption("h263", "H.263 · h263 CIF") << makeOption("copy", "Stream copy · Copy")
         << makeOption("none", "No video stream");
  } else if (c == "mxf") {
    // mxfenc has no essence container UL for VC-2, so it fails at write-header
    // time ("codec not currently supported in container"). VC-2 stays available
    // for MOV/MKV where the muxers support it.
    list << makeOption("mpeg2video", "MPEG-2 Broadcast") << makeOption("dnxhd", "Avid DNxHR · dnxhd")
         << makeUncommonOption("dvvideo", "DV · dvvideo 720×480/720×576") << makeOption("libx264", "H.264 · libx264")
         << makeOption("copy", "Stream copy · Copy");
  } else if (c == "avi") {
    list << makeOption("libx264", "H.264 · libx264") << makeOption("mpeg4", "MPEG-4 · Xvid")
         << makeOption("mjpeg", "Motion JPEG") << makeOption("ffv1", "FFV1 · lossless archive")
         << makeOption("utvideo", "Ut Video · lossless") << makeOption("magicyuv", "MagicYUV · lossless")
         << makeOption("huffyuv", "HuffYUV · lossless")
         << makeOption("cfhd", "GoPro CineForm HD")
         // Classic 1990s AVI codecs. h263p belongs here and in MOV; FFmpeg's
         // 3GP/FLV muxers reject the H.263+ bitstream, so it is not offered there.
         << makeUncommonOption("cinepak", "Cinepak · cinepak")
         << makeUncommonOption("msvideo1", "Microsoft Video 1 · msvideo1")
         << makeUncommonOption("msmpeg4v2", "MS MPEG-4 v2 · msmpeg4v2")
         << makeUncommonOption("msmpeg4", "MS MPEG-4 v3 · msmpeg4") << makeUncommonOption("h263", "H.263 · h263 CIF")
         << makeUncommonOption("h263p", "H.263+ · h263p") << makeUncommonOption("rpza", "Apple Video · rpza")
         << makeUncommonOption("svq1", "Sorenson Video 1 · svq1")
         << makeUncommonOption("zmbv", "Zip Motion Blocks · zmbv lossless")
         << makeUncommonOption("dvvideo", "DV · dvvideo 720×480/720×576")
         << makeUncommonOption("h261", "H.261 · h261 CIF") << makeOption("copy", "Stream copy · Copy")
         << makeOption("none", "No video stream");
  } else if (c == "ts") {
    list << makeOption("libx264", "H.264 · libx264") << makeOption("libx265", "H.265 · libx265");
    for (const QString &hw : m_hwEncoders) {
      if (hw.startsWith("h264_"))
        list << makeOption(hw, QStringLiteral("H.264 · %1 · HW").arg(hw));
      else if (hw.startsWith("hevc_"))
        list << makeOption(hw, QStringLiteral("H.265 · %1 · HW").arg(hw));
    }
    list << makeOption("libvvenc", "H.266 / VVC · libvvenc") << makeUncommonOption("mpeg2video", "MPEG-2")
         << makeOption("copy", "Stream copy · Copy") << makeOption("none", "No video stream");
  } else if (c == "apv") {
    if (m_apvOutputAvailable) {
      list << makeOption("apv_vulkan", "APV · apv_vulkan · HW") << makeOption("copy", "Stream copy · Copy");
    }
  } else if (c == "m4v") {
    list << makeOption("libx264", "H.264 · libx264");
    for (const QString &hw : m_hwEncoders) {
      if (hw.startsWith("h264_"))
        list << makeOption(hw, QStringLiteral("H.264 · %1 · HW").arg(hw));
    }
    list << makeOption("copy", "Stream copy · Copy") << makeOption("none", "No video stream");
  } else if (c == "mov") {
    list << makeOption("libx264", "H.264 · libx264") << makeOption("libx265", "H.265 / HEVC · libx265");
    if (m_apvOutputAvailable)
      list << makeUncommonOption("apv_vulkan", "APV · apv_vulkan · HW");
    for (const QString &hw : m_hwEncoders) {
      if (hw.startsWith("h264_"))
        list << makeOption(hw, QStringLiteral("H.264 · %1 · HW").arg(hw));
      else if (hw.startsWith("hevc_"))
        list << makeOption(hw, QStringLiteral("H.265 / HEVC · %1 · HW").arg(hw));
    }
    // MOV stays on mainstream interchange codecs; DNxHD/DNxHR is a broadcast
    // format that needs a forced profile plus a 4:2:2 pixel format, so it is
    // only offered for MXF/MKV.
    list << makeOption("prores_ks", "Apple ProRes") << makeOption("cfhd", "GoPro CineForm HD")
         << makeOption("vc2", "SMPTE VC-2 · Dirac")
         // QuickTime's native animation/RPZA/SVQ1 family. qtrle/rpza/svq1 are
         // only offered for MOV: the AVI muxer cannot tag them correctly.
         << makeUncommonOption("cinepak", "Cinepak · cinepak")
         << makeUncommonOption("qtrle", "QuickTime Animation · qtrle lossless")
         << makeUncommonOption("rpza", "Apple Video · rpza") << makeUncommonOption("svq1", "Sorenson Video 1 · svq1")
         << makeUncommonOption("h263", "H.263 · h263 CIF") << makeUncommonOption("h263p", "H.263+ · h263p")
         << makeUncommonOption("dvvideo", "DV · dvvideo 720×480/720×576")
         << makeUncommonOption("h261", "H.261 · h261 CIF") << makeOption("copy", "Stream copy · Copy")
         << makeOption("none", "No video stream");
  } else if (c == "rm" || c == "rmvb") {
    // RealVideo is only muxable into RealMedia. FFmpeg's Matroska muxer has
    // no RealVideo support and the AVI muxer silently degrades it to
    // rawvideo, so RM/RMVB is the one family that produces a playable file.
    list << makeUncommonOption("rv10", "RealVideo 1.0 · rv10") << makeUncommonOption("rv20", "RealVideo 2.0 · rv20")
         << makeOption("copy", "Stream copy · Copy") << makeOption("none", "No video stream");
  } else if (c == "amv") {
    // The AMV muxer always needs a video stream, so "no video" is not offered.
    list << makeUncommonOption("amv", "AMV · amv") << makeOption("copy", "Stream copy · Copy");
  } else if (c == "m1v") {
    // Raw MPEG-1 Part 2 video elementary stream.
    list << makeOption("mpeg1video", "MPEG-1 Video · mpeg1video") << makeOption("copy", "Stream copy · Copy");
  } else if (c == "m3u8" || c == "m3u") {
    // HLS: MPEG-TS segments + a playlist. H.264/HEVC and AAC/MP3/AC-3 are
    // the interoperable choices; copy is only safe for matching sources.
    list << makeOption("libx264", "H.264 · libx264") << makeOption("libx265", "H.265 / HEVC · libx265")
         << makeOption("copy", "Stream copy · Copy") << makeOption("none", "No video stream");
  } else {
    // mp4, mkv, nut
    list << makeOption("libx264", "H.264 · libx264") << makeOption("libx265", "H.265 / HEVC · libx265");
    // Hardware encoders sit right below the mainstream software H.264/H.265
    // options instead of being buried at the bottom of the list.
    for (const QString &hw : m_hwEncoders) {
      if (hw.startsWith("h264_"))
        list << makeOption(hw, QStringLiteral("H.264 · %1 · HW").arg(hw));
      else if (hw.startsWith("hevc_"))
        list << makeOption(hw, QStringLiteral("H.265 / HEVC · %1 · HW").arg(hw));
      else if (hw.startsWith("av1_"))
        list << makeOption(hw, QStringLiteral("AV1 · %1 · HW").arg(hw));
      else if (hw.startsWith("vp9_") && c == "mkv")
        list << makeOption(hw, QStringLiteral("VP9 · %1 · HW").arg(hw));
    }
    list << makeOption("libsvtav1", "AV1 · libsvtav1") << makeOption("libaom-av1", "AV1 · libaom-av1")
         << makeOption("librav1e", "AV1 · librav1e") << makeOption("libvvenc", "H.266 / VVC · libvvenc")
         << makeOption("libvpx-vp9", "VP9 · libvpx-vp9");
    if (c == "mp4") {
      // Legacy MPEG-1/2 and Motion JPEG can still be muxed into MP4, so keep
      // them available as legacy codec options rather than container mismatches.
      list << makeUncommonOption("mpeg2video", "MPEG-2") << makeUncommonOption("mpeg1video", "MPEG-1")
           << makeUncommonOption("mjpeg", "Motion JPEG");
    }
    if (m_apvOutputAvailable)
      list << makeUncommonOption("apv_vulkan", "APV · apv_vulkan · HW");

    if (c == "mkv" || c == "nut") {
      list << makeOption("prores_ks", "Apple ProRes") << makeOption("dnxhd", "Avid DNxHR · dnxhd")
           << makeOption("cfhd", "GoPro CineForm HD") << makeOption("ffv1", "FFV1 · lossless archive")
           << makeOption("utvideo", "Ut Video · lossless") << makeOption("magicyuv", "MagicYUV · lossless")
           << makeOption("huffyuv", "HuffYUV · lossless") << makeOption("vc2", "SMPTE VC-2 · Dirac")
           << makeUncommonOption("cinepak", "Cinepak · cinepak")
           << makeUncommonOption("msvideo1", "Microsoft Video 1 · msvideo1")
           << makeUncommonOption("rpza", "Apple Video · rpza") << makeUncommonOption("svq1", "Sorenson Video 1 · svq1")
           << makeUncommonOption("zmbv", "Zip Motion Blocks · zmbv lossless")
           << makeUncommonOption("h263", "H.263 · h263 CIF") << makeUncommonOption("h263p", "H.263+ · h263p")
           << makeUncommonOption("dvvideo", "DV · dvvideo 720×480/720×576")
           << makeUncommonOption("h261", "H.261 · h261 CIF");
      // libjxl_anim (animated JPEG XL) has no muxer in FFmpeg: Matroska,
      // MP4, MOV, NUT and AVI all reject/tag it as rawvideo, so it cannot be
      // offered as a transcode target.  Raw .jxl image export belongs to the
      // picture workbench instead.
    }
    list << makeOption("copy", "Stream copy · Copy") << makeOption("none", "No video stream");
  }
  return filterAvailableCodecs(list);
}

QVariantList FFmpegService::compatibleAudioCodecs(const QString &container) const {
  const QString c = container.toLower();
  QVariantList list;

  if (c == "webm") {
    list << makeOption("libopus", "Opus · libopus") << makeOption("libvorbis", "Vorbis · libvorbis")
         << makeOption("copy", "Stream copy · Copy") << makeOption("none", "No audio stream");
  } else if (c == "mp3") {
    list << makeOption("libmp3lame", "MP3 · libmp3lame") << makeOption("copy", "Stream copy · Copy");
  } else if (c == "mp2") {
    list << makeOption("mp2", "MPEG Audio Layer II") << makeOption("copy", "Stream copy · Copy");
  } else if (c == "spx") {
    list << makeUncommonOption("libspeex", "Speex · libspeex") << makeOption("copy", "Stream copy · Copy");
  } else if (c == "dts") {
    list << makeUncommonOption("dca", "DTS · dca") << makeOption("copy", "Stream copy · Copy");
  } else if (c == "m4a") {
    list << makeOption("aac", "AAC") << makeOption("alac", "ALAC · lossless")
         << makeOption("copy", "Stream copy · Copy");
  } else if (c == "aac") {
    list << makeOption("aac", "AAC") << makeOption("copy", "Stream copy · Copy");
  } else if (c == "flac") {
    list << makeOption("flac", "FLAC · lossless") << makeOption("copy", "Stream copy · Copy");
  } else if (c == "wav") {
    list << makeOption("pcm_s16le", "PCM 16-bit") << makeOption("pcm_s24le", "PCM 24-bit")
         << makeOption("pcm_s32le", "PCM 32-bit") << makeOption("pcm_f32le", "PCM 32-bit Float")
         << makeUncommonOption("pcm_u8", "PCM 8-bit · pcm_u8") << makeOption("adpcm_ima_wav", "IMA ADPCM")
         << makeUncommonOption("adpcm_ms", "Microsoft ADPCM · adpcm_ms")
         // WAV's WAVE-tag table only knows GSM 6.10 (= gsm_ms), so the
         // libgsm option is transparently encoded with libgsm_ms at 8 kHz mono.
         << makeUncommonOption("libgsm", "GSM 6.10 · libgsm") << makeOption("pcm_alaw", "G.711 A-law")
         << makeOption("pcm_mulaw", "G.711 μ-law") << makeOption("mp2", "MPEG Audio Layer II");
  } else if (c == "aiff" || c == "au") {
    list << makeOption("pcm_s16be", "PCM 16-bit BE") << makeOption("pcm_s24be", "PCM 24-bit BE");
  } else if (c == "caf") {
    list << makeOption("alac", "ALAC · lossless") << makeOption("pcm_s16le", "PCM 16-bit");
  } else if (c == "ogg" || c == "ogv") {
    list << makeOption("libvorbis", "Vorbis · libvorbis") << makeOption("libopus", "Opus · libopus")
         << makeOption("flac", "FLAC · lossless") << makeUncommonOption("libspeex", "Speex · libspeex");
  } else if (c == "opus") {
    list << makeOption("libopus", "Opus · libopus") << makeOption("copy", "Stream copy · Copy");
  } else if (c == "ac3") {
    list << makeOption("ac3", "Dolby AC-3") << makeOption("copy", "Stream copy · Copy");
  } else if (c == "wma" || c == "wmv" || c == "asf") {
    list << makeOption("wmav2", "WMAv2") << makeOption("wmav1", "WMAv1 · wmav1")
         << makeOption("libmp3lame", "MP3 · libmp3lame") << makeOption("copy", "Stream copy · Copy");
  } else if (c == "amr") {
    list << makeOption("libopencore_amrnb", "AMR-NB");
  } else if (c == "apv" || c == "m1v") {
    list << makeOption("none", "No audio stream");
  } else if (c == "wv") {
    list << makeOption("wavpack", "WavPack · lossless");
  } else if (c == "mpg" || c == "vob") {
    list << makeOption("mp2", "MPEG Audio Layer II") << makeOption("ac3", "Dolby AC-3")
         << makeOption("copy", "Stream copy · Copy");
  } else if (c == "mxf") {
    list << makeOption("pcm_s16le", "PCM 16-bit") << makeOption("pcm_s24le", "PCM 24-bit");
  } else if (c == "3gp") {
    list << makeOption("aac", "AAC") << makeOption("libopencore_amrnb", "AMR-NB")
         << makeOption("copy", "Stream copy · Copy");
  } else if (c == "flv" || c == "f4v") {
    list << makeOption("aac", "AAC") << makeOption("libmp3lame", "MP3 · libmp3lame");
    // Nellymoser is the classic FLV speech codec (mono, fixed bitrate). It is
    // not a legal F4V/MP4 audio codec, so keep it FLV-only.
    if (c == "flv")
      list << makeUncommonOption("nellymoser", "Nellymoser · nellymoser");
    list << makeOption("copy", "Stream copy · Copy") << makeOption("none", "No audio stream");
  } else if (c == "mov") {
    list << makeOption("aac", "AAC") << makeOption("alac", "ALAC · lossless")
         << makeOption("libmp3lame", "MP3 · libmp3lame") << makeOption("ac3", "Dolby AC-3")
         << makeOption("eac3", "Dolby Digital Plus · E-AC-3") << makeOption("pcm_s16le", "PCM 16-bit")
         << makeOption("pcm_s24le", "PCM 24-bit") << makeOption("mp2", "MPEG Audio Layer II")
         << makeOption("copy", "Stream copy · Copy") << makeOption("none", "No audio stream");
  } else if (c == "m4v") {
    list << makeOption("aac", "AAC") << makeOption("alac", "ALAC · lossless") << makeOption("ac3", "Dolby AC-3")
         << makeOption("eac3", "Dolby Digital Plus · E-AC-3") << makeOption("copy", "Stream copy · Copy")
         << makeOption("none", "No audio stream");
  } else if (c == "avi") {
    list << makeOption("libmp3lame", "MP3 · libmp3lame") << makeOption("aac", "AAC") << makeOption("ac3", "Dolby AC-3")
         << makeOption("pcm_s16le", "PCM 16-bit") << makeUncommonOption("pcm_u8", "PCM 8-bit · pcm_u8")
         << makeUncommonOption("adpcm_ms", "Microsoft ADPCM · adpcm_ms") << makeOption("mp2", "MPEG Audio Layer II")
         << makeOption("copy", "Stream copy · Copy") << makeOption("none", "No audio stream");
  } else if (c == "rm" || c == "rmvb") {
    list << makeOption("ac3", "Dolby AC-3") << makeOption("aac", "AAC")
         << makeUncommonOption("real_144", "RealAudio 1.0 · real_144") << makeOption("copy", "Stream copy · Copy")
         << makeOption("none", "No audio stream");
  } else if (c == "amv") {
    // The AMV muxer needs exactly one audio stream; adpcm_ima_amv is fixed at
    // 22050 Hz mono, so the argument builder forces those values.
    list << makeUncommonOption("adpcm_ima_amv", "ADPCM IMA AMV · adpcm_ima_amv");
  } else if (c == "ts") {
    list << makeOption("aac", "AAC") << makeOption("libmp3lame", "MP3 · libmp3lame") << makeOption("ac3", "Dolby AC-3")
         << makeOption("eac3", "Dolby Digital Plus · E-AC-3") << makeOption("mp2", "MPEG Audio Layer II")
         << makeOption("copy", "Stream copy · Copy") << makeOption("none", "No audio stream");
  } else if (c == "m3u8" || c == "m3u") {
    list << makeOption("aac", "AAC") << makeOption("libmp3lame", "MP3 · libmp3lame") << makeOption("ac3", "Dolby AC-3")
         << makeOption("copy", "Stream copy · Copy") << makeOption("none", "No audio stream");
  } else {
    // mp4, mkv, mka, nut
    list << makeOption("aac", "AAC") << makeOption("libopus", "Opus · libopus")
         << makeOption("libmp3lame", "MP3 · libmp3lame") << makeOption("flac", "FLAC · lossless")
         << makeOption("ac3", "Dolby AC-3") << makeOption("eac3", "Dolby Digital Plus · E-AC-3")
         << makeOption("alac", "ALAC · lossless") << makeOption("pcm_s16le", "PCM 16-bit");
    if (c == "mp4") {
      list << makeUncommonOption("libvorbis", "Vorbis · libvorbis") << makeUncommonOption("dca", "DTS · dca")
           << makeOption("pcm_s24le", "PCM 24-bit") << makeOption("pcm_s32le", "PCM 32-bit")
           << makeOption("pcm_f32le", "PCM 32-bit Float") << makeOption("pcm_s16be", "PCM 16-bit BE")
           << makeOption("pcm_s24be", "PCM 24-bit BE");
    }
    if (c == "mkv" || c == "mka" || c == "nut") {
      list << makeOption("pcm_s24le", "PCM 24-bit") << makeOption("pcm_f32le", "PCM 32-bit Float")
           << makeOption("wavpack", "WavPack · lossless") << makeOption("tta", "TTA · lossless")
           << makeOption("truehd", "Dolby TrueHD · lossless") << makeOption("mlp", "MLP · lossless")
           << makeUncommonOption("dca", "DTS · dca") << makeOption("libvorbis", "Vorbis · libvorbis")
           << makeUncommonOption("libspeex", "Speex · libspeex")
           // Matroska also has no GSM WAVE tag; see the WAV note above.
           << makeUncommonOption("libgsm", "GSM 6.10 · libgsm") << makeOption("mp2", "MPEG Audio Layer II");
    }
    list << makeOption("copy", "Stream copy · Copy") << makeOption("none", "No audio stream");
  }
  const auto markUncommon = [&list](const QString &id) {
    for (int i = 0; i < list.size(); ++i) {
      QVariantMap option = list.at(i).toMap();
      if (option.value(QStringLiteral("id")).toString() == id) {
        option[QStringLiteral("uncommon")] = true;
        // These are codec/container pairings that are valid but unusual, not
        // "non-mainstream codecs": tell the user the pairing is uncommon.
        option[QStringLiteral("uncommonReason")] = QStringLiteral("container");
        list[i] = option;
      }
    }
  };
  // Codec/container pairs that are technically valid but uncommon in the wild.
  if (c == "mp4") {
    markUncommon(QStringLiteral("libopus"));
    markUncommon(QStringLiteral("libmp3lame"));
    markUncommon(QStringLiteral("flac"));
    for (int i = 0; i < list.size(); ++i) {
      const QVariantMap option = list.at(i).toMap();
      if (option.value(QStringLiteral("id")).toString().startsWith(QStringLiteral("pcm_"))) {
        QVariantMap marked = option;
        marked[QStringLiteral("uncommon")] = true;
        list[i] = marked;
      }
    }
  }
  if (c == "avi")
    markUncommon(QStringLiteral("aac"));
  if (c != "mpg" && c != "vob" && c != "ts" && c != "mp2") {
    markUncommon(QStringLiteral("mp2"));
  }
  return filterAvailableCodecs(list);
}

QVariantList FFmpegService::encoderPresets(const QString &videoCodec) const {
  QVariantList list;
  const QString c = videoCodec.trimmed().toLower();
  if (c == "libx264" || c == "libx265") {
    list << makeOption("auto", "auto") << makeOption("ultrafast", "ultrafast") << makeOption("superfast", "superfast")
         << makeOption("veryfast", "veryfast") << makeOption("faster", "faster") << makeOption("fast", "fast")
         << makeOption("medium", "medium") << makeOption("slow", "slow") << makeOption("slower", "slower")
         << makeOption("veryslow", "veryslow");
  } else if (c.endsWith("_nvenc")) {
    list << makeOption("auto", "auto") << makeOption("p1", "p1 · fastest") << makeOption("p2", "p2")
         << makeOption("p3", "p3") << makeOption("p4", "p4 · balanced") << makeOption("p5", "p5")
         << makeOption("p6", "p6") << makeOption("p7", "p7 · best quality");
  } else if (c.endsWith("_qsv")) {
    list << makeOption("auto", "auto") << makeOption("veryfast", "veryfast") << makeOption("faster", "faster")
         << makeOption("fast", "fast") << makeOption("medium", "medium") << makeOption("slow", "slow")
         << makeOption("slower", "slower") << makeOption("veryslow", "veryslow");
  } else if (c.endsWith("_amf")) {
    list << makeOption("auto", "auto") << makeOption("speed", "speed · prefer speed")
         << makeOption("balanced", "balanced · balanced") << makeOption("quality", "quality · prefer quality");
  } else if (c == "libsvtav1") {
    list << makeOption("auto", "auto") << makeOption("12", "12 · fastest") << makeOption("10", "10")
         << makeOption("8", "8") << makeOption("6", "6 · balanced") << makeOption("4", "4") << makeOption("2", "2")
         << makeOption("0", "0 · best quality");
  } else if (c == "libaom-av1") {
    list << makeOption("auto", "auto") << makeOption("8", "8 · fastest") << makeOption("6", "6")
         << makeOption("4", "4 · balanced") << makeOption("2", "2") << makeOption("0", "0 · best quality");
  } else if (c == "librav1e") {
    list << makeOption("auto", "auto") << makeOption("10", "10 · fastest") << makeOption("8", "8")
         << makeOption("6", "6") << makeOption("5", "5 · balanced") << makeOption("3", "3")
         << makeOption("1", "1 · best quality");
  } else if (c == "libvpx-vp9" || c == "libvpx") {
    list << makeOption("auto", "auto") << makeOption("5", "5 · fastest") << makeOption("4", "4") << makeOption("3", "3")
         << makeOption("2", "2 · balanced") << makeOption("1", "1") << makeOption("0", "0 · best quality");
  } else if (c == "libvvenc") {
    list << makeOption("auto", "auto") << makeOption("faster", "faster") << makeOption("fast", "fast")
         << makeOption("medium", "medium") << makeOption("slow", "slow") << makeOption("slower", "slower");
  }
  return list;
}

int FFmpegService::cpuCoreCount() const { return qMax(1, QThread::idealThreadCount()); }

QVariantMap FFmpegService::videoCodecCapabilities(const QString &videoCodec) const {
  const QString c = videoCodec.trimmed().toLower();
  QVariantMap cap;

  const bool losslessOrFixed =
      (c == "ffv1" || c == "utvideo" || c == "magicyuv" || c == "huffyuv" || c == "prores_ks" || c == "dnxhd" ||
       c == "cfhd" || c == "vc2" || c == "libjxl_anim" ||
       // Classic bitstreams with fixed quantization / no rate-control knob:
       // Cinepak, MS Video 1, RPZA, SVQ1, DV, H.261 and AMV all ignore -b:v
       // and -crf, so the UI must hide both controls instead of pretending.
       c == "cinepak" || c == "msvideo1" || c == "rpza" || c == "svq1" || c == "dvvideo" || c == "h261" || c == "amv" ||
       // Lossless retro codecs: QuickTime Animation, ZIP Motion Blocks and
       // Flash Screen Video.
       c == "qtrle" || c == "zmbv" || c == "flashsv");
  const bool bitrateOnly =
      (c == "mpeg2video" || c == "mpeg1video" || c == "mpeg4" || c == "wmv2" || c == "flv" || c == "libtheora" ||
       c == "mjpeg" ||
       // MPEG-4/H.263/RealVideo generation encoders only take a target bitrate.
       c == "msmpeg4v2" || c == "msmpeg4" || c == "wmv1" || c == "h263" || c == "h263p" || c == "rv10" || c == "rv20");

  cap["supportsRateControl"] = !losslessOrFixed && c != "copy" && c != "none";
  cap["supportsCrf"] = !losslessOrFixed && !bitrateOnly && c != "copy" && c != "none";

  QString crfLabel = QStringLiteral("CRF");
  int crfMin = 14, crfMax = 35, crfDefault = 23;
  if (c == "libsvtav1" || c == "libaom-av1" || c == "libvpx-vp9" || c == "libvpx") {
    crfLabel = QStringLiteral("CRF");
    crfMin = 16;
    crfMax = 45;
    crfDefault = 30;
  } else if (c == "librav1e") {
    crfLabel = QStringLiteral("QP");
    crfMin = 20;
    crfMax = 180;
    crfDefault = 100;
  } else if (c.endsWith("_nvenc")) {
    crfLabel = QStringLiteral("CQ");
    crfMin = 14;
    crfMax = 40;
    crfDefault = 23;
  } else if (c.endsWith("_qsv")) {
    crfLabel = QStringLiteral("Global Quality");
    crfMin = 14;
    crfMax = 40;
    crfDefault = 23;
  } else if (c.endsWith("_vaapi") || c.endsWith("_vulkan") || c.endsWith("_amf") || c == "libvvenc") {
    crfLabel = QStringLiteral("QP");
    crfMin = 14;
    crfMax = 42;
    crfDefault = 24;
  }
  cap["crfLabel"] = crfLabel;
  cap["crfMin"] = crfMin;
  cap["crfMax"] = crfMax;
  cap["crfDefault"] = crfDefault;

  QStringList pixFmts;
  if (c == "copy" || c == "none" || c.endsWith("_vaapi") || c.endsWith("_vulkan")) {
    // Hardware surface upload handles pixel format internally
  } else if (c == "libx264") {
    pixFmts = {"auto", "yuv420p", "yuv422p", "yuv444p", "yuv420p10le"};
  } else if (c == "libx265" || c == "libsvtav1" || c == "libaom-av1" || c == "libvpx-vp9" || c == "librav1e" ||
             c == "libvvenc") {
    pixFmts = {"auto", "yuv420p", "yuv420p10le", "yuv422p10le", "yuv444p", "yuv444p10le"};
  } else if (c.endsWith("_nvenc") || c.endsWith("_qsv") || c.endsWith("_amf") || c.endsWith("_videotoolbox")) {
    pixFmts = {"auto", "nv12", "p010le"};
  } else if (c == "prores_ks") {
    pixFmts = {"auto", "yuv422p10le", "yuv444p10le", "yuva444p10le"};
  } else if (c == "dnxhd") {
    pixFmts = {"auto", "yuv422p", "yuv422p10le", "yuv444p10le"};
  } else if (c == "cfhd") {
    pixFmts = {"auto", "yuv422p10le", "gbrp12le", "gbrap12le"};
  } else if (c == "ffv1") {
    pixFmts = {"auto", "yuv420p", "yuv422p10le", "yuv444p10le", "bgra", "rgb48le"};
  } else if (c == "utvideo" || c == "magicyuv" || c == "huffyuv") {
    pixFmts = {"auto", "yuv420p", "yuv422p", "rgb24", "rgba"};
  } else if (c == "cinepak") {
    // Cinepak only carries 24-bit RGB or 8-bit grayscale.
    pixFmts = {"auto", "rgb24", "gray"};
  } else if (c == "msvideo1") {
    pixFmts = {"auto", "rgb555le"};
  } else if (c == "qtrle") {
    // QuickTime Animation is lossless and supports an alpha channel via argb.
    pixFmts = {"auto", "rgb24", "argb", "rgb555be", "gray"};
  } else if (c == "rpza") {
    pixFmts = {"auto", "rgb555be"};
  } else if (c == "svq1") {
    pixFmts = {"auto", "yuv410p"};
  } else if (c == "zmbv") {
    pixFmts = {"auto", "bgr0", "rgb555le", "rgb565le", "pal8"};
  } else if (c == "flashsv") {
    pixFmts = {"auto", "bgr24"};
  } else if (c == "dvvideo") {
    // NTSC DV is 4:1:1 (yuv411p), PAL DV is 4:2:0 (yuv420p). 4:2:2 is legal
    // only for the DVCPRO profiles, so do not advertise it for the default
    // 720x480/720x576 frame geometries.
    pixFmts = {"auto", "yuv411p", "yuv420p"};
  } else if (c == "amv") {
    pixFmts = {"auto", "yuvj420p"};
  } else if (c == "mjpeg") {
    pixFmts = {"auto", "yuvj420p", "yuvj422p", "yuvj444p"};
  } else {
    pixFmts = {"auto", "yuv420p"};
  }
  cap["pixFmts"] = pixFmts;

  QString parallelMode;
  if (c == "libvpx-vp9" || c == "libvpx" || c == "libaom-av1") {
    parallelMode = QStringLiteral("tile_rowmt");
  } else if (c == "libsvtav1") {
    parallelMode = QStringLiteral("svt_tile");
  } else if (c == "librav1e") {
    parallelMode = QStringLiteral("rav1e_tiles");
  } else if (c == "ffv1") {
    parallelMode = QStringLiteral("ffv1_slices");
  }
  cap["parallelMode"] = parallelMode;
  return cap;
}

QVariantMap FFmpegService::audioCodecCapabilities(const QString &audioCodec) const {
  const QString c = audioCodec.trimmed().toLower();
  QVariantMap cap;

  const bool lossless = (c == "flac" || c == "alac" || c == "wavpack" || c == "tta" || c == "truehd" || c == "mlp" ||
                         c.startsWith("pcm_") || c == "adpcm_ima_wav" || c == "g722");
  // Retro speech codecs have a fixed bitrate (or a fixed sample rate) and
  // ignore -b:a, so the UI must not offer a bitrate box for them.
  const bool fixedBitrate = (c == "adpcm_ms" || c == "libgsm" || c == "libgsm_ms" || c == "nellymoser" ||
                             c == "real_144" || c == "adpcm_ima_amv");
  cap["lossless"] = lossless;
  cap["supportsBitrate"] = !lossless && !fixedBitrate && c != "copy" && c != "none" && c != "libopencore_amrnb";
  cap["supportsVbrQuality"] = (c == "libmp3lame" || c == "libvorbis");
  cap["vbrMin"] = 0;
  cap["vbrMax"] = (c == "libvorbis") ? 10 : 9;
  cap["vbrDefault"] = (c == "libvorbis") ? 5 : 2;
  cap["vbrHigherIsBetter"] = (c == "libvorbis");
  cap["supportsCompressionLevel"] = (c == "flac" || c == "wavpack");
  cap["compressionMax"] = (c == "flac") ? 12 : 8;
  cap["compressionDefault"] = (c == "flac") ? 5 : 2;
  cap["isOpus"] = (c == "libopus");
  cap["isAac"] = (c == "aac");
  // MP2 (MPEG-1/2 Layer II) only allows 32..384 kbps. The custom bitrate
  // field uses this to clamp itself, and buildTranscodeArgs() clamps again
  // for callers that build arguments directly.
  cap["maxBitrate"] = (c == "mp2") ? 384 : 0;
  return cap;
}

bool FFmpegService::canStreamCopy(const QString &container, const QString &sourceCodec, bool isVideo) const {
  const QString c = container.toLower();
  const QString s = sourceCodec.toLower();
  if (s.isEmpty())
    return false;

  if (c == "mkv" || c == "mka" || c == "nut")
    return true;

  if (isVideo) {
    if (c == "webm")
      return s == "vp8" || s == "vp9" || s == "av1";
    if (c == "mp4")
      return s == "h264" || s == "hevc" || s == "av1" || s == "vp9" || s == "mpeg4" || s == "mpeg2video" ||
             s == "mpeg1video" || s == "mjpeg" || s == "vvc" || s == "apv";
    if (c == "mov")
      return s == "h264" || s == "hevc" || s == "mpeg4" || s == "prores" || s == "dnxhd" || s == "cfhd" || s == "apv" ||
             s == "cinepak" || s == "qtrle" || s == "rpza" || s == "svq1" || s == "h263";
    if (c == "m4v")
      return s == "h264" || s == "mpeg4";
    if (c == "flv")
      return s == "h264" || s == "flv1" || s == "flashsv";
    if (c == "f4v")
      return s == "h264";
    if (c == "ts")
      return s == "h264" || s == "hevc" || s == "mpeg2video" || s == "vvc";
    if (c == "ogv")
      return s == "theora" || s == "vp8";
    if (c == "wmv" || c == "asf")
      return s == "wmv1" || s == "wmv2" || s == "wmv3" || s == "msmpeg4v2" || s == "msmpeg4v3" || s == "h264" ||
             s == "mpeg4";
    if (c == "mpg" || c == "vob")
      return s == "mpeg2video" || s == "mpeg1video";
    if (c == "3gp")
      return s == "h264" || s == "mpeg4" || s == "h263";
    if (c == "rm" || c == "rmvb")
      return s == "rv10" || s == "rv20";
    if (c == "amv")
      return s == "amv";
    if (c == "m1v")
      return s == "mpeg1video";
    if (c == "m3u8" || c == "m3u") {
      return s == "h264" || s == "hevc";
    }
    if (c == "mxf")
      return s == "mpeg2video" || s == "h264" || s == "dnxhd" || s == "dirac";
    if (c == "avi")
      return s == "h264" || s == "mpeg4" || s == "mjpeg" || s == "ffv1" || s == "utvideo" || s == "magicyuv" ||
             s == "huffyuv" || s == "cfhd" || s == "cinepak" || s == "msvideo1" || s == "msmpeg4v2" ||
             s == "msmpeg4v3" || s == "wmv1" || s == "h263" || s == "h263p" || s == "zmbv" || s == "dvvideo" ||
             s == "h261" || s == "amv";
    return false;
  } else {
    if (c == "webm")
      return s == "opus" || s == "vorbis";
    if (c == "mp4")
      return s == "aac" || s == "mp3" || s == "opus" || s == "vorbis" || s == "alac" || s == "ac3" || s == "eac3" ||
             s == "flac" || s == "dts" || s.startsWith("pcm_");
    if (c == "mov")
      return s == "aac" || s == "mp3" || s == "mp2" || s == "alac" || s == "ac3" || s == "eac3" || s.startsWith("pcm_");
    if (c == "m4v")
      return s == "aac" || s == "alac" || s == "ac3" || s == "eac3";
    if (c == "m4a")
      return s == "aac" || s == "alac";
    if (c == "aac")
      return s == "aac";
    if (c == "mp3")
      return s == "mp3";
    if (c == "mp2")
      return s == "mp2";
    if (c == "flac")
      return s == "flac";
    if (c == "ogg" || c == "ogv")
      return s == "vorbis" || s == "opus" || s == "flac" || s == "speex";
    if (c == "opus")
      return s == "opus";
    if (c == "ac3")
      return s == "ac3";
    if (c == "wma" || c == "wmv" || c == "asf")
      return s == "wmav1" || s == "wmav2" || s == "mp3";
    if (c == "flv" || c == "f4v")
      return s == "aac" || s == "mp3" || (c == "flv" && s == "nellymoser");
    if (c == "avi")
      return s == "mp3" || s == "aac" || s == "ac3" || s == "mp2" || s == "adpcm_ms" || s.startsWith("pcm_");
    if (c == "rm" || c == "rmvb")
      return s == "ac3" || s == "aac" || s == "ra_144";
    if (c == "amv")
      return s == "adpcm_ima_amv";
    if (c == "spx")
      return s == "speex";
    if (c == "dts")
      return s == "dts";
    if (c == "m3u8" || c == "m3u") {
      return s == "aac" || s == "mp3" || s == "ac3";
    }
    if (c == "ts")
      return s == "aac" || s == "mp3" || s == "ac3" || s == "eac3" || s == "mp2";
    if (c == "mpg" || c == "vob")
      return s == "mp2" || s == "ac3";
    if (c == "wav") {
      return s.startsWith("pcm_") || s == "adpcm_ms" || s == "mp2" || s == "gsm" || s == "gsm_ms";
    }
    if (c == "aiff" || c == "au" || c == "mxf")
      return s.startsWith("pcm_");
    return false;
  }
}

QVariantList FFmpegService::scalingAlgorithms() const {
  return {makeOption("lanczos", "Lanczos · sharp"),
          makeOption("bicubic", "Bicubic · cubic"),
          makeOption("bilinear", "Bilinear · linear"),
          makeOption("single_pixel", "Point sample · single pixel"),
          makeOption("box_average", "Box average · block mean"),
          makeOption("neighbor", "Nearest · crisp pixels"),
          makeOption("spline", "Spline · spline"),
          makeOption("area", "Area · anti-aliased")};
}

QStringList FFmpegService::buildVideoFilters(const QVariantMap &opts, bool forPreview, bool appendVaapiUpload) const {
  QStringList vfilters;

  // 1. Video Crop
  const int cropW = opts.value("cropW", 0).toInt();
  const int cropH = opts.value("cropH", 0).toInt();
  if (cropW > 0 && cropH > 0) {
    const int cropX = qMax(0, opts.value("cropX", 0).toInt());
    const int cropY = qMax(0, opts.value("cropY", 0).toInt());
    vfilters << QStringLiteral("crop=%1:%2:%3:%4").arg(cropW).arg(cropH).arg(cropX).arg(cropY);
  }

  // 2. Rotate & Flip
  const int rot = opts.value("rotateDeg", 0).toInt();
  if (rot == 90)
    vfilters << QStringLiteral("transpose=1");
  else if (rot == -90 || rot == 270)
    vfilters << QStringLiteral("transpose=2");
  else if (rot == 180 || rot == -180)
    vfilters << QStringLiteral("hflip,vflip");
  if (opts.value("flipH", false).toBool())
    vfilters << QStringLiteral("hflip");
  if (opts.value("flipV", false).toBool())
    vfilters << QStringLiteral("vflip");

  // 3. Scale + Aspect Ratio Fit Mode (in preview cap at 640px wide & force even dimensions >= 2 for x264/yuv420p!)
  if (forPreview) {
    vfilters << QStringLiteral("scale='max(2,min(640,trunc(iw/2)*2))':-2:flags=bilinear");
  } else {
    const int w = opts.value("width", 0).toInt();
    const int h = opts.value("height", 0).toInt();
    if (w > 0 || h > 0) {
      const QString algo = sanitizeScaleAlgo(opts.value("scaleAlgo", "lanczos").toString());
      const QString aspectMode = opts.value("aspectMode", "stretch").toString();
      if (w > 0 && h > 0 && aspectMode == "crop") {
        vfilters << QStringLiteral("scale=%1:%2:force_original_aspect_ratio=increase:flags=%3").arg(w).arg(h).arg(algo);
        vfilters << QStringLiteral("crop=%1:%2").arg(w).arg(h);
      } else if (w > 0 && h > 0 && aspectMode == "pad") {
        QString padCol = opts.value("padColor", "#000000").toString();
        if (padCol.startsWith('#'))
          padCol = QStringLiteral("0x") + padCol.mid(1);
        vfilters << QStringLiteral("scale=%1:%2:force_original_aspect_ratio=decrease:flags=%3").arg(w).arg(h).arg(algo);
        vfilters << QStringLiteral("pad=%1:%2:(ow-iw)/2:(oh-ih)/2:color=%3").arg(w).arg(h).arg(padCol);
      } else {
        const QString wStr = w > 0 ? QString::number(w) : QStringLiteral("-2");
        const QString hStr = h > 0 ? QString::number(h) : QStringLiteral("-2");
        vfilters << QStringLiteral("scale=%1:%2:flags=%3").arg(wStr, hStr, algo);
      }
    }
  }

  // 4. Color EQ (brightness / contrast / saturation)
  const int vBright = opts.value("brightness", 0).toInt();
  const int vContrast = opts.value("contrast", 0).toInt();
  const int vSat = opts.value("saturation", 0).toInt();
  if (vBright != 0 || vContrast != 0 || vSat != 0) {
    const double br = qBound(-1.0, vBright / 100.0, 1.0);
    const double ct = qBound(0.1, 1.0 + vContrast / 100.0, 2.5);
    const double st = qBound(0.0, 1.0 + vSat / 100.0, 3.0);
    vfilters << QStringLiteral("eq=brightness=%1:contrast=%2:saturation=%3")
                    .arg(br, 0, 'f', 2)
                    .arg(ct, 0, 'f', 2)
                    .arg(st, 0, 'f', 2);
  }

  // 5. Video Filter Presets + Blur + Sharpen
  const QString vFilter = opts.value("filterPreset", "none").toString();
  if (vFilter == "grayscale") {
    vfilters << QStringLiteral("hue=s=0");
  } else if (vFilter == "sepia") {
    vfilters << QStringLiteral("colorchannelmixer=.393:.769:.189:0:.349:.686:.168:0:.272:.534:.131");
  } else if (vFilter == "invert") {
    vfilters << QStringLiteral("negate");
  } else if (vFilter == "cool") {
    vfilters << QStringLiteral("colorbalance=bs=0.18:bm=0.12:rs=-0.08");
  } else if (vFilter == "warm") {
    vfilters << QStringLiteral("colorbalance=rs=0.15:rm=0.10:bs=-0.10");
  }

  const int vBlur = opts.value("blurRadius", 0).toInt();
  if (vBlur > 0) {
    const int r = qBound(1, vBlur, 20);
    const QString blurAlgo = opts.value("blurAlgo", "gaussian").toString();
    if (blurAlgo == QStringLiteral("box")) {
      vfilters << QStringLiteral("boxblur=luma_radius='min(%1,max(1,trunc(min(iw,ih)/2)-1))':luma_power=1").arg(r);
    } else if (blurAlgo == QStringLiteral("avg")) {
      vfilters << QStringLiteral("avgblur=sizeX=%1:sizeY=%1").arg(r);
    } else {
      vfilters << QStringLiteral("gblur=sigma=%1").arg(r);
    }
  }
  const int vSharpen = opts.value("sharpen", 0).toInt();
  if (vSharpen > 0) {
    const double amt = (qBound(0, vSharpen, 100) / 100.0) * 2.0;
    vfilters << QStringLiteral("unsharp=5:5:%1:5:5:0.0").arg(amt, 0, 'f', 2);
  }

  if (opts.value("reverseVideo", false).toBool()) {
    double trimDur = 0.0;
    if (forPreview) {
      trimDur = qBound(1.0, opts.value("previewDurationSec", 8.0).toDouble(), 15.0);
    } else {
      const double startTime = qMax(0.0, opts.value("startTime", 0.0).toDouble());
      const double endTime = opts.value("endTime", 0.0).toDouble();
      if (endTime > startTime && endTime > 0.0) {
        trimDur = endTime - startTime;
      }
    }
    if (trimDur > 0.0) {
      vfilters << QStringLiteral("trim=duration=%1").arg(trimDur, 0, 'f', 3) << QStringLiteral("setpts=PTS-STARTPTS");
    }
    vfilters << QStringLiteral("reverse");
  }

  if (appendVaapiUpload) {
    vfilters << QStringLiteral("format=nv12") << QStringLiteral("hwupload");
  }

  return vfilters;
}

QStringList FFmpegService::buildAudioFilters(const QVariantMap &opts, bool forPreview) const {
  Q_UNUSED(forPreview);
  QStringList afilters;

  // 1. Musical 5-band Equalizer (Low-Shelf 100Hz, Bells 250Hz / 1kHz / 3.5kHz, High-Shelf 8kHz)
  const QVariantList eqBands = opts.value("eqBands").toList();
  if (eqBands.size() >= 1 && !qFuzzyIsNull(eqBands[0].toDouble())) {
    afilters << QStringLiteral("bass=g=%1:f=100:w=0.6").arg(eqBands[0].toDouble(), 0, 'f', 1);
  }
  if (eqBands.size() >= 2 && !qFuzzyIsNull(eqBands[1].toDouble())) {
    afilters << QStringLiteral("equalizer=f=250:t=o:w=1.4:g=%1").arg(eqBands[1].toDouble(), 0, 'f', 1);
  }
  if (eqBands.size() >= 3 && !qFuzzyIsNull(eqBands[2].toDouble())) {
    afilters << QStringLiteral("equalizer=f=1000:t=o:w=1.4:g=%1").arg(eqBands[2].toDouble(), 0, 'f', 1);
  }
  if (eqBands.size() >= 4 && !qFuzzyIsNull(eqBands[3].toDouble())) {
    afilters << QStringLiteral("equalizer=f=3500:t=o:w=1.4:g=%1").arg(eqBands[3].toDouble(), 0, 'f', 1);
  }
  if (eqBands.size() >= 5 && !qFuzzyIsNull(eqBands[4].toDouble())) {
    afilters << QStringLiteral("treble=g=%1:f=8000:w=0.6").arg(eqBands[4].toDouble(), 0, 'f', 1);
  }

  // 2. Dynamics: Compressor
  if (opts.value("compEnabled", false).toBool()) {
    const double threshDb = qBound(-40.0, opts.value("compThresholdDb", -18.0).toDouble(), 0.0);
    const double threshLin = qBound(0.001, qPow(10.0, threshDb / 20.0), 1.0);
    const double ratio = qBound(1.0, opts.value("compRatio", 4.0).toDouble(), 20.0);
    const double attack = qBound(1.0, opts.value("compAttackMs", 20.0).toDouble(), 500.0);
    const double release = qBound(10.0, opts.value("compReleaseMs", 250.0).toDouble(), 2000.0);
    const double makeupDb = qBound(0.0, opts.value("compMakeupDb", 2.0).toDouble(), 24.0);
    const double makeupLin = qBound(1.0, qPow(10.0, makeupDb / 20.0), 64.0);
    afilters << QStringLiteral("acompressor=threshold=%1:ratio=%2:attack=%3:release=%4:makeup=%5")
                    .arg(threshLin, 0, 'f', 4)
                    .arg(ratio, 0, 'f', 1)
                    .arg(attack, 0, 'f', 1)
                    .arg(release, 0, 'f', 1)
                    .arg(makeupLin, 0, 'f', 3);
  }

  // 3. Lush Multi-Stage Audible Reverb (cascaded aecho reflections so Room/Hall/Plate/Cathedral sound genuinely
  // distinct!)
  const QString reverbPreset = opts.value("reverbPreset", "none").toString();
  const int reverbWetPct = qBound(0, opts.value("reverbWet", 35).toInt(), 100);
  if (reverbPreset != "none" && reverbWetPct > 0) {
    // Audible wet response curve (35% -> ~0.58 effective gain so reverb is immediately clear and musical!)
    const double wet = qBound(0.15, 0.30 + 0.70 * (reverbWetPct / 100.0), 1.0);
    auto fmtDecays = [wet](const QList<double> &base) {
      QStringList out;
      for (double d : base) {
        out << QString::number(qBound(0.05, d * wet, 0.90), 'f', 2);
      }
      return out.join('|');
    };

    if (reverbPreset == "room") {
      afilters << QStringLiteral("aecho=0.8:0.88:35|72|118:%1").arg(fmtDecays({0.58, 0.40, 0.24}));
    } else if (reverbPreset == "hall") {
      afilters << QStringLiteral("aecho=0.8:0.88:60|125|210|320:%1").arg(fmtDecays({0.66, 0.50, 0.36, 0.24}));
      afilters << QStringLiteral("aecho=0.8:0.86:45|95:%1").arg(fmtDecays({0.46, 0.28}));
    } else if (reverbPreset == "plate") {
      afilters << QStringLiteral("aecho=0.8:0.88:22|48|82|130:%1").arg(fmtDecays({0.64, 0.48, 0.34, 0.22}));
      afilters << QStringLiteral("aecho=0.8:0.86:31|67:%1").arg(fmtDecays({0.42, 0.24}));
    } else if (reverbPreset == "cathedral") {
      afilters << QStringLiteral("aecho=0.8:0.90:90|190|330|490:%1").arg(fmtDecays({0.74, 0.58, 0.44, 0.32}));
      afilters << QStringLiteral("aecho=0.8:0.86:70|155:%1").arg(fmtDecays({0.54, 0.36}));
    } else { // custom
      const int d1 = qBound(15, opts.value("reverbDelayMs", 60).toInt(), 300);
      const int d2 = qRound(d1 * 1.65);
      const int d3 = qRound(d1 * 2.45);
      const double dec = qBound(0.10, opts.value("reverbDecay", 0.40).toDouble(), 0.88);
      afilters << QStringLiteral("aecho=0.8:0.88:%1|%2|%3:%4")
                      .arg(d1)
                      .arg(d2)
                      .arg(d3)
                      .arg(fmtDecays({qMin(0.88, dec * 1.15), dec * 0.82, dec * 0.52}));
    }
  }

  // 4. Master Volume Gain (the slider's bottom stop is a true mute)
  const double volDb = opts.value("volumeDb", 0.0).toDouble();
  if (volDb <= -60.0) {
    afilters << QStringLiteral("volume=0");
  } else if (!qFuzzyIsNull(volDb)) {
    afilters << QStringLiteral("volume=%1dB").arg(volDb, 0, 'f', 1);
  }

  // 5. Dynamics: Brickwall Limiter
  if (opts.value("limiterEnabled", false).toBool()) {
    const double ceilDb = qBound(-12.0, opts.value("limiterCeilingDb", -1.0).toDouble(), 0.0);
    const double ceilLin = qBound(0.0625, qPow(10.0, ceilDb / 20.0), 1.0);
    afilters << QStringLiteral("alimiter=limit=%1:attack=5:release=50").arg(ceilLin, 0, 'f', 4);
  }

  // 6. Dynamics: EBU R128 Loudness Normalization
  if (opts.value("loudnormEnabled", false).toBool()) {
    const double targetI = qBound(-24.0, opts.value("loudnormI", -14.0).toDouble(), -9.0);
    afilters << QStringLiteral("loudnorm=I=%1:TP=-1.5:LRA=11").arg(targetI, 0, 'f', 1);
  }

  // 7. Reverse Audio
  if (opts.value("reverseAudio", false).toBool()) {
    double trimDur = 0.0;
    if (forPreview) {
      trimDur = qBound(1.0, opts.value("previewDurationSec", 8.0).toDouble(), 15.0);
    } else {
      const double startTime = qMax(0.0, opts.value("startTime", 0.0).toDouble());
      const double endTime = opts.value("endTime", 0.0).toDouble();
      if (endTime > startTime && endTime > 0.0) {
        trimDur = endTime - startTime;
      }
    }
    if (trimDur > 0.0) {
      afilters << QStringLiteral("atrim=duration=%1").arg(trimDur, 0, 'f', 3) << QStringLiteral("asetpts=PTS-STARTPTS");
    }
    afilters << QStringLiteral("areverse");
  }

  return afilters;
}

QStringList FFmpegService::buildTranscodeArgs(const QVariantMap &opts) const {
  const QString inputPath = opts.value("inputPath").toString();
  const QString outputPath = opts.value("outputPath").toString();
  if (inputPath.isEmpty() || outputPath.isEmpty())
    return {};

  const QString container = opts.value("container").toString().toLower();
  const QString rawVideoCodec = opts.value("videoCodec", "libx264").toString();
  const QString audioCodec = opts.value("audioCodec", "aac").toString();
  const double startTime = qMax(0.0, opts.value("startTime", 0.0).toDouble());
  const double endTime = opts.value("endTime", 0.0).toDouble();
  const bool keepVideo = !isAudioOnlyContainer(container) && !rawVideoCodec.isEmpty() && rawVideoCodec != "none";
  const bool keepAudio = !audioCodec.isEmpty() && audioCodec != "none";
  if (!keepVideo && !keepAudio)
    return {};

  // An audio-only source (MP3, FLAC, ...) written into a video container still
  // needs a real picture track: synthesize black frames at the requested size
  // and frame rate instead of silently dropping the video stream.
  const bool hasVideoInput = opts.value("hasVideo", true).toBool();
  const bool synthVideo = keepVideo && !hasVideoInput;
  int synthW = 0;
  int synthH = 0;
  double synthFps = 0.0;
  if (synthVideo) {
    synthW = opts.value("width", 0).toInt();
    synthH = opts.value("height", 0).toInt();
    if (synthW < 2 || synthH < 2) {
      synthW = 1280;
      synthH = 720;
    }
    // Plenty of encoders reject odd dimensions.
    synthW -= synthW % 2;
    synthH -= synthH % 2;
    synthFps = opts.value("fps", 0.0).toDouble();
    if (synthFps <= 0.0)
      synthFps = 60.0;
  }

  const bool legacyHwAccel = opts.value("useHwAccel", false).toBool();
  const bool useHwDecode = (opts.contains("hwDecode") ? opts.value("hwDecode", false).toBool() : legacyHwAccel) &&
                           keepVideo && rawVideoCodec != "copy" && !synthVideo; // nothing to hardware-decode
  const bool useHwEncode = (opts.contains("hwEncode") ? opts.value("hwEncode", false).toBool() : legacyHwAccel) &&
                           keepVideo && rawVideoCodec != "copy";

  const bool isGifInput = QFileInfo(inputPath).suffix().compare(QStringLiteral("gif"), Qt::CaseInsensitive) == 0;

  // Automatically resolve hardware encoder from the API configured in Settings
  // only when hardware encoding is explicitly enabled!
  const QString hwApi = (useHwDecode || useHwEncode) ? activeHwApi() : QString();
  QString videoCodec = useHwEncode ? resolveHwEncoder(rawVideoCodec, hwApi) : rawVideoCodec;
  if (synthVideo && videoCodec == QStringLiteral("copy")) {
    // There is no picture to copy; encode the synthetic black frames instead.
    videoCodec = QStringLiteral("libx264");
  }
  // Subtitle plan: multi-track `subtitleTracks` wins; the legacy single
  // subtitlePath/subtitleMode/font/size keys are mapped into one track so
  // history entries keep working.  planSubtitleTracks() already resolved the
  // container/libass fallbacks and labelled them with a reason token.
  const QVariantList subtitlePlan = planSubtitleTracks(opts, container, keepVideo);
  QVariantList softTracks;
  QVariantList burnTracks;
  for (const QVariant &entry : subtitlePlan) {
    const QVariantMap track = entry.toMap();
    const QString mode = track.value(QStringLiteral("mode")).toString();
    if (mode == QStringLiteral("soft"))
      softTracks << track;
    else if (mode == QStringLiteral("burnMain") || mode == QStringLiteral("burnSub"))
      burnTracks << track;
  }
  const bool softSub = !softTracks.isEmpty();
  const bool burnSub = !burnTracks.isEmpty();
  if (burnSub && videoCodec == QStringLiteral("copy")) {
    // Burn-in changes the picture, so stream copy is impossible.  Pick a
    // software encoder the *current container* accepts instead of hardcoding
    // libx264 (WebM/OGV/M1V/AMV reject H.264 at write-header time).
    QString fallback = containerSoftwareVideoCodec(container);
    if (!m_availableEncoders.isEmpty() && !m_availableEncoders.contains(fallback)) {
      const QVariantList options = compatibleVideoCodecs(container);
      for (const QVariant &option : options) {
        const QString id = option.toMap().value(QStringLiteral("id")).toString();
        if (id.isEmpty() || id == QStringLiteral("copy") || id == QStringLiteral("none")) {
          continue;
        }
        fallback = id;
        break;
      }
    }
    videoCodec = std::move(fallback);
  }
  bool usingVaapiEnc = videoCodec.endsWith(QStringLiteral("_vaapi"));
  const bool usingVulkanEnc = videoCodec.endsWith(QStringLiteral("_vulkan"));
  bool vaapiSmallFallback = false;

  // VA-API hardware encoders require minimum dimensions of 128x128; fall back
  // to software when explicit target/crop dimensions or GIF source dimensions are below 128.
  if (usingVaapiEnc) {
    const int targetW = opts.value("width", 0).toInt();
    const int targetH = opts.value("height", 0).toInt();
    const int cropW = opts.value("cropW", 0).toInt();
    const int cropH = opts.value("cropH", 0).toInt();
    const bool smallScale = (targetW > 0 && targetW < 128) || (targetH > 0 && targetH < 128);
    const bool smallCrop = (targetW <= 0 && targetH <= 0 && cropW > 0 && cropH > 0 && (cropW < 128 || cropH < 128));
    bool smallGifSource = false;
    if (isGifInput && targetW <= 0 && targetH <= 0 && cropW <= 0 && cropH <= 0) {
      const QSize gifSize = QImageReader(inputPath).size();
      if (gifSize.isValid() && (gifSize.width() < 128 || gifSize.height() < 128)) {
        smallGifSource = true;
      }
    }
    if (smallScale || smallCrop || smallGifSource) {
      if (rawVideoCodec != videoCodec) {
        videoCodec = rawVideoCodec;
      } else if (videoCodec == "hevc_vaapi") {
        videoCodec = QStringLiteral("libx265");
      } else if (videoCodec == "av1_vaapi") {
        videoCodec = QStringLiteral("libsvtav1");
      } else if (videoCodec == "vp9_vaapi") {
        videoCodec = QStringLiteral("libvpx-vp9");
      } else {
        videoCodec = QStringLiteral("libx264");
      }
      usingVaapiEnc = false;
      vaapiSmallFallback = true;
    }
  }

  QStringList args;
  QString finalOutputPath = outputPath;
  args << QStringLiteral("-y");

  // Hardware acceleration device / decode flags (must appear before -i)
  if (usingVaapiEnc) {
#if !defined(Q_OS_WIN) && !defined(Q_OS_MAC)
    const QString vaDev = getSetting("ffmpeg/vaapi-device", "/dev/dri/renderD128");
    args << QStringLiteral("-vaapi_device") << (vaDev.isEmpty() ? QStringLiteral("/dev/dri/renderD128") : vaDev);
#endif
  } else if (usingVulkanEnc) {
    args << QStringLiteral("-init_hw_device") << QStringLiteral("vulkan");
  } else if (useHwDecode && !hwApi.isEmpty() && !vaapiSmallFallback) {
    if (hwApi == "amf") {
#if defined(Q_OS_WIN)
      args << QStringLiteral("-hwaccel") << QStringLiteral("d3d11va");
#endif
    } else {
      args << QStringLiteral("-hwaccel") << hwApi;
    }
  }

  const bool hasTrimDur = (endTime > startTime && endTime > 0.0);
  const int loopCount = qBound(1, opts.value("loopCount", 1).toInt(), 100);
  const double synthDur =
      synthVideo ? (hasTrimDur ? (endTime - startTime) : qMax(0.0, opts.value("durationSec", 0.0).toDouble())) : 0.0;

  if (loopCount > 1) {
    args << QStringLiteral("-stream_loop") << QString::number(loopCount - 1);
  }
  if (startTime > 0.0) {
    args << QStringLiteral("-ss") << QString::number(startTime, 'f', 3);
  }
  args << QStringLiteral("-i") << inputPath;
  if (synthVideo) {
    QString colorSrc = QStringLiteral("color=c=black:s=%1x%2:r=%3").arg(synthW).arg(synthH).arg(synthFps, 0, 'g', 6);
    if (synthDur > 0.0)
      colorSrc += QStringLiteral(":d=%1").arg(synthDur, 0, 'f', 3);
    args << QStringLiteral("-f") << QStringLiteral("lavfi") << QStringLiteral("-i") << colorSrc;
  }
  // Extra inputs for external soft-subtitle files; embedded tracks live in the
  // main input and are mapped through 0:s:N instead.
  int nextSubtitleInput = synthVideo ? 2 : 1;
  for (int i = 0; i < softTracks.size(); ++i) {
    QVariantMap track = softTracks.at(i).toMap();
    if (track.value(QStringLiteral("source")).toString() != QStringLiteral("external"))
      continue;
    // The picture is seeked to startTime, so the subtitle timeline has to be
    // seeked by the same amount or every line appears `startTime` seconds late.
    if (startTime > 0.0) {
      args << QStringLiteral("-ss") << QString::number(startTime, 'f', 3);
    }
    args << QStringLiteral("-i") << track.value(QStringLiteral("path")).toString();
    track[QStringLiteral("inputIndex")] = nextSubtitleInput++;
    softTracks[i] = track;
  }
  if (hasTrimDur) {
    args << QStringLiteral("-t") << QString::number(endTime - startTime, 'f', 3);
  }
  const auto appendSubtitleMap = [&args](const QVariantMap &track) {
    if (track.value(QStringLiteral("source")).toString() == QStringLiteral("embedded")) {
      args << QStringLiteral("-map")
           << QStringLiteral("0:s:%1").arg(track.value(QStringLiteral("streamIndex")).toInt());
    } else {
      args << QStringLiteral("-map") << QStringLiteral("%1:s:0").arg(track.value(QStringLiteral("inputIndex")).toInt());
    }
  };
  if (synthVideo) {
    // Keep the synthetic picture and the original audio as the output streams.
    args << QStringLiteral("-map") << QStringLiteral("1:v:0") << QStringLiteral("-map") << QStringLiteral("0:a:0?");
    for (const QVariant &track : std::as_const(softTracks))
      appendSubtitleMap(track.toMap());
    if (keepAudio)
      args << QStringLiteral("-shortest");
  } else if (softSub) {
    args << QStringLiteral("-map") << QStringLiteral("0:v:0");
    if (keepAudio)
      args << QStringLiteral("-map") << QStringLiteral("0:a:0?");
    for (const QVariant &track : std::as_const(softTracks))
      appendSubtitleMap(track.toMap());
  }
  if (!softSub) {
    // No soft subtitle was requested: never let FFmpeg's default stream
    // selection pull an embedded subtitle out of the source (burn-in already
    // renders it into the picture, and "no subtitles" must mean none).
    args << QStringLiteral("-sn");
  }

  // Video configuration
  if (!keepVideo) {
    args << QStringLiteral("-vn");
  } else {
    args << QStringLiteral("-c:v") << videoCodec;

    // Classic encoders need format-specific corrections (RGB pixel formats,
    // macroblock alignment, fixed DV/H.261 geometry) before the user's
    // "auto" settings reach FFmpeg.  The tuned copy is also what the video
    // filters see, so the scale/pad targets already match the encoder.
    QVariantMap videoOpts = opts;
    QString retroPixFmt;
    QString retroFpsArg;
    QStringList retroFilters;
    bool retroForcePixFmt = false;
    if (isRetroVideoCodec(videoCodec)) {
      const RetroVideoTune tune = tuneRetroVideo(videoCodec, opts);
      videoOpts = tune.opts;
      retroPixFmt = tune.pixFmt;
      retroFpsArg = tune.fpsArg;
      retroFilters = tune.filters;
      retroForcePixFmt = tune.forcePixFmt;
    }

    if (videoCodec != "copy") {
      const bool losslessVideo =
          (videoCodec == "ffv1" || videoCodec == "utvideo" || videoCodec == "magicyuv" || videoCodec == "huffyuv" ||
           videoCodec == "qtrle" || videoCodec == "zmbv" || videoCodec == "flashsv");
      const bool noRateControl = losslessVideo || isRetroFixedRateVideo(videoCodec);
      if (videoCodec == "ffv1") {
        args << QStringLiteral("-level") << QStringLiteral("3");
        const int slices = opts.value("ffv1Slices", 0).toInt();
        if (slices >= 4) {
          args << QStringLiteral("-slices") << QString::number(slices);
        }
      } else if (videoCodec == "dnxhd") {
        // The DNxHR profile decides bit depth and chroma: LB/SQ/HQ are 8-bit
        // 4:2:2, HQX is 10-bit 4:2:2 and 444 is 10-bit 4:4:4.  The capability
        // list offers 10-bit/444 pixel formats, so pick the matching profile
        // instead of always forcing dnxhr_hq (which aborts with
        // "pixel format is incompatible with DNxHR LB/SQ/HQ profile").
        const QString dnxPixFmt = opts.value("pixFmt").toString().toLower();
        QString dnxProfile = QStringLiteral("dnxhr_hq");
        if (dnxPixFmt.contains(QStringLiteral("444"))) {
          dnxProfile = QStringLiteral("dnxhr_444");
        } else if (dnxPixFmt.contains(QStringLiteral("10le")) || dnxPixFmt.contains(QStringLiteral("10be"))) {
          dnxProfile = QStringLiteral("dnxhr_hqx");
        }
        args << QStringLiteral("-profile:v") << dnxProfile;
      }

      // Encoder parallelism & CPU thread limits
      const int threads = opts.value("threads", 0).toInt();
      if (threads > 0) {
        args << QStringLiteral("-threads") << QString::number(threads);
      }
      if (videoCodec == "libx265" && threads > 0) {
        args << QStringLiteral("-x265-params") << QStringLiteral("pools=%1").arg(threads);
      } else if (videoCodec == "libsvtav1") {
        QStringList svtParams;
        if (threads > 0)
          svtParams << QStringLiteral("lp=%1").arg(threads);
        const int tc = opts.value("tileCols", 0).toInt();
        const int tr = opts.value("tileRows", 0).toInt();
        if (tc > 0)
          svtParams << QStringLiteral("tile-columns=%1").arg(tc);
        if (tr > 0)
          svtParams << QStringLiteral("tile-rows=%1").arg(tr);
        if (!svtParams.isEmpty()) {
          args << QStringLiteral("-svtav1-params") << svtParams.join(':');
        }
      } else if (videoCodec == "libvpx-vp9" || videoCodec == "libvpx" || videoCodec == "libaom-av1") {
        if (opts.value("rowMt", true).toBool()) {
          args << QStringLiteral("-row-mt") << QStringLiteral("1");
        }
        const int tc = opts.value("tileCols", 0).toInt();
        const int tr = opts.value("tileRows", 0).toInt();
        if (tc > 0)
          args << QStringLiteral("-tile-columns") << QString::number(tc);
        if (tr > 0)
          args << QStringLiteral("-tile-rows") << QString::number(tr);
      } else if (videoCodec == "librav1e") {
        const int rt = opts.value("rav1eTiles", 0).toInt();
        if (rt > 0)
          args << QStringLiteral("-tiles") << QString::number(rt);
      }

      const QString rateMode = opts.value("rateMode", "bitrate").toString();
      const bool retroBitrateOnly = isRetroBitrateOnlyVideo(videoCodec);
      if (!noRateControl && videoCodec != "dnxhd" && videoCodec != "cfhd" && videoCodec != "prores_ks") {
        if (rateMode == "bitrate" || retroBitrateOnly) {
          // MPEG-4 v2/v3, WMV1, H.263+ and RealVideo only expose target
          // bitrate control; force -b:v even if the caller left rateMode on
          // "crf" (the capability map hides CRF for these codecs anyway).
          const int kbps = opts.value("videoBitrateKbps", 4000).toInt();
          if (kbps > 0) {
            args << QStringLiteral("-b:v") << QStringLiteral("%1k").arg(kbps);
          }
        } else {
          const int crf = opts.value("crf", 23).toInt();
          if (videoCodec.endsWith("_nvenc")) {
            args << QStringLiteral("-rc") << QStringLiteral("vbr") << QStringLiteral("-cq") << QString::number(crf)
                 << QStringLiteral("-b:v") << QStringLiteral("0");
          } else if (videoCodec.endsWith("_qsv")) {
            args << QStringLiteral("-global_quality") << QString::number(crf);
          } else if (videoCodec == "av1_amf") {
            args << QStringLiteral("-rc") << QStringLiteral("qvbr") << QStringLiteral("-qvbr_quality_level")
                 << QString::number(crf);
          } else if (videoCodec.endsWith("_amf")) {
            args << QStringLiteral("-rc") << QStringLiteral("cqp") << QStringLiteral("-qp_i") << QString::number(crf)
                 << QStringLiteral("-qp_p") << QString::number(crf);
            if (videoCodec == "h264_amf") {
              args << QStringLiteral("-qp_b") << QString::number(crf);
            }
          } else if (videoCodec.endsWith("_vaapi") || videoCodec.endsWith("_vulkan") || videoCodec == "libvvenc" ||
                     videoCodec == "librav1e") {
            args << QStringLiteral("-qp") << QString::number(crf);
          } else if (videoCodec.endsWith("_videotoolbox")) {
            const int qv = qBound(1, 100 - crf * 2, 100);
            args << QStringLiteral("-q:v") << QString::number(qv);
          } else if (videoCodec == "libx264" || videoCodec == "libx265" || videoCodec == "libsvtav1" ||
                     videoCodec == "libvpx-vp9" || videoCodec == "libvpx" || videoCodec == "libaom-av1") {
            args << QStringLiteral("-crf") << QString::number(crf);
            if (videoCodec == "libvpx-vp9" || videoCodec == "libvpx") {
              args << QStringLiteral("-b:v") << QStringLiteral("0");
            }
          }
        }
      }

      const QString preset = opts.value("preset").toString();
      if (!preset.isEmpty() && preset != "auto") {
        bool isNum = false;
        preset.toInt(&isNum);
        if (videoCodec == "libx264" || videoCodec == "libx265") {
          args << QStringLiteral("-preset") << preset;
        } else if (videoCodec == "libvvenc") {
          static const QMap<QString, QString> vvMap = {
              {"ultrafast", "faster"}, {"superfast", "faster"}, {"veryfast", "faster"},
              {"faster", "faster"},    {"fast", "fast"},        {"medium", "medium"},
              {"slow", "slow"},        {"slower", "slower"},    {"veryslow", "slower"}};
          args << QStringLiteral("-preset") << vvMap.value(preset, "medium");
        } else if (videoCodec == "librav1e") {
          static const QMap<QString, QString> ravMap = {{"ultrafast", "10"}, {"veryfast", "8"}, {"fast", "6"},
                                                        {"medium", "5"},     {"slow", "3"},     {"veryslow", "1"}};
          args << QStringLiteral("-speed") << (isNum ? preset : ravMap.value(preset, "5"));
        } else if (videoCodec.endsWith("_nvenc")) {
          if (preset.size() == 2 && preset.startsWith('p') && preset[1].isDigit()) {
            args << QStringLiteral("-preset") << preset;
          } else {
            static const QMap<QString, QString> nvMap = {{"ultrafast", "p1"}, {"veryfast", "p2"}, {"fast", "p3"},
                                                         {"medium", "p4"},    {"slow", "p6"},     {"veryslow", "p7"}};
            args << QStringLiteral("-preset") << nvMap.value(preset, "p4");
          }
        } else if (videoCodec.endsWith("_qsv")) {
          static const QMap<QString, QString> qsvMap = {
              {"ultrafast", "veryfast"}, {"superfast", "veryfast"}, {"veryfast", "veryfast"},
              {"faster", "faster"},      {"fast", "fast"},          {"medium", "medium"},
              {"slow", "slow"},          {"slower", "slower"},      {"veryslow", "veryslow"}};
          args << QStringLiteral("-preset") << qsvMap.value(preset, "medium");
        } else if (videoCodec.endsWith("_vaapi")) {
          // FFmpeg 6.x (Ubuntu 24.04 and many distro packages) does not expose
          // -compression_level for VA-API encoders; sending it aborts the
          // whole encode ("Option not found"). Presets are ignored for VA-API
          // to keep hardware encoding working across FFmpeg versions.
        } else if (videoCodec.endsWith("_amf")) {
          QString q;
          if (preset == "speed" || preset == "balanced" || preset == "quality") {
            q = preset;
          } else {
            q = (preset == "ultrafast" || preset == "veryfast" || preset == "fast") ? QStringLiteral("speed")
                : (preset == "slow" || preset == "veryslow")                        ? QStringLiteral("quality")
                                                                                    : QStringLiteral("balanced");
          }
          args << QStringLiteral("-quality") << q;
        } else if (videoCodec == "libsvtav1") {
          static const QMap<QString, QString> svtMap = {{"ultrafast", "11"}, {"veryfast", "9"}, {"fast", "7"},
                                                        {"medium", "6"},     {"slow", "4"},     {"veryslow", "2"}};
          args << QStringLiteral("-preset") << (isNum ? preset : svtMap.value(preset, "6"));
        } else if (videoCodec == "libaom-av1") {
          static const QMap<QString, QString> aomMap = {{"ultrafast", "8"}, {"veryfast", "6"}, {"fast", "5"},
                                                        {"medium", "4"},    {"slow", "2"},     {"veryslow", "0"}};
          args << QStringLiteral("-cpu-used") << (isNum ? preset : aomMap.value(preset, "4"));
        } else if (videoCodec == "libvpx-vp9" || videoCodec == "libvpx") {
          static const QMap<QString, QString> vpMap = {{"ultrafast", "5"}, {"veryfast", "4"}, {"fast", "3"},
                                                       {"medium", "2"},    {"slow", "1"},     {"veryslow", "0"}};
          args << QStringLiteral("-cpu-used") << (isNum ? preset : vpMap.value(preset, "2"));
        }
      }

      // Manual crop is clamped to the source frame: a typed crop larger than
      // the picture makes the crop filter abort with "Invalid too big or non
      // positive size".  The caller may pass sourceWidth/sourceHeight; otherwise
      // probe once, and only when a manual crop is actually set.
      {
        const int cropW = videoOpts.value("cropW", 0).toInt();
        const int cropH = videoOpts.value("cropH", 0).toInt();
        if (cropW > 0 && cropH > 0 && !synthVideo) {
          int srcW = videoOpts.value("sourceWidth", 0).toInt();
          int srcH = videoOpts.value("sourceHeight", 0).toInt();
          if (srcW <= 0 || srcH <= 0) {
            const QVariantMap info = probeMedia(inputPath);
            if (srcW <= 0)
              srcW = info.value("displayWidth", 0).toInt();
            if (srcW <= 0)
              srcW = info.value("width", 0).toInt();
            if (srcH <= 0)
              srcH = info.value("displayHeight", 0).toInt();
            if (srcH <= 0)
              srcH = info.value("height", 0).toInt();
          }
          const int cropX = videoOpts.value("cropX", 0).toInt();
          const int cropY = videoOpts.value("cropY", 0).toInt();
          if (srcW > 0 && srcH > 0 &&
              (cropW > srcW || cropH > srcH || cropX + cropW > srcW || cropY + cropH > srcH || cropX < 0 ||
               cropY < 0)) {
            const int clampedW = qMin(cropW, srcW);
            const int clampedH = qMin(cropH, srcH);
            videoOpts[QStringLiteral("cropW")] = clampedW;
            videoOpts[QStringLiteral("cropH")] = clampedH;
            videoOpts[QStringLiteral("cropX")] = qBound(0, cropX, srcW - clampedW);
            videoOpts[QStringLiteral("cropY")] = qBound(0, cropY, srcH - clampedH);
          }
        }
      }

      QStringList vfilters = buildVideoFilters(videoOpts, false, usingVaapiEnc);
      const int targetW = videoOpts.value("width", 0).toInt();
      const int targetH = videoOpts.value("height", 0).toInt();
      const int cropW = videoOpts.value("cropW", 0).toInt();
      const int cropH = videoOpts.value("cropH", 0).toInt();
      const bool oddDim =
          (targetW > 0 && (targetW % 2) != 0) || (targetH > 0 && (targetH % 2) != 0) ||
          (targetW <= 0 && targetH <= 0 && ((cropW > 0 && (cropW % 2) != 0) || (cropH > 0 && (cropH % 2) != 0)));
      const bool gifNoTarget = isGifInput && targetW <= 0 && targetH <= 0;
      // Odd dimensions only need fixing when the selected pixel format (or a
      // hardware encoder) rejects them; a deliberate yuv444p/odd choice stays.
      const QString requestedPixFmt = videoOpts.value("pixFmt").toString();
      const bool autoPixFmtNeedsEven = (requestedPixFmt.isEmpty() || requestedPixFmt == QStringLiteral("auto")) &&
                                       codecAutoPixFmtNeedsEven(videoCodec);
      const bool needEven = oddDim && (vaapiSmallFallback || isGifInput || pixFmtNeedsEvenDimensions(requestedPixFmt) ||
                                       autoPixFmtNeedsEven || hwEncoderNeedsEvenDimensions(videoCodec));
      // Macroblock alignment for classic codecs when the UI keeps the source
      // resolution (no explicit width/height was added to videoOpts).
      vfilters << retroFilters;
      const auto hwUploadInsertPos = [&vfilters]() {
        int at = vfilters.size();
        if (at >= 2 && vfilters.at(at - 2) == QStringLiteral("format=nv12") &&
            vfilters.at(at - 1) == QStringLiteral("hwupload")) {
          at -= 2;
        }
        return at;
      };
      if (needEven || gifNoTarget) {
        // Must run before format=nv12,hwupload: a scale after the upload cannot
        // touch the hardware frame any more.
        vfilters.insert(hwUploadInsertPos(), QStringLiteral("scale='max(2,trunc(iw/2)*2)':'max(2,trunc(ih/2)*2)'"));
      }
      if (burnSub) {
        // Insert before the hardware upload tail so FFmpeg applies the
        // subtitle overlay while frames are still in system memory.  Burn-in
        // tracks are already ordered (primary first, secondary above it).
        int insertAt = hwUploadInsertPos();
        const QVariantMap primaryTrack = burnTracks.first().toMap();
        const QVariantMap primaryStyle = primaryTrack.value(QStringLiteral("style")).toMap();
        const int primaryFontSize = qBound(8, primaryStyle.value(QStringLiteral("fontSize"), 24).toInt(), 96);
        const int primaryMarginV = primaryStyle.contains(QStringLiteral("marginV"))
                                       ? qBound(0, primaryStyle.value(QStringLiteral("marginV")).toInt(), 1000)
                                       : 20;
        if (startTime > 0.001) {
          // `-ss` restarts the output timeline at 0, but libass still reads the
          // subtitle file from 0.  Shift the picture forward by startTime while
          // rendering, then restore a 0-based timeline.
          vfilters.insert(insertAt++, QStringLiteral("setpts=PTS+%1/TB").arg(startTime, 0, 'f', 3));
        }
        for (int i = 0; i < burnTracks.size(); ++i) {
          const QVariantMap track = burnTracks.at(i).toMap();
          const bool embedded = track.value(QStringLiteral("source")).toString() == QStringLiteral("embedded");
          // Embedded tracks are rendered straight from the main input; the
          // `si` option selects which subtitle stream libass reads.
          const QString subtitleFile =
              embedded ? inputPath : stageBurnSubtitle(track.value(QStringLiteral("path")).toString());
          const int streamIndex = embedded ? track.value(QStringLiteral("streamIndex")).toInt() : -1;
          const QString forceStyle = subtitleForceStyle(
              track.value(QStringLiteral("style")).toMap(), track.value(QStringLiteral("language")).toString(),
              i == 0 ? 24 : primaryFontSize, i > 0, primaryFontSize, primaryMarginV);
          vfilters.insert(insertAt++, subtitleBurnFilter(subtitleFile, streamIndex, forceStyle));
        }
        if (startTime > 0.001) {
          vfilters.insert(insertAt++, QStringLiteral("setpts=PTS-STARTPTS"));
        }
      }
      if (usingVulkanEnc) {
        // APV (the only verified Vulkan encoder) requires 4:2:2 10-bit, not nv12.
        vfilters << QStringLiteral("format=yuv422p10le") << QStringLiteral("hwupload");
      }
      if (!vfilters.isEmpty()) {
        args << QStringLiteral("-vf") << vfilters.join(',');
      }

      if (!retroFpsArg.isEmpty()) {
        args << QStringLiteral("-r") << retroFpsArg;
      } else {
        const double fps = videoOpts.value("fps", 0.0).toDouble();
        if (fps > 0.0) {
          args << QStringLiteral("-r") << QString::number(fps, 'g', 6);
        }
      }

      const QString pixFmt = videoOpts.value("pixFmt").toString();
      if (!retroPixFmt.isEmpty() && !usingVaapiEnc && !usingVulkanEnc) {
        // Honor an explicitly selected legal format (e.g. qtrle argb or
        // Cinepak gray); otherwise fall back to the encoder's native format.
        QString chosen = pixFmt;
        if (chosen.isEmpty() || chosen == "auto" || retroForcePixFmt) {
          chosen = std::move(retroPixFmt);
        } else {
          const QStringList legal = videoCodecCapabilities(videoCodec).value(QStringLiteral("pixFmts")).toStringList();
          if (!legal.contains(chosen))
            chosen = std::move(retroPixFmt);
        }
        args << QStringLiteral("-pix_fmt") << chosen;
      } else if (!pixFmt.isEmpty() && pixFmt != "auto" && !usingVaapiEnc && !usingVulkanEnc) {
        args << QStringLiteral("-pix_fmt") << pixFmt;
      } else if ((pixFmt.isEmpty() || pixFmt == "auto") && !usingVaapiEnc && !usingVulkanEnc && videoCodec == "dnxhd") {
        args << QStringLiteral("-pix_fmt") << QStringLiteral("yuv422p");
      } else if ((pixFmt.isEmpty() || pixFmt == "auto") && !usingVaapiEnc && !usingVulkanEnc &&
                 videoCodec != "prores_ks" && videoCodec != "cfhd" && videoCodec != "ffv1" && videoCodec != "utvideo" &&
                 videoCodec != "magicyuv" && videoCodec != "huffyuv") {
        // GIF (pal8/bgra) and RGB color filters would otherwise negotiate yuv444p
        // on libx264/libx265, hurting player compatibility.
        const QString vFilter = opts.value("filterPreset", "none").toString();
        if (isGifInput || vFilter == "sepia" || vFilter == "cool" || vFilter == "warm") {
          args << QStringLiteral("-pix_fmt") << QStringLiteral("yuv420p");
        }
      }
    }
  }

  // Audio configuration & Mixing FX Chain
  if (!keepAudio) {
    args << QStringLiteral("-an");
  } else {
    // The WAV/Matroska muxers only know the Microsoft GSM 6.10 codec tag, so
    // the libgsm UI option is encoded with libgsm_ms when it is available.
    // The stream is still 8 kHz mono GSM either way.
    QString effectiveAudioCodec = audioCodec;
    if (audioCodec == "libgsm" && m_availableEncoders.contains(QStringLiteral("libgsm_ms"))) {
      effectiveAudioCodec = QStringLiteral("libgsm_ms");
    }
    args << QStringLiteral("-c:a") << effectiveAudioCodec;
    if (audioCodec != "copy") {
      if (audioCodec == "libopencore_amrnb") {
        // AMR-NB strictly requires 8000 Hz mono and bitrate <= 12.2 kbps
        args << QStringLiteral("-b:a") << QStringLiteral("12.2k") << QStringLiteral("-ar") << QStringLiteral("8000")
             << QStringLiteral("-ac") << QStringLiteral("1");
      } else {
        const bool lossless = (audioCodec == "flac" || audioCodec == "alac" || audioCodec == "wavpack" ||
                               audioCodec == "tta" || audioCodec == "truehd" || audioCodec == "mlp" ||
                               audioCodec.startsWith("pcm_") || audioCodec == "adpcm_ima_wav" || audioCodec == "g722");
        // Classic fixed-rate speech codecs: no -b:a (the bitrate is part of
        // the bitstream definition).
        const bool fixedBitrate =
            (audioCodec == "adpcm_ms" || audioCodec == "libgsm" || audioCodec == "libgsm_ms" ||
             audioCodec == "nellymoser" || audioCodec == "real_144" || audioCodec == "adpcm_ima_amv");
        if (audioCodec == "truehd" || audioCodec == "dca" || audioCodec == "mlp") {
          args << QStringLiteral("-strict") << QStringLiteral("-2");
        }
        const QString aRateMode = opts.value("audioRateMode", "cbr").toString();
        if ((audioCodec == "libmp3lame" || audioCodec == "libvorbis") && aRateMode == "vbr") {
          const int q = opts.value("audioVbrQuality", audioCodec == "libvorbis" ? 5 : 2).toInt();
          args << QStringLiteral("-q:a") << QString::number(q);
        } else if (!lossless && !fixedBitrate) {
          int aBitrate = opts.value("audioBitrateKbps", 192).toInt();
          if (audioCodec == "mp2") {
            aBitrate = qBound(32, aBitrate, 384);
          } else if (audioCodec == "dca" && container == "dts") {
            // Raw DTS needs a real DTS bitrate; map the UI's arbitrary value
            // to the nearest supported 384/768/1536 kbps tier.  5.1 needs at
            // least the 768 kbps tier.
            aBitrate = (aBitrate < 576) ? 384 : (aBitrate < 1152 ? 768 : 1536);
            if (opts.value("channels", 0).toInt() > 2 && aBitrate < 768)
              aBitrate = 768;
          }
          if (aBitrate > 0) {
            args << QStringLiteral("-b:a") << QStringLiteral("%1k").arg(aBitrate);
          }
        }
        if (audioCodec == "flac" || audioCodec == "wavpack") {
          const int compLvl = opts.value("audioCompressionLevel", -1).toInt();
          if (compLvl >= 0) {
            args << QStringLiteral("-compression_level") << QString::number(compLvl);
          }
        } else if (audioCodec == "libopus") {
          const QString vbrMode = opts.value("opusVbrMode").toString();
          if (vbrMode == "on" || vbrMode == "constrained" || vbrMode == "off") {
            args << QStringLiteral("-vbr") << vbrMode;
          }
          const QString app = opts.value("opusApplication").toString();
          if (app == "audio" || app == "voip" || app == "lowdelay") {
            args << QStringLiteral("-application") << app;
          }
        } else if (audioCodec == "aac") {
          const QString prof = opts.value("aacProfile").toString();
          if (prof == "aac_low" || prof == "aac_he" || prof == "aac_he_v2") {
            args << QStringLiteral("-profile:a") << prof;
          }
        }
        int sr = opts.value("sampleRate", 0).toInt();
        int ch = opts.value("channels", 0).toInt();
        if (audioCodec == "aac" && sr > 96000) {
          sr = (sr == 176400) ? 88200 : 96000;
        } else if (sr == 0 && opts.value("loudnormEnabled", false).toBool()) {
          // loudnorm upsamples internally to 192 kHz; pin output to 48 kHz when unspecified
          sr = 48000;
        }
        if (audioCodec == "mp2") {
          // MPEG Audio Layer II only accepts these rates and max. two channels.
          static const QList<int> mp2Rates{16000, 22050, 24000, 32000, 44100, 48000};
          if (sr > 0 && !mp2Rates.contains(sr))
            sr = 48000;
          if (ch > 2)
            ch = 2;
        } else if (audioCodec == "libspeex") {
          // Speex supports 8/16/32 kHz and at most two channels.
          static const QList<int> speexRates{8000, 16000, 32000};
          if (sr > 0 && !speexRates.contains(sr))
            sr = 32000;
          if (ch > 2)
            ch = 2;
        } else if (audioCodec == "dca") {
          // DCA accepts 22.05/32/44.1/48 kHz and up to 5.1 channels.
          static const QList<int> dcaRates{22050, 32000, 44100, 48000};
          if (sr > 0 && !dcaRates.contains(sr))
            sr = 48000;
          if (ch > 6)
            ch = 6;
        } else if (audioCodec == "libgsm" || audioCodec == "libgsm_ms" || audioCodec == "real_144") {
          // Both GSM 6.10 and RealAudio 1.0 are fixed at 8 kHz mono.
          sr = 8000;
          ch = 1;
        } else if (audioCodec == "nellymoser") {
          // FLV's Nellymoser stream is mono and only supports four rates.
          static const QList<int> nellyRates{8000, 11025, 22050, 44100};
          if (!nellyRates.contains(sr))
            sr = 44100;
          ch = 1;
        } else if (audioCodec == "adpcm_ima_amv") {
          // AMV stores one 22050 Hz mono ADPCM stream with 882-sample blocks.
          sr = 22050;
          ch = 1;
          args << QStringLiteral("-block_size") << QStringLiteral("882");
        }
        // mxfenc only implements 48 kHz PCM ("only 48khz is implemented"), and
        // the UI's default sample-rate option is "keep source" (0).  Pin MXF
        // output to 48 kHz instead of failing on any 44.1 kHz source.
        if (container == "mxf") {
          sr = 48000;
        }
        if (sr > 0) {
          args << QStringLiteral("-ar") << QString::number(sr);
        }
        if (ch > 0) {
          args << QStringLiteral("-ac") << QString::number(ch);
        }
      }
      const QStringList afilters = buildAudioFilters(opts, false);
      if (!afilters.isEmpty()) {
        args << QStringLiteral("-af") << afilters.join(',');
      }
    }
  }

  // Subtitle stream codec/metadata (soft subtitles only; burn-in is a filter).
  if (softSub) {
    args << QStringLiteral("-c:s") << softSubtitleCodecFor(container);
    for (int i = 0; i < softTracks.size(); ++i) {
      const QVariantMap track = softTracks.at(i).toMap();
      const QString spec = QStringLiteral("s:s:%1").arg(i);
      const QString dispositionSpec = QStringLiteral("s:%1").arg(i);
      const QString language = track.value(QStringLiteral("language")).toString().trimmed();
      if (!language.isEmpty())
        args << QStringLiteral("-metadata:%1").arg(spec) << QStringLiteral("language=%1").arg(language);
      const QString title = track.value(QStringLiteral("title")).toString().trimmed();
      if (!title.isEmpty())
        args << QStringLiteral("-metadata:%1").arg(spec) << QStringLiteral("title=%1").arg(title);
      QStringList dispositions;
      if (track.value(QStringLiteral("default")).toBool())
        dispositions << QStringLiteral("default");
      if (track.value(QStringLiteral("forced")).toBool())
        dispositions << QStringLiteral("forced");
      // Always write a disposition: otherwise the MP4/Matroska muxers mark the
      // first subtitle stream as default on their own.
      args << QStringLiteral("-disposition:%1").arg(dispositionSpec)
           << (dispositions.isEmpty() ? QStringLiteral("0") : dispositions.join(QLatin1Char('+')));
    }
  }

  // Container & metadata flags
  if (opts.value("faststart", true).toBool() && (container == "mp4" || container == "mov" || container == "m4a")) {
    args << QStringLiteral("-movflags") << QStringLiteral("+faststart");
  }
  if (opts.value("stripMetadata", false).toBool()) {
    args << QStringLiteral("-map_metadata") << QStringLiteral("-1");
  }
  if (container == "rmvb") {
    // FFmpeg has no .rmvb extension mapping, but the RealMedia muxer accepts it.
    args << QStringLiteral("-f") << QStringLiteral("rm");
  }
  if (container == "m3u8" || container == "m3u") {
    // HLS: one playlist + segments next to it. VOD keeps the full list;
    // -hls_list_size is accepted but FFmpeg's VOD/EVENT playlists still list
    // every segment (it only slides for live playlists).
    const QFileInfo outputInfo(outputPath);
    const QString base = outputInfo.dir().filePath(outputInfo.completeBaseName());
    const int hlsTime = qBound(1, opts.value("hlsTime", 2).toInt(), 60);
    const int hlsListSize = qBound(0, opts.value("hlsListSize", 0).toInt(), 1000);
    const bool fmp4 = opts.value("hlsSegmentType", QStringLiteral("mpegts")).toString() == QStringLiteral("fmp4");
    QString segmentTemplate = base + (fmp4 ? QStringLiteral("_%03d.m4s") : QStringLiteral("_%03d.ts"));
    if (softSub) {
      // Subtitles require a master playlist + a WebVTT rendition; a single
      // variant playlist cannot reference a subtitle group.
      segmentTemplate =
          base + QStringLiteral("_%v") + (fmp4 ? QStringLiteral("_%03d.m4s") : QStringLiteral("_%03d.ts"));
      finalOutputPath = base + QStringLiteral("_%v.m3u8");
      args << QStringLiteral("-master_pl_name") << outputInfo.fileName() << QStringLiteral("-var_stream_map")
           << (keepAudio ? QStringLiteral("v:0,a:0,s:0,sgroup:subs") : QStringLiteral("v:0,s:0,sgroup:subs"));
    }
    if (fmp4) {
      // The HLS muxer resolves this relative to the playlist directory; an
      // absolute path is concatenated twice and fails to open.
      args << QStringLiteral("-hls_segment_type") << QStringLiteral("fmp4") << QStringLiteral("-hls_fmp4_init_filename")
           << (outputInfo.completeBaseName() +
               (softSub ? QStringLiteral("_%v_init.mp4") : QStringLiteral("_init.mp4")));
    }
    args << QStringLiteral("-f") << QStringLiteral("hls") << QStringLiteral("-hls_time") << QString::number(hlsTime)
         << QStringLiteral("-hls_list_size") << QString::number(hlsListSize) << QStringLiteral("-hls_playlist_type")
         << QStringLiteral("vod") << QStringLiteral("-hls_segment_filename") << segmentTemplate;
    const QString videoCodec = opts.value("videoCodec").toString();
    if (videoCodec != QStringLiteral("copy") && videoCodec != QStringLiteral("none")) {
      // Without forced keyframes the segmenter can only cut at the encoder's
      // sparse IDR frames, so a 1 s request may produce one huge segment.
      args << QStringLiteral("-force_key_frames") << QStringLiteral("expr:gte(t,n_forced*%1)").arg(hlsTime);
    }
  }

  const QString extra = opts.value("extraArgs").toString().trimmed();
  if (!extra.isEmpty()) {
    args << QProcess::splitCommand(extra);
  }

  args << finalOutputPath;
  return args;
}

void FFmpegService::startLiveMixAudio(const QVariantMap &opts, double startSec, double volume) {
  if (!m_audioEngine)
    return;
  const QString inputPath = opts.value("inputPath").toString();
  if (inputPath.isEmpty() || !QFileInfo::exists(inputPath)) {
    m_audioEngine->stop();
    return;
  }
  QVariantMap streamOpts = opts;
  // Streaming PCM preview skips reverseAudio (areverse must buffer entire track)
  streamOpts["reverseAudio"] = false;
  const QStringList afilters = buildAudioFilters(streamOpts, true);
  m_audioEngine->start(ffmpegPath(), inputPath, afilters, qMax(0.0, startSec), volume);
}

void FFmpegService::stopLiveMixAudio() {
  if (m_audioEngine) {
    m_audioEngine->stop();
  }
}

void FFmpegService::setLiveMixVolume(double volume) {
  if (m_audioEngine) {
    m_audioEngine->setVolume(volume);
  }
}

bool FFmpegService::needsCompatProxy(const QString &filePath, const QVariantMap &info) const {
  if (!info.value("valid").toBool())
    return false;
  const QString ext = QFileInfo(filePath).suffix().toLower();

  // Exotic / broadcast / legacy containers where Qt MediaPlayer often fails to decode or seek
  static const QStringList exoticContainers = {
      QStringLiteral("rmvb"), QStringLiteral("rm"),   QStringLiteral("mxf"), QStringLiteral("vob"),
      QStringLiteral("mts"),  QStringLiteral("m2ts"), QStringLiteral("ts"),  QStringLiteral("asf"),
      QStringLiteral("wmv"),  QStringLiteral("nut"),  QStringLiteral("y4m"), QStringLiteral("wtv"),
      QStringLiteral("dav"),  QStringLiteral("flv"),  QStringLiteral("f4v"), QStringLiteral("divx"),
      QStringLiteral("mpg"),  QStringLiteral("mpeg"), QStringLiteral("m1v"), QStringLiteral("m2v"),
      QStringLiteral("ogv"),  QStringLiteral("3gp"),  QStringLiteral("3g2"), QStringLiteral("ape"),
      QStringLiteral("wv"),   QStringLiteral("tak"),  QStringLiteral("tta"), QStringLiteral("mpc"),
      QStringLiteral("dsf"),  QStringLiteral("dff"),  QStringLiteral("amr"), QStringLiteral("dts"),
      QStringLiteral("thd"),  QStringLiteral("mlp"),  QStringLiteral("au"),  QStringLiteral("caf"),
      QStringLiteral("wma"),  QStringLiteral("ra"),   QStringLiteral("voc"), QStringLiteral("gsm"),
      QStringLiteral("ac3"),  QStringLiteral("eac3"), QStringLiteral("gif"), QStringLiteral("apv"),
      QStringLiteral("m3u"),  QStringLiteral("m3u8")};
  if (exoticContainers.contains(ext))
    return true;

  if (info.value("hasVideo").toBool()) {
    const QString vc = info.value("videoCodec").toString().toLower();
    static const QStringList universalVideoCodecs = {QStringLiteral("h264"), QStringLiteral("hevc"),
                                                     QStringLiteral("vp8"), QStringLiteral("vp9"),
                                                     QStringLiteral("av1")};
    if (!vc.isEmpty() && !universalVideoCodecs.contains(vc)) {
      return true;
    }
    const QString pf = info.value("pixFmt").toString().toLower();
    if (!pf.isEmpty() && pf != QStringLiteral("yuv420p") && pf != QStringLiteral("yuvj420p") &&
        pf != QStringLiteral("nv12") && pf != QStringLiteral("yuv420p10le")) {
      return true;
    }
  }

  if (info.value("hasAudio").toBool()) {
    const QString ac = info.value("audioCodec").toString().toLower();
    static const QStringList exoticAudioCodecs = {QStringLiteral("ac3"),
                                                  QStringLiteral("eac3"),
                                                  QStringLiteral("dts"),
                                                  QStringLiteral("truehd"),
                                                  QStringLiteral("mlp"),
                                                  QStringLiteral("wmav1"),
                                                  QStringLiteral("wmav2"),
                                                  QStringLiteral("wmapro"),
                                                  QStringLiteral("wmalossless"),
                                                  QStringLiteral("ape"),
                                                  QStringLiteral("wavpack"),
                                                  QStringLiteral("tak"),
                                                  QStringLiteral("tta"),
                                                  QStringLiteral("amr_nb"),
                                                  QStringLiteral("amr_wb"),
                                                  QStringLiteral("cook"),
                                                  QStringLiteral("sipr"),
                                                  QStringLiteral("ra_144"),
                                                  QStringLiteral("ra_288"),
                                                  QStringLiteral("dsd_lsbf"),
                                                  QStringLiteral("dsd_msbf"),
                                                  QStringLiteral("dsd_lsbf_planar"),
                                                  QStringLiteral("dsd_msbf_planar")};
    if (exoticAudioCodecs.contains(ac))
      return true;
  }

  return false;
}

void FFmpegService::cancelCompatProxy() {
  if (m_posterProc) {
    m_posterProc->disconnect(this);
    if (m_posterProc->state() != QProcess::NotRunning) {
      m_posterProc->kill();
      m_posterProc->waitForFinished(300);
    }
    m_posterProc->deleteLater();
    m_posterProc = nullptr;
  }
  if (m_proxyProc) {
    m_proxyProc->disconnect(this);
    if (m_proxyProc->state() != QProcess::NotRunning) {
      m_proxyProc->kill();
      m_proxyProc->waitForFinished(500);
    }
    m_proxyProc->deleteLater();
    m_proxyProc = nullptr;
  }
  m_proxyStdoutBuf.clear();
  m_proxyStderrBuf.clear();
  if (m_compatProxyBusy) {
    m_compatProxyBusy = false;
    emit compatProxyBusyChanged();
  }
  if (!qFuzzyIsNull(m_compatProxyProgress)) {
    m_compatProxyProgress = 0.0;
    emit compatProxyProgressChanged();
  }
}

void FFmpegService::prepareCompatProxy(const QString &filePath, const QVariantMap &info) {
  if (filePath.isEmpty() || !QFileInfo::exists(filePath))
    return;
  cancelCompatProxy();
  cleanupTempFiles();

  const qint64 pid = QCoreApplication::applicationPid();
  const bool hasVideo = info.value("hasVideo").toBool();
  const bool hasAudio = info.value("hasAudio").toBool();
  const QString vc = info.value("videoCodec").toString().toLower();
  const QString pf = info.value("pixFmt").toString().toLower();
  const QString ac = info.value("audioCodec").toString().toLower();
  m_proxyDurationSec = qMax(0.0, info.value("duration").toDouble());

  // 1. Instant poster frame (<120ms) for niche videos so user sees frame 0 immediately
  if (hasVideo) {
    const QString posterPath =
        QDir::temp().filePath(QStringLiteral("ffchan_poster_%1_%2.jpg").arg(pid).arg(++m_previewSeq));
    m_tempFiles << posterPath;
    m_posterProc = new QProcess(this);
    connect(m_posterProc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [this, posterPath](int exitCode, QProcess::ExitStatus status) {
              if (m_posterProc) {
                m_posterProc->deleteLater();
                m_posterProc = nullptr;
              }
              if (status == QProcess::NormalExit && exitCode == 0 && QFileInfo::exists(posterPath)) {
                emit compatProxyPosterReady(posterPath);
              }
            });
    m_posterProc->start(ffmpegPath(), QStringList() << QStringLiteral("-y") << QStringLiteral("-hide_banner")
                                                    << QStringLiteral("-loglevel") << QStringLiteral("error")
                                                    << QStringLiteral("-i") << filePath << QStringLiteral("-frames:v")
                                                    << QStringLiteral("1") << QStringLiteral("-vf")
                                                    << QStringLiteral("scale='min(1280,iw)':-2")
                                                    << QStringLiteral("-q:v") << QStringLiteral("4") << posterPath);
    // start() failures only emit errorOccurred(FailedToStart) and never
    // finished(); without this the poster process would leak its slot forever.
    connect(m_posterProc, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
      if (error != QProcess::FailedToStart)
        return; // finished() handles crashes
      if (m_posterProc) {
        m_posterProc->deleteLater();
        m_posterProc = nullptr;
      }
    });
  }

  // 2. Build universal seek-friendly preview proxy (fast remux if already H.264/yuv420p, else ultrafast transcode)
  const QString ext = hasVideo ? QStringLiteral("mp4") : QStringLiteral("m4a");
  const QString outPath =
      QDir::temp().filePath(QStringLiteral("ffchan_compat_%1_%2.%3").arg(pid).arg(++m_previewSeq).arg(ext));
  m_tempFiles << outPath;

  QStringList args;
  args << QStringLiteral("-y") << QStringLiteral("-hide_banner") << QStringLiteral("-loglevel")
       << QStringLiteral("error") << QStringLiteral("-progress") << QStringLiteral("pipe:1")
       << QStringLiteral("-nostats") << QStringLiteral("-i") << filePath;

  if (hasVideo) {
    const QString srcExt = QFileInfo(filePath).suffix().toLower();
    const bool canRemuxVideo = (vc == QStringLiteral("h264")) &&
                               (pf == QStringLiteral("yuv420p") || pf == QStringLiteral("yuvj420p")) &&
                               srcExt != QStringLiteral("gif");
    if (canRemuxVideo) {
      args << QStringLiteral("-c:v") << QStringLiteral("copy");
    } else {
      args << QStringLiteral("-c:v") << QStringLiteral("libx264") << QStringLiteral("-preset")
           << QStringLiteral("ultrafast") << QStringLiteral("-crf") << QStringLiteral("26")
           << QStringLiteral("-pix_fmt") << QStringLiteral("yuv420p") << QStringLiteral("-vf")
           << QStringLiteral("scale='max(2,min(960,trunc(iw/2)*2))':-2:flags=bilinear");
    }
  } else {
    args << QStringLiteral("-vn");
  }

  if (hasAudio) {
    if (ac == QStringLiteral("aac") || ac == QStringLiteral("mp3")) {
      args << QStringLiteral("-c:a") << QStringLiteral("copy");
    } else {
      args << QStringLiteral("-c:a") << QStringLiteral("aac") << QStringLiteral("-b:a") << QStringLiteral("128k");
    }
  } else {
    args << QStringLiteral("-an");
  }

  args << QStringLiteral("-movflags") << QStringLiteral("+faststart") << outPath;

  m_compatProxyBusy = true;
  m_compatProxyProgress = 0.0;
  m_proxyStdoutBuf.clear();
  m_proxyStderrBuf.clear();
  emit compatProxyBusyChanged();
  emit compatProxyProgressChanged();

  m_proxyProc = new QProcess(this);
  connect(m_proxyProc, &QProcess::readyReadStandardOutput, this, [this]() {
    if (!m_proxyProc)
      return;
    m_proxyStdoutBuf += QString::fromUtf8(m_proxyProc->readAllStandardOutput());
    int idx = -1;
    while ((idx = m_proxyStdoutBuf.indexOf('\n')) != -1) {
      const QString line = m_proxyStdoutBuf.left(idx).trimmed();
      m_proxyStdoutBuf.remove(0, idx + 1);
      if (line.startsWith(QStringLiteral("out_time_us=")) && m_proxyDurationSec > 0.0) {
        bool ok = false;
        const qint64 us = line.mid(12).toLongLong(&ok);
        if (ok && us >= 0) {
          const double p = qBound(0.0, static_cast<double>(us) / (m_proxyDurationSec * 1000000.0), 0.99);
          if (p > m_compatProxyProgress + 0.005) {
            m_compatProxyProgress = p;
            emit compatProxyProgressChanged();
          }
        }
      }
    }
  });
  // Drain stderr while the proxy runs: a corrupt/truncated source can flood
  // `-loglevel error` output, and leaving it buffered in QProcess would grow
  // without bound while hiding the reason from the failure signal.
  connect(m_proxyProc, &QProcess::readyReadStandardError, this, [this]() {
    if (!m_proxyProc)
      return;
    m_proxyStderrBuf += QString::fromUtf8(m_proxyProc->readAllStandardError());
    if (m_proxyStderrBuf.size() > 4096)
      m_proxyStderrBuf = m_proxyStderrBuf.right(4096);
  });
  connect(m_proxyProc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
          [this, outPath](int exitCode, QProcess::ExitStatus status) {
            QString err = m_proxyStderrBuf.trimmed();
            if (m_proxyProc) {
              err += QString::fromUtf8(m_proxyProc->readAllStandardError()).trimmed();
              m_proxyProc->deleteLater();
              m_proxyProc = nullptr;
            }
            m_proxyStderrBuf.clear();
            m_compatProxyBusy = false;
            const bool ok = (status == QProcess::NormalExit && exitCode == 0 && QFileInfo::exists(outPath));
            m_compatProxyProgress = ok ? 1.0 : 0.0;
            emit compatProxyProgressChanged();
            emit compatProxyBusyChanged();
            if (ok) {
              emit compatProxyReady(outPath, true, QString());
            } else {
              QFile::remove(outPath);
              emit compatProxyReady(QString(), false,
                                    err.isEmpty() ? QStringLiteral("Compat preview generation failed") : err);
            }
          });
  // FailedToStart never emits finished(), which used to leave m_compatProxyBusy
  // stuck at true forever (endless spinner, no error).  Handle it explicitly.
  connect(m_proxyProc, &QProcess::errorOccurred, this, [this, outPath](QProcess::ProcessError error) {
    if (error != QProcess::FailedToStart)
      return; // crashes are followed by finished()
    QString reason = m_proxyProc ? m_proxyProc->errorString() : QString();
    if (m_proxyProc) {
      m_proxyProc->deleteLater();
      m_proxyProc = nullptr;
    }
    m_proxyStdoutBuf.clear();
    m_proxyStderrBuf.clear();
    QFile::remove(outPath);
    m_compatProxyBusy = false;
    m_compatProxyProgress = 0.0;
    emit compatProxyProgressChanged();
    emit compatProxyBusyChanged();
    if (reason.trimmed().isEmpty())
      reason = QStringLiteral("compat proxy could not start");
    emit compatProxyReady(QString(), false, reason.trimmed());
  });
  m_proxyProc->start(ffmpegPath(), args);
}

void FFmpegService::cancelPreview() {
  if (m_previewProc) {
    m_previewProc->disconnect(this);
    if (m_previewProc->state() != QProcess::NotRunning) {
      m_previewProc->kill();
      m_previewProc->waitForFinished(500);
    }
    m_previewProc->deleteLater();
    m_previewProc = nullptr;
  }
  m_previewStderrBuf.clear();
  if (m_previewBusy) {
    m_previewBusy = false;
    emit previewBusyChanged();
  }
}

void FFmpegService::renderPreviewClip(const QVariantMap &opts) {
  const QString inputPath = opts.value("inputPath").toString();
  if (inputPath.isEmpty() || !QFileInfo::exists(inputPath))
    return;

  cancelPreview();
  cleanupTempFiles();

  const bool audioOnlyPreview = opts.value("audioOnlyPreview", false).toBool();
  const bool hasVideo = !audioOnlyPreview && opts.value("hasVideo", true).toBool();
  const bool hasAudio = opts.value("hasAudio", true).toBool();
  const double startSec = qMax(0.0, opts.value("previewStartSec", 0.0).toDouble());
  const double durSec = qBound(1.0, opts.value("previewDurationSec", 8.0).toDouble(), 15.0);

  const QString ext = hasVideo ? QStringLiteral("mp4") : QStringLiteral("wav");
  const QString outPath = QDir::temp().filePath(
      QStringLiteral("ffchan_preview_%1_%2.%3").arg(QCoreApplication::applicationPid()).arg(++m_previewSeq).arg(ext));
  m_tempFiles << outPath;

  QStringList args;
  args << QStringLiteral("-y") << QStringLiteral("-hide_banner") << QStringLiteral("-loglevel")
       << QStringLiteral("error");
  if (startSec > 0.0) {
    args << QStringLiteral("-ss") << QString::number(startSec, 'f', 3);
  }
  args << QStringLiteral("-i") << inputPath << QStringLiteral("-t") << QString::number(durSec, 'f', 2);

  if (hasVideo) {
    args << QStringLiteral("-c:v") << QStringLiteral("libx264") << QStringLiteral("-preset")
         << QStringLiteral("ultrafast") << QStringLiteral("-crf") << QStringLiteral("26") << QStringLiteral("-pix_fmt")
         << QStringLiteral("yuv420p");
    const QStringList vfilters = buildVideoFilters(opts, true, false);
    if (!vfilters.isEmpty()) {
      args << QStringLiteral("-vf") << vfilters.join(',');
    }
  } else {
    args << QStringLiteral("-vn");
  }

  if (hasAudio) {
    args << QStringLiteral("-c:a") << (hasVideo ? QStringLiteral("aac") : QStringLiteral("pcm_s16le"));
    if (hasVideo)
      args << QStringLiteral("-b:a") << QStringLiteral("160k");
    const QStringList afilters = buildAudioFilters(opts, true);
    if (!afilters.isEmpty()) {
      args << QStringLiteral("-af") << afilters.join(',');
    }
  } else {
    args << QStringLiteral("-an");
  }

  if (hasVideo) {
    args << QStringLiteral("-movflags") << QStringLiteral("+faststart");
  }
  args << outPath;

  m_previewBusy = true;
  m_previewStderrBuf.clear();
  emit previewBusyChanged();

  m_previewProc = new QProcess(this);
  connect(m_previewProc, &QProcess::readyReadStandardError, this, [this]() {
    if (!m_previewProc)
      return;
    m_previewStderrBuf += QString::fromUtf8(m_previewProc->readAllStandardError());
    if (m_previewStderrBuf.size() > 4096)
      m_previewStderrBuf = m_previewStderrBuf.right(4096);
  });
  connect(m_previewProc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
          [this, outPath](int exitCode, QProcess::ExitStatus status) {
            QString err = m_previewStderrBuf.trimmed();
            if (m_previewProc) {
              err += QString::fromUtf8(m_previewProc->readAllStandardError()).trimmed();
              m_previewProc->deleteLater();
              m_previewProc = nullptr;
            }
            m_previewStderrBuf.clear();
            m_previewBusy = false;
            emit previewBusyChanged();
            const bool ok = (status == QProcess::NormalExit && exitCode == 0 && QFileInfo::exists(outPath));
            if (ok) {
              emit previewReady(outPath, true, QString());
            } else {
              QFile::remove(outPath);
              emit previewReady(QString(), false, err.isEmpty() ? QStringLiteral("Preview render failed") : err);
            }
          });
  // Same FailedToStart trap as the proxy: no finished() signal, so busy would
  // latch forever and the UI would never learn why the preview is missing.
  connect(m_previewProc, &QProcess::errorOccurred, this, [this, outPath](QProcess::ProcessError error) {
    if (error != QProcess::FailedToStart)
      return; // crashes are followed by finished()
    QString reason = m_previewProc ? m_previewProc->errorString() : QString();
    if (m_previewProc) {
      m_previewProc->deleteLater();
      m_previewProc = nullptr;
    }
    m_previewStderrBuf.clear();
    QFile::remove(outPath);
    m_previewBusy = false;
    emit previewBusyChanged();
    if (reason.trimmed().isEmpty())
      reason = QStringLiteral("preview could not start");
    emit previewReady(QString(), false, reason.trimmed());
  });
  m_previewProc->start(ffmpegPath(), args);
}

QStringList FFmpegService::buildExtractFrameArgs(const QString &inputPath, const QString &outputPath,
                                                 double timestampSec, int width, int height, const QString &scaleAlgo,
                                                 int quality) const {
  if (inputPath.isEmpty() || outputPath.isEmpty())
    return {};
  QStringList args;
  args << QStringLiteral("-y");
  if (timestampSec > 0.0) {
    args << QStringLiteral("-ss") << QString::number(timestampSec, 'f', 3);
  }
  args << QStringLiteral("-i") << inputPath << QStringLiteral("-frames:v") << QStringLiteral("1");

  if (width > 0 || height > 0) {
    const QString algo = sanitizeScaleAlgo(scaleAlgo);
    const int w = width > 0 ? width : -1;
    const int h = height > 0 ? height : -1;
    args << QStringLiteral("-vf") << QStringLiteral("scale=%1:%2:flags=%3").arg(w).arg(h).arg(algo);
  }

  const QString ext = QFileInfo(outputPath).suffix().toLower();
  if (ext == "webp") {
    args << QStringLiteral("-quality") << QString::number(qBound(1, quality, 100));
  } else if (ext == "jpg" || ext == "jpeg") {
    int qscale = qBound(2, 31 - (qBound(1, quality, 100) * 29) / 100, 31);
    args << QStringLiteral("-q:v") << QString::number(qscale);
  }

  args << outputPath;
  return args;
}

QStringList FFmpegService::buildBatchFramesArgs(const QString &inputPath, const QString &outputDir,
                                                const QString &prefix, const QString &format, double fps,
                                                double startSec, double endSec, int width, int height,
                                                const QString &scaleAlgo) const {
  if (inputPath.isEmpty() || outputDir.isEmpty())
    return {};
  QStringList args;
  args << QStringLiteral("-y");
  if (startSec > 0.0) {
    args << QStringLiteral("-ss") << QString::number(startSec, 'f', 3);
  }
  args << QStringLiteral("-i") << inputPath;
  if (endSec > startSec && endSec > 0.0) {
    args << QStringLiteral("-t") << QString::number(endSec - startSec, 'f', 3);
  }

  QStringList vfilters;
  if (fps > 0.0) {
    vfilters << QStringLiteral("fps=%1").arg(fps, 0, 'f', 3);
  }
  if (width > 0 || height > 0) {
    const QString algo = sanitizeScaleAlgo(scaleAlgo);
    const int w = width > 0 ? width : -1;
    const int h = height > 0 ? height : -1;
    vfilters << QStringLiteral("scale=%1:%2:flags=%3").arg(w).arg(h).arg(algo);
  }
  if (!vfilters.isEmpty()) {
    args << QStringLiteral("-vf") << vfilters.join(',');
  }

  QString cleanExt = format.isEmpty() ? QStringLiteral("png") : format.toLower();
  cleanExt.remove(QRegularExpression(QStringLiteral("[^a-z0-9]")));
  if (cleanExt.isEmpty())
    cleanExt = QStringLiteral("png");
  // The prefix becomes an image2 output template: `%` is a printf directive and
  // separators/`..` could write outside outputDir.  Fold everything unsafe to
  // `_` and verify the resolved template really stays inside outputDir.
  const QString cleanPrefix = sanitizeBatchPrefix(prefix);
  const QString outputDirPath = QDir(outputDir).absolutePath();
  QString pattern = QDir(outputDirPath).filePath(QStringLiteral("%1_%04d.%2").arg(cleanPrefix, cleanExt));
  if (!QDir::cleanPath(pattern).startsWith(QDir::cleanPath(outputDirPath) + QLatin1Char('/'))) {
    pattern = QDir(outputDirPath).filePath(QStringLiteral("frame_%04d.%1").arg(cleanExt));
  }
  args << pattern;
  return args;
}

QStringList FFmpegService::buildGifArgs(const QString &inputPath, const QString &outputPath, double startSec,
                                        double endSec, int fps, int width, const QString &scaleAlgo) const {
  if (inputPath.isEmpty() || outputPath.isEmpty())
    return {};
  QStringList args;
  args << QStringLiteral("-y");
  if (startSec > 0.0) {
    args << QStringLiteral("-ss") << QString::number(startSec, 'f', 3);
  }
  args << QStringLiteral("-i") << inputPath;
  if (endSec > startSec && endSec > 0.0) {
    args << QStringLiteral("-t") << QString::number(endSec - startSec, 'f', 3);
  }

  const int safeFps = qBound(1, fps, 60);
  const QString algo = sanitizeScaleAlgo(scaleAlgo);
  QString chain = QStringLiteral("fps=%1").arg(safeFps);
  if (width > 0) {
    chain += QStringLiteral(",scale=%1:-1:flags=%2").arg(width).arg(algo);
  }
  const QString filterComplex =
      QStringLiteral("%1,split[s0][s1];[s0]palettegen=stats_mode=diff[p];[s1][p]paletteuse=dither=bayer:bayer_scale=3")
          .arg(chain);

  args << QStringLiteral("-vf") << filterComplex << outputPath;
  return args;
}

QString FFmpegService::formatCommand(const QStringList &arguments) const {
  QStringList parts;
  parts << shellQuoteArgument(ffmpegPath());
  for (const QString &arg : arguments) {
    // The encode itself always goes through QProcess with an argument list, so
    // this text is only for display/copy — it must still be safe to paste into
    // a shell (quotes, `$(...)`, backticks and `scale='…'` graphs included).
    parts << shellQuoteArgument(arg);
  }
  return parts.join(QLatin1Char(' '));
}

QString FFmpegService::suggestOutputPath(const QString &inputPath, const QString &extension,
                                         const QString &suffix) const {
  if (inputPath.isEmpty())
    return QString();
  QFileInfo info(inputPath);
  QString cleanExt = extension.startsWith('.') ? extension.mid(1) : extension;
  return info.dir().filePath(QStringLiteral("%1%2.%3").arg(info.completeBaseName(), suffix, cleanExt));
}

QString FFmpegService::formatTime(double seconds) const {
  if (seconds < 0.0)
    seconds = 0.0;
  const int totalMs = static_cast<int>(qRound(seconds * 1000.0));
  const int hrs = totalMs / 3600000;
  const int mins = (totalMs % 3600000) / 60000;
  const int secs = (totalMs % 60000) / 1000;
  const int tenths = (totalMs % 1000) / 100;
  if (hrs > 0) {
    return QStringLiteral("%1:%2:%3.%4")
        .arg(hrs, 2, 10, QLatin1Char('0'))
        .arg(mins, 2, 10, QLatin1Char('0'))
        .arg(secs, 2, 10, QLatin1Char('0'))
        .arg(tenths);
  }
  return QStringLiteral("%1:%2.%3").arg(mins, 2, 10, QLatin1Char('0')).arg(secs, 2, 10, QLatin1Char('0')).arg(tenths);
}

bool FFmpegService::startTask(const QStringList &arguments, double durationSeconds) {
  if (m_running || arguments.isEmpty())
    return false;

  if (m_process) {
    m_process->deleteLater();
    m_process = nullptr;
  }

  m_cancelRequested = false;
  m_durationSeconds = durationSeconds;
  m_stdoutBuffer.clear();
  clearLogs();
  setProgress(0.0);
  setStatus(QStringLiteral("running"));
  setRunning(true);

  m_process = new QProcess(this);
  connect(m_process, &QProcess::readyReadStandardOutput, this, &FFmpegService::onReadyReadStandardOutput);
  connect(m_process, &QProcess::readyReadStandardError, this, &FFmpegService::onReadyReadStandardError);
  connect(m_process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
          &FFmpegService::onProcessFinished);
  connect(m_process, &QProcess::errorOccurred, this, &FFmpegService::onProcessError);

  QStringList execArgs;
  execArgs << QStringLiteral("-progress") << QStringLiteral("pipe:1") << QStringLiteral("-nostats") << arguments;

  appendLog(QStringLiteral("> %1\n").arg(formatCommand(arguments)));
  m_process->start(ffmpegPath(), execArgs);
  return true;
}

void FFmpegService::cancelTask() {
  if (!m_running || !m_process)
    return;
  m_cancelRequested = true;
  m_process->terminate();
}

void FFmpegService::clearLogs() {
  if (!m_logs.isEmpty()) {
    m_logs.clear();
    emit logsChanged();
  }
}

void FFmpegService::onReadyReadStandardOutput() {
  if (!m_process)
    return;
  m_stdoutBuffer += QString::fromUtf8(m_process->readAllStandardOutput());
  int idx = -1;
  while ((idx = m_stdoutBuffer.indexOf('\n')) != -1) {
    const QString line = m_stdoutBuffer.left(idx).trimmed();
    m_stdoutBuffer.remove(0, idx + 1);
    if (!line.isEmpty())
      parseProgressLine(line);
  }
}

void FFmpegService::onReadyReadStandardError() {
  if (!m_process)
    return;
  const QString chunk = QString::fromUtf8(m_process->readAllStandardError());
  if (!chunk.isEmpty())
    appendLog(chunk);
}

void FFmpegService::onProcessFinished(int exitCode, QProcess::ExitStatus exitStatus) {
  if (!m_running)
    return;
  setRunning(false);
  if (m_cancelRequested) {
    setStatus(QStringLiteral("cancelled"));
    emit taskFinished(false, m_status);
  } else if (exitStatus == QProcess::NormalExit && exitCode == 0) {
    setProgress(1.0);
    setStatus(QStringLiteral("completed"));
    emit taskFinished(true, m_status);
  } else {
    setStatus(QStringLiteral("failed"));
    emit taskFinished(false, m_status);
  }
}

void FFmpegService::onProcessError(QProcess::ProcessError error) {
  if (!m_running)
    return;
  if (m_cancelRequested && error == QProcess::Crashed)
    return;
  appendLog(QStringLiteral("\n[Error] %1\n").arg(m_process ? m_process->errorString() : QString()));
  setRunning(false);
  setStatus(QStringLiteral("failed"));
  emit taskFinished(false, m_status);
}

void FFmpegService::setRunning(bool running) {
  if (m_running == running)
    return;
  m_running = running;
  emit runningChanged();
}

void FFmpegService::setProgress(double progress) {
  const double clamped = qBound(0.0, progress, 1.0);
  if (qFuzzyCompare(m_progress, clamped))
    return;
  m_progress = clamped;
  emit progressChanged();
}

void FFmpegService::setStatus(const QString &status) {
  if (m_status == status)
    return;
  m_status = status;
  emit statusChanged();
}

void FFmpegService::appendLog(const QString &text) {
  m_logs += text;
  if (m_logs.size() > 65536) {
    QString tail = m_logs.right(49152);
    // QString::right() counts UTF-16 code units: the cut can land in the middle
    // of a surrogate pair (emoji / rare CJK), leaving a mangled glyph in the
    // log panel.  Drop the orphaned low surrogate instead of shipping mojibake.
    if (!tail.isEmpty() && tail.at(0).isLowSurrogate())
      tail.remove(0, 1);
    m_logs = std::move(tail);
  }
  emit logsChanged();
}

void FFmpegService::parseProgressLine(const QString &line) {
  if (line.startsWith(QStringLiteral("out_time_us=")) && m_durationSeconds > 0.0) {
    bool ok = false;
    const qint64 us = line.mid(12).toLongLong(&ok);
    if (ok && us >= 0) {
      setProgress(static_cast<double>(us) / (m_durationSeconds * 1000000.0));
    }
  } else if (line == QStringLiteral("progress=end")) {
    setProgress(1.0);
  }
}

} // namespace FFChan
