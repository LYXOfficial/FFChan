#include "services/FFmpegService.h"
#include "services/ffmpeg/FfmpegUtils.h"

#include <QVariantList>
#include <QVariantMap>

namespace FFChan {

using namespace ffmpeg;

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
       // MediaFoundation exposes rate control through the OS MFT only; no CRF.
       c.endsWith("_mf") ||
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
  } else if (c.endsWith("_mf")) {
    // Depends on the driver's MFT: AMD/Intel H.264 MFTs usually take NV12 only,
    // some accept yuv420p. "auto" reuses whatever the hardware probe accepted.
    pixFmts = {"auto", "nv12", "yuv420p"};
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

} // namespace FFChan
