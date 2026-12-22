#include "services/FFmpegService.h"
#include "services/ffmpeg/FfmpegUtils.h"

#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

namespace FFChan {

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
  const double videoSpeed = ffmpeg::resolvedSpeedFactor(opts.value(QStringLiteral("videoSpeed"), 1.0));
  const double audioSpeed = ffmpeg::resolvedSpeedFactor(opts.value(QStringLiteral("audioSpeed"), 1.0));
  if (keepVideo && videoCodec == QStringLiteral("copy") && ffmpeg::hasSpeedChange(videoSpeed))
    pushIssue(QStringLiteral("videoSpeedCopy"), {},
              QStringLiteral("Video speed change requires re-encoding (cannot use Stream copy)"));
  if (keepAudio && audioCodec == QStringLiteral("copy") && ffmpeg::hasSpeedChange(audioSpeed))
    pushIssue(QStringLiteral("audioSpeedCopy"), {},
              QStringLiteral("Audio speed change requires re-encoding (cannot use Stream copy)"));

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
      pushIssue(
          QStringLiteral("subtitleNoVideo"), {trackNumber},
          QStringLiteral("subtitle track #%1 needs a video stream, but this output is audio-only").arg(trackNumber));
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
      pushIssue(QStringLiteral("amvFps"), {}, QStringLiteral("AMV forces 25 fps (the requested rate is overridden)"));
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

  const QString hdrMode = opts.value(QStringLiteral("hdrMode"), QStringLiteral("auto")).toString().trimmed().toLower();
  if (keepVideo && videoCodec != QStringLiteral("copy") &&
      (hdrMode == QStringLiteral("hdr10") || hdrMode == QStringLiteral("hlg"))) {
    const QString pixFmt = opts.value(QStringLiteral("pixFmt")).toString().trimmed().toLower();
    const bool explicitPixFmt = !pixFmt.isEmpty() && pixFmt != QStringLiteral("auto");
    const bool pixFmtIsHighBitDepth = pixFmt.contains(QStringLiteral("10")) || pixFmt.contains(QStringLiteral("12")) ||
                                      pixFmt.contains(QStringLiteral("16")) || pixFmt.contains(QStringLiteral("p010"));
    if (explicitPixFmt && !pixFmtIsHighBitDepth) {
      pushIssue(QStringLiteral("hdrNeeds10BitPixFmt"), {pixFmt},
                QStringLiteral("HDR10/HLG requires a 10-bit pixel format, not 8-bit '%1'; use Auto or a 10-bit format")
                    .arg(pixFmt));
    }
    const bool supports10BitHdr =
        videoCodec == QStringLiteral("libx265") || videoCodec == QStringLiteral("libsvtav1") ||
        videoCodec == QStringLiteral("libaom-av1") || videoCodec == QStringLiteral("librav1e") ||
        videoCodec == QStringLiteral("libvpx-vp9") || videoCodec == QStringLiteral("prores_ks") ||
        videoCodec == QStringLiteral("ffv1") || videoCodec == QStringLiteral("dnxhd") ||
        videoCodec == QStringLiteral("libvvenc") || videoCodec == QStringLiteral("hevc_vaapi") ||
        videoCodec == QStringLiteral("av1_vaapi") || videoCodec == QStringLiteral("vp9_vaapi") ||
        videoCodec == QStringLiteral("hevc_nvenc") || videoCodec == QStringLiteral("av1_nvenc") ||
        videoCodec == QStringLiteral("hevc_qsv") || videoCodec == QStringLiteral("av1_qsv") ||
        videoCodec == QStringLiteral("vp9_qsv") || videoCodec == QStringLiteral("hevc_amf") ||
        videoCodec == QStringLiteral("av1_amf") || videoCodec == QStringLiteral("hevc_videotoolbox") ||
        videoCodec == QStringLiteral("apv_vulkan");
    if (!supports10BitHdr) {
      pushIssue(
          QStringLiteral("hdrNeeds10BitCodec"), {videoCodec},
          QStringLiteral("encoder '%1' does not support 10-bit HDR10/HLG output; choose a 10-bit encoder such as HEVC, AV1, or VP9")
              .arg(videoCodec));
    }
  }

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

} // namespace FFChan
