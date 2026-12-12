#include "services/ffmpeg/FfmpegUtils.h"
#include "services/FFmpegService.h"

#include <QSet>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <cmath>

#if defined(Q_OS_WIN)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <cerrno>
#include <signal.h>
#endif

namespace FFChan {
namespace ffmpeg {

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

namespace {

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
[[maybe_unused]] QString shellQuoteWindows(const QString &arg) {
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

} // namespace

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
         videoCodec.endsWith(QStringLiteral("_amf")) || videoCodec.endsWith(QStringLiteral("_mf")) ||
         videoCodec.endsWith(QStringLiteral("_videotoolbox")) || videoCodec.endsWith(QStringLiteral("_vulkan"));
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

} // namespace ffmpeg

bool FFmpegService::requiresEvenDimensions(const QString &videoCodec, const QString &pixFmt) const {
  if (videoCodec.isEmpty() || videoCodec == QLatin1String("copy") || videoCodec == QLatin1String("none"))
    return false;
  const bool autoNeedsEven =
      (pixFmt.isEmpty() || pixFmt == QLatin1String("auto")) && ffmpeg::codecAutoPixFmtNeedsEven(videoCodec);
  return ffmpeg::pixFmtNeedsEvenDimensions(pixFmt) || autoNeedsEven ||
         ffmpeg::hwEncoderNeedsEvenDimensions(videoCodec);
}

namespace ffmpeg {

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

double resolvedSpeedFactor(const QVariant &value) {
  bool ok = false;
  const double v = value.toDouble(&ok);
  if (!ok || !std::isfinite(v) || v <= 0.0)
    return 1.0;
  return qBound(0.1, v, 16.0);
}

bool hasSpeedChange(double speed) { return qAbs(speed - 1.0) > 0.001; }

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

} // namespace ffmpeg
} // namespace FFChan
