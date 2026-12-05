// Internal helpers shared by the FFmpegService translation units.
//
// These used to be file-local (anonymous namespace) functions inside the single
// 4.6k-line services/FFmpegService.cpp.  Only the linkage changed: they now
// live in FFChan::ffmpeg so any TU can call them, and each one still has
// exactly one definition (FfmpegUtils.cpp).
#pragma once

#include <QString>
#include <QStringList>
#include <QVariantMap>

namespace FFChan {
namespace ffmpeg {

// Container -> software video encoder used when subtitle burn-in forces a
// re-encode (WebM/OGV/M1V/AMV reject H.264).
QString containerSoftwareVideoCodec(const QString &container);

// Batch frame prefix sanitising (`%`, separators, `..`, control characters).
QString sanitizeBatchPrefix(QString prefix);

// Shell-safe text for the copied `formatCommand()` output (display only).
QString shellQuoteArgument(const QString &arg);

// Pixel-format / encoder even-dimension requirements.
bool pixFmtNeedsEvenDimensions(const QString &pixFmt);
bool hwEncoderNeedsEvenDimensions(const QString &videoCodec);
bool codecAutoPixFmtNeedsEven(const QString &videoCodec);

// {id,label,uncommon} option maps used by every codec/container list.
QVariantMap makeOption(const QString &id, const QString &label);
QVariantMap makeUncommonOption(const QString &id, const QString &label);

double parseRationalFps(const QString &rateStr);
QString sanitizeScaleAlgo(const QString &algo);
double resolvedSpeedFactor(const QVariant &value);
bool hasSpeedChange(double speed);

// Stale temp-file cleanup needs to know whether the owning PID is still alive.
bool isProcessAlive(qint64 pid);

} // namespace ffmpeg
} // namespace FFChan
