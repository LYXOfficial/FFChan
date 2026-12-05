// Classic / retro video encoder corrections.
//
// These codecs predate modern rate-control APIs: their constraints are part of
// the bitstream formats themselves (macroblock alignment, fixed DV/H.261 frame
// geometries, RGB-only pixel formats), so the argument builder has to satisfy
// them before the user's "auto" settings reach FFmpeg.
#pragma once

#include <QString>
#include <QStringList>
#include <QVariantMap>

namespace FFChan {
namespace ffmpeg {

// Tuned copy of the options plus the encoder-mandated pixel format / frame rate
// and any scale filters needed to reach a legal frame geometry.
struct RetroVideoTune {
  QVariantMap opts;
  QString pixFmt;
  QString fpsArg;
  QStringList filters;
  bool forcePixFmt = false;
};

bool isRetroVideoCodec(const QString &codec);
// Lossless / fixed-quantizer encoders with neither CRF nor a usable bitrate.
bool isRetroFixedRateVideo(const QString &codec);
// Old MPEG-4 / H.263 / RealVideo encoders that only accept a target bitrate.
bool isRetroBitrateOnlyVideo(const QString &codec);

RetroVideoTune tuneRetroVideo(const QString &codec, const QVariantMap &opts);

} // namespace ffmpeg
} // namespace FFChan
