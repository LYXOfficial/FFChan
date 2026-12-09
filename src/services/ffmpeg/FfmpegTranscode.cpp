#include "services/FFmpegService.h"
#include "app/Settings.h"
#include "services/ffmpeg/FfmpegSubtitleStyle.h"
#include "services/ffmpeg/FfmpegTranscodeInternal.h"
#include "services/ffmpeg/FfmpegUtils.h"

#include <QFileInfo>
#include <QImageReader>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

#include <utility>

namespace FFChan {

using namespace ffmpeg;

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
  const double durationSec = opts.value("durationSec", 0.0).toDouble();
  if ((endTime > 0.0 && endTime <= startTime) || (durationSec > 0.0 && startTime >= durationSec))
    return {};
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
  const double videoSpeed = resolvedSpeedFactor(opts.value("videoSpeed", 1.0));
  const double audioSpeed = resolvedSpeedFactor(opts.value("audioSpeed", 1.0));
  const bool hasInputSpeedTrim =
      hasTrimDur && ((keepVideo && videoCodec != QStringLiteral("copy") && hasSpeedChange(videoSpeed)) ||
                     (keepAudio && audioCodec != QStringLiteral("copy") && hasSpeedChange(audioSpeed)));
  const int loopCount = qBound(1, opts.value("loopCount", 1).toInt(), 100);
  const double synthDur =
      synthVideo ? (hasTrimDur ? (endTime - startTime) : qMax(0.0, opts.value("durationSec", 0.0).toDouble())) : 0.0;

  if (loopCount > 1) {
    args << QStringLiteral("-stream_loop") << QString::number(loopCount - 1);
  }
  if (startTime > 0.0) {
    args << QStringLiteral("-ss") << QString::number(startTime, 'f', 3);
  }
  if (hasInputSpeedTrim) {
    // When speed changes are active, trim the *input* window before -i so
    // independent video/audio speeds are never truncated by an output -t.
    args << QStringLiteral("-t") << QString::number(endTime - startTime, 'f', 3);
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
    if (hasInputSpeedTrim) {
      args << QStringLiteral("-t") << QString::number(endTime - startTime, 'f', 3);
    }
    args << QStringLiteral("-i") << track.value(QStringLiteral("path")).toString();
    track[QStringLiteral("inputIndex")] = nextSubtitleInput++;
    softTracks[i] = track;
  }
  if (hasTrimDur && !hasInputSpeedTrim) {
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

  // Hand the resolved state to the three verbatim argument builders.  The order
  // of these calls is the order of the original single-function body.
  TranscodeContext ctx;
  ctx.opts = opts;
  ctx.inputPath = inputPath;
  ctx.outputPath = outputPath;
  ctx.container = container;
  ctx.audioCodec = audioCodec;
  ctx.rawVideoCodec = rawVideoCodec;
  ctx.videoCodec = std::move(videoCodec);
  ctx.startTime = startTime;
  ctx.endTime = endTime;
  ctx.keepVideo = keepVideo;
  ctx.keepAudio = keepAudio;
  ctx.synthVideo = synthVideo;
  ctx.isGifInput = isGifInput;
  ctx.usingVaapiEnc = usingVaapiEnc;
  ctx.usingVulkanEnc = usingVulkanEnc;
  ctx.vaapiSmallFallback = vaapiSmallFallback;
  ctx.softSub = softSub;
  ctx.burnSub = burnSub;
  ctx.softTracks = softTracks;
  ctx.burnTracks = burnTracks;
  ctx.service = this;
  ctx.availableEncoders = &m_availableEncoders;
  ctx.stageBurnSubtitle = [this](const QString &path) { return stageBurnSubtitle(path); };
  ctx.buildVideoFilters = [this](const QVariantMap &o, bool preview, bool upload) {
    return buildVideoFilters(o, preview, upload);
  };
  ctx.buildAudioFilters = [this](const QVariantMap &o, bool preview) { return buildAudioFilters(o, preview); };

  appendVideoArguments(args, ctx);
  appendAudioArguments(args, ctx);
  appendMuxArguments(args, ctx, finalOutputPath);

  args << finalOutputPath;
  return args;
}

} // namespace FFChan
