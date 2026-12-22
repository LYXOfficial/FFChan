#include "services/FFmpegService.h"
#include "services/ffmpeg/FfmpegRetroTune.h"
#include "services/ffmpeg/FfmpegSubtitleStyle.h"
#include "services/ffmpeg/FfmpegTranscodeInternal.h"
#include "services/ffmpeg/FfmpegUtils.h"

#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

namespace FFChan {
namespace ffmpeg {

// Extracted verbatim from the original FFmpegService::buildTranscodeArgs()
// "Video configuration" block.  The leading aliases re-create the local names
// of the enclosing function so the `args << …` sequence is unchanged.
void appendVideoArguments(QStringList &args, const TranscodeContext &ctx) {
  const QVariantMap &opts = ctx.opts;
  const QString &inputPath = ctx.inputPath;
  const QString &videoCodec = ctx.videoCodec;
  const bool keepVideo = ctx.keepVideo;
  const bool synthVideo = ctx.synthVideo;
  const bool isGifInput = ctx.isGifInput;
  const bool usingVaapiEnc = ctx.usingVaapiEnc;
  const bool usingVulkanEnc = ctx.usingVulkanEnc;
  const bool vaapiSmallFallback = ctx.vaapiSmallFallback;
  const bool burnSub = ctx.burnSub;
  const QVariantList &burnTracks = ctx.burnTracks;
  const double startTime = ctx.startTime;

  // Video configuration
  if (!keepVideo) {
    args << QStringLiteral("-vn");
  } else {
    args << QStringLiteral("-c:v") << videoCodec;
    if (videoCodec.endsWith(QStringLiteral("_mf"))) {
      // Without this MediaFoundation encodes with the software MFT while the
      // UI claims hardware; the encoder is only listed after the hardware
      // probe passed, so the flag is always valid here.
      args << QStringLiteral("-hw_encoding") << QStringLiteral("1");
    }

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
        const QString dnxHdrMode = opts.value(QStringLiteral("hdrMode"), QStringLiteral("auto")).toString();
        const bool dnxWantsHdr10Bit =
            (dnxPixFmt.isEmpty() || dnxPixFmt == QLatin1String("auto")) &&
            (dnxHdrMode == QLatin1String("hdr10") || dnxHdrMode == QLatin1String("hlg"));
        QString dnxProfile = QStringLiteral("dnxhr_hq");
        if (dnxPixFmt.contains(QStringLiteral("444"))) {
          dnxProfile = QStringLiteral("dnxhr_444");
        } else if (dnxWantsHdr10Bit || dnxPixFmt.contains(QStringLiteral("10le")) ||
                   dnxPixFmt.contains(QStringLiteral("10be"))) {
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
      // MediaFoundation has no CRF knob: always drive it with a target bitrate
      // even when the caller left rateMode on "crf".
      const bool retroBitrateOnly = isRetroBitrateOnlyVideo(videoCodec) || videoCodec.endsWith(QStringLiteral("_mf"));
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
      int srcW = videoOpts.value("sourceWidth", 0).toInt();
      int srcH = videoOpts.value("sourceHeight", 0).toInt();
      {
        const int cropW = videoOpts.value("cropW", 0).toInt();
        const int cropH = videoOpts.value("cropH", 0).toInt();
        if (cropW > 0 && cropH > 0 && !synthVideo) {
          if (srcW <= 0 || srcH <= 0) {
            const QVariantMap info = ctx.service->probeMedia(inputPath);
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

      const int rawTargetW = videoOpts.value("width", 0).toInt();
      const int rawTargetH = videoOpts.value("height", 0).toInt();
      const int rawCropW = videoOpts.value("cropW", 0).toInt();
      const int rawCropH = videoOpts.value("cropH", 0).toInt();
      const bool oddDim =
          (rawTargetW > 0 && (rawTargetW % 2) != 0) || (rawTargetH > 0 && (rawTargetH % 2) != 0) ||
          (rawTargetW <= 0 && rawTargetH <= 0 &&
           ((rawCropW > 0 && (rawCropW % 2) != 0) || (rawCropH > 0 && (rawCropH % 2) != 0)));
      const bool gifNoTarget = isGifInput && rawTargetW <= 0 && rawTargetH <= 0;
      // Odd dimensions only need fixing when the selected pixel format (or a
      // hardware encoder) rejects them; a deliberate yuv444p/odd choice stays.
      const QString requestedPixFmt = videoOpts.value("pixFmt").toString();
      const bool autoPixFmtNeedsEven = (requestedPixFmt.isEmpty() || requestedPixFmt == QStringLiteral("auto")) &&
                                       codecAutoPixFmtNeedsEven(videoCodec);
      const bool codecNeedsEven = vaapiSmallFallback || isGifInput || pixFmtNeedsEvenDimensions(requestedPixFmt) ||
                                  autoPixFmtNeedsEven || hwEncoderNeedsEvenDimensions(videoCodec);
      const bool needEven = oddDim && codecNeedsEven;

      // Normalize target/crop dimensions BEFORE buildVideoFilters() so pad/crop
      // filters never receive odd/1px sizes that yuv420p truncates or rejects
      // (e.g. pad 101x101 -> "Padded dimensions cannot be smaller", crop 1x1 -> 0).
      auto evenAlign = [](int d) { return d <= 0 ? 0 : qMax(2, (d / 2) * 2); };
      if (needEven) {
        if (rawTargetW > 0)
          videoOpts[QStringLiteral("width")] = evenAlign(rawTargetW);
        if (rawTargetH > 0)
          videoOpts[QStringLiteral("height")] = evenAlign(rawTargetH);
        if (rawCropW > 0 && rawCropH > 0) {
          int newCropW = rawCropW;
          int newCropH = rawCropH;
          if (rawTargetW <= 0 && rawTargetH <= 0) {
            newCropW = evenAlign(rawCropW);
            newCropH = evenAlign(rawCropH);
          } else {
            if (newCropW < 2)
              newCropW = 2;
            if (newCropH < 2)
              newCropH = 2;
          }
          if (srcW > 0)
            newCropW = qMin(newCropW, srcW);
          if (srcH > 0)
            newCropH = qMin(newCropH, srcH);
          videoOpts[QStringLiteral("cropW")] = newCropW;
          videoOpts[QStringLiteral("cropH")] = newCropH;
          if (srcW > 0)
            videoOpts[QStringLiteral("cropX")] = qBound(0, videoOpts.value("cropX", 0).toInt(), srcW - newCropW);
          if (srcH > 0)
            videoOpts[QStringLiteral("cropY")] = qBound(0, videoOpts.value("cropY", 0).toInt(), srcH - newCropH);
        }
      }

      QStringList vfilters = ctx.buildVideoFilters(videoOpts, false, usingVaapiEnc);
      // Macroblock alignment for classic codecs when the UI keeps the source
      // resolution (no explicit width/height was added to videoOpts).
      vfilters << retroFilters;
      const auto hwUploadInsertPos = [&vfilters]() {
        int at = vfilters.size();
        if (at >= 2 &&
            (vfilters.at(at - 2) == QStringLiteral("format=nv12") ||
             vfilters.at(at - 2) == QStringLiteral("format=p010")) &&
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
        // Insert before the hardware upload tail and before any trailing speed
        // setpts so libass renders cues at the original timestamps prior to
        // speed scaling.  Burn-in tracks are already ordered (primary first,
        // secondary above it).
        int insertAt = hwUploadInsertPos();
        if (insertAt > 0 && vfilters.at(insertAt - 1).startsWith(QStringLiteral("setpts=(PTS-STARTPTS)/"))) {
          --insertAt;
        }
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
              embedded ? inputPath : ctx.stageBurnSubtitle(track.value(QStringLiteral("path")).toString());
          const int streamIndex = embedded ? track.value(QStringLiteral("streamIndex")).toInt() : -1;
          // DEC-04: when the user follows the source style, pass no force_style at
          // all so libass keeps the ASS/SSA file's fonts and styling.
          const bool followSource = track.value(QStringLiteral("followSourceStyle")).toBool();
          const QString forceStyle =
              followSource ? QString()
                           : subtitleForceStyle(track.value(QStringLiteral("style")).toMap(),
                                                track.value(QStringLiteral("language")).toString(),
                                                i == 0 ? 24 : primaryFontSize, i > 0, primaryFontSize, primaryMarginV);
          vfilters.insert(insertAt++, subtitleBurnFilter(subtitleFile, streamIndex, forceStyle));
        }
        if (startTime > 0.001) {
          vfilters.insert(insertAt++, QStringLiteral("setpts=PTS-STARTPTS"));
        }
      }
      const QString hdrMode = opts.value(QStringLiteral("hdrMode"), QStringLiteral("auto")).toString();
      const bool isTonemap = hdrMode.startsWith(QStringLiteral("tonemap_"));
      if (isTonemap) {
        QString algo = QStringLiteral("hable");
        if (hdrMode == QLatin1String("tonemap_mobius"))
          algo = QStringLiteral("mobius");
        else if (hdrMode == QLatin1String("tonemap_reinhard"))
          algo = QStringLiteral("reinhard");
        // Linearize PQ/HLG input before tonemapping so highlights and midtones
        // map accurately, and insert before any trailing VAAPI/Vulkan hwupload.
        int insertAt = hwUploadInsertPos();
        vfilters.insert(insertAt++, QStringLiteral("zscale=t=linear:npl=100"));
        vfilters.insert(insertAt++, QStringLiteral("format=gbrpf32le"));
        vfilters.insert(insertAt++, QStringLiteral("zscale=p=bt709"));
        vfilters.insert(insertAt++, QStringLiteral("tonemap=%1:desat=0").arg(algo));
        vfilters.insert(insertAt++, QStringLiteral("zscale=t=bt709:m=bt709:r=tv"));
        if (!usingVaapiEnc && !usingVulkanEnc)
          vfilters.insert(insertAt++, QStringLiteral("format=yuv420p"));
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
          const QVariantMap capabilities = ctx.service->videoCodecCapabilities(videoCodec);
          const QStringList legal = capabilities.value(QStringLiteral("pixFmts")).toStringList();
          if (!legal.contains(chosen))
            chosen = std::move(retroPixFmt);
        }
        args << QStringLiteral("-pix_fmt") << chosen;
      } else if (!pixFmt.isEmpty() && pixFmt != "auto" && !usingVaapiEnc && !usingVulkanEnc) {
        args << QStringLiteral("-pix_fmt") << pixFmt;
      } else if ((pixFmt.isEmpty() || pixFmt == "auto") && !usingVaapiEnc && !usingVulkanEnc &&
                 videoCodec.endsWith(QStringLiteral("_mf"))) {
        // Feed the format the capability probe actually got through this
        // machine's MFT (NV12 / yuv420p / P010 differ per driver); a hardcoded
        // NV12 made MFTs that reject it fail with "format negotiation failed".
        const QString probedFmt = ctx.service->hwEncoderPixFmt(videoCodec);
        args << QStringLiteral("-pix_fmt") << (probedFmt.isEmpty() ? QStringLiteral("nv12") : probedFmt);
      } else if ((pixFmt.isEmpty() || pixFmt == "auto") && !usingVaapiEnc && !usingVulkanEnc && videoCodec == "dnxhd") {
        const bool dnxHdr = (hdrMode == QLatin1String("hdr10") || hdrMode == QLatin1String("hlg"));
        args << QStringLiteral("-pix_fmt") << (dnxHdr ? QStringLiteral("yuv422p10le") : QStringLiteral("yuv422p"));
      } else if ((pixFmt.isEmpty() || pixFmt == "auto") && !usingVaapiEnc && !usingVulkanEnc &&
                 (hdrMode == QLatin1String("hdr10") || hdrMode == QLatin1String("hlg"))) {
        if (videoCodec == QLatin1String("libx265") || videoCodec == QLatin1String("libsvtav1") ||
            videoCodec == QLatin1String("libaom-av1") || videoCodec == QLatin1String("librav1e") ||
            videoCodec == QLatin1String("libvpx-vp9") || videoCodec == QLatin1String("prores_ks") ||
            videoCodec == QLatin1String("ffv1") || videoCodec == QLatin1String("libvvenc")) {
          args << QStringLiteral("-pix_fmt") << QStringLiteral("yuv420p10le");
        } else if (videoCodec == QLatin1String("hevc_nvenc") || videoCodec == QLatin1String("av1_nvenc") ||
                   videoCodec == QLatin1String("hevc_qsv") || videoCodec == QLatin1String("av1_qsv") ||
                   videoCodec == QLatin1String("vp9_qsv") || videoCodec == QLatin1String("hevc_amf") ||
                   videoCodec == QLatin1String("av1_amf") || videoCodec == QLatin1String("hevc_videotoolbox")) {
          args << QStringLiteral("-pix_fmt") << QStringLiteral("p010le");
        }
      } else if ((pixFmt.isEmpty() || pixFmt == "auto") && !usingVaapiEnc && !usingVulkanEnc &&
                 videoCodec != "prores_ks" && videoCodec != "cfhd" && videoCodec != "ffv1" && videoCodec != "utvideo" &&
                 videoCodec != "magicyuv" && videoCodec != "huffyuv") {
        // GIF (pal8/bgra) and RGB color filters would otherwise negotiate yuv444p
        // on libx264/libx265, hurting player compatibility.
        const QString vFilter = opts.value("filterPreset", "none").toString();
        if (isGifInput || isTonemap || vFilter == "sepia" || vFilter == "cool" || vFilter == "warm") {
          args << QStringLiteral("-pix_fmt") << QStringLiteral("yuv420p");
        }
      }

      if (hdrMode == QLatin1String("sdr") || isTonemap) {
        args << QStringLiteral("-color_primaries") << QStringLiteral("bt709")
             << QStringLiteral("-color_trc") << QStringLiteral("bt709")
             << QStringLiteral("-colorspace") << QStringLiteral("bt709");
      } else if (hdrMode == QLatin1String("hdr10") || hdrMode == QLatin1String("hlg")) {
        const QString trc = (hdrMode == QLatin1String("hdr10")) ? QStringLiteral("smpte2084") : QStringLiteral("arib-std-b67");
        args << QStringLiteral("-color_primaries") << QStringLiteral("bt2020")
             << QStringLiteral("-color_trc") << trc
             << QStringLiteral("-colorspace") << QStringLiteral("bt2020nc");
        if (videoCodec == QLatin1String("libx265")) {
          const QString hdrParams = (hdrMode == QLatin1String("hdr10"))
                                        ? QStringLiteral("hdr-opt=1:repeat-headers=1:colorprim=bt2020:transfer=smpte2084:colormatrix=bt2020nc")
                                        : QStringLiteral("repeat-headers=1:colorprim=bt2020:transfer=arib-std-b67:colormatrix=bt2020nc");
          const qsizetype x265Idx = args.indexOf(QStringLiteral("-x265-params"));
          if (x265Idx >= 0 && x265Idx + 1 < args.size()) {
            args[x265Idx + 1] = args[x265Idx + 1] + QLatin1Char(':') + hdrParams;
          } else {
            args << QStringLiteral("-x265-params") << hdrParams;
          }
        }
      }
    }
  }
}

} // namespace ffmpeg
} // namespace FFChan
