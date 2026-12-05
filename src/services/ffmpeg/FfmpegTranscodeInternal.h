// Internal plumbing for the buildTranscodeArgs() split.
//
// buildTranscodeArgs() was a single 769-line function.  It is now orchestrated
// by FfmpegTranscode.cpp, which hands the already-resolved state to three
// argument builders that were extracted verbatim from the original function
// body:
//
//   appendVideoArguments  <- "Video configuration" block
//   appendAudioArguments  <- "Audio configuration & Mixing FX chain" block
//   appendMuxArguments    <- soft-subtitle metadata + container/HLS flags
//
// Each builder re-binds the original local variable names from this context, so
// the `args << …` order, string contents and numeric formats stay identical.
#pragma once

#include <QSet>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

#include <functional>

namespace FFChan {
class FFmpegService;
}

namespace FFChan {
namespace ffmpeg {

struct TranscodeContext {
  QVariantMap opts;
  QString inputPath;
  QString outputPath;
  QString container;
  QString audioCodec;
  QString rawVideoCodec;
  // Fully resolved video encoder (hardware mapping + burn-in copy fallback).
  QString videoCodec;
  double startTime = 0.0;
  double endTime = 0.0;
  bool keepVideo = false;
  bool keepAudio = false;
  bool synthVideo = false;
  bool isGifInput = false;
  bool usingVaapiEnc = false;
  bool usingVulkanEnc = false;
  bool vaapiSmallFallback = false;
  bool softSub = false;
  bool burnSub = false;
  QVariantList softTracks;
  QVariantList burnTracks;
  // Read-only access to service state that stays private to FFmpegService.
  const FFmpegService *service = nullptr;
  const QSet<QString> *availableEncoders = nullptr;
  // Private FFmpegService members exposed as callbacks (no header change).
  std::function<QString(const QString &)> stageBurnSubtitle;
  std::function<QStringList(const QVariantMap &, bool, bool)> buildVideoFilters;
  std::function<QStringList(const QVariantMap &, bool)> buildAudioFilters;
};

void appendVideoArguments(QStringList &args, const TranscodeContext &ctx);
void appendAudioArguments(QStringList &args, const TranscodeContext &ctx);
void appendMuxArguments(QStringList &args, const TranscodeContext &ctx, QString &finalOutputPath);

} // namespace ffmpeg
} // namespace FFChan
