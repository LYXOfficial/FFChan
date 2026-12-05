#include "services/ffmpeg/FfmpegRetroTune.h"

#include <QString>
#include <QStringList>
#include <QVariantMap>

namespace FFChan {
namespace ffmpeg {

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

} // namespace ffmpeg
} // namespace FFChan
