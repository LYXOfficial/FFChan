#include "services/FFmpegService.h"
#include "services/ffmpeg/FfmpegUtils.h"

#include <QString>
#include <QVariantList>
#include <QVariantMap>

namespace FFChan {

using namespace ffmpeg;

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
         << makeOption("flv", "FLV1 · flv · Sorenson")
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
    list << makeOption("wmv2", "WMV2 · wmv2") << makeUncommonOption("wmv1", "WMV1 · wmv1")
         << makeOption("libx264", "H.264 · libx264") << makeOption("mpeg4", "MPEG-4 · mpeg4")
         << makeUncommonOption("msmpeg4", "MS MPEG-4 v3 · msmpeg4")
         << makeUncommonOption("msmpeg4v2", "MS MPEG-4 v2 · msmpeg4v2") << makeOption("copy", "Stream copy · Copy")
         << makeOption("none", "No video stream");
  } else if (c == "mpg" || c == "vob") {
    list << makeUncommonOption("mpeg2video", "MPEG-2 · mpeg2video") << makeUncommonOption("mpeg1video", "MPEG-1 · mpeg1video")
         << makeOption("copy", "Stream copy · Copy") << makeOption("none", "No video stream");
  } else if (c == "3gp") {
    list << makeOption("libx264", "H.264 · libx264") << makeOption("mpeg4", "MPEG-4 · mpeg4")
         << makeUncommonOption("h263", "H.263 · h263 CIF") << makeOption("copy", "Stream copy · Copy")
         << makeOption("none", "No video stream");
  } else if (c == "mxf") {
    // mxfenc has no essence container UL for VC-2, so it fails at write-header
    // time ("codec not currently supported in container"). VC-2 stays available
    // for MOV/MKV where the muxers support it.
    list << makeOption("mpeg2video", "MPEG-2 Broadcast · mpeg2video") << makeOption("dnxhd", "Avid DNxHR · dnxhd")
         << makeUncommonOption("dvvideo", "DV · dvvideo 720×480/720×576") << makeOption("libx264", "H.264 · libx264")
         << makeOption("copy", "Stream copy · Copy");
  } else if (c == "avi") {
    list << makeOption("libx264", "H.264 · libx264") << makeOption("mpeg4", "MPEG-4 · mpeg4 · Xvid")
         << makeOption("mjpeg", "Motion JPEG · mjpeg") << makeOption("ffv1", "FFV1 · ffv1 · lossless archive")
         << makeOption("utvideo", "Ut Video · utvideo · lossless") << makeOption("magicyuv", "MagicYUV · magicyuv · lossless")
         << makeOption("huffyuv", "HuffYUV · huffyuv · lossless")
         << makeOption("cfhd", "GoPro CineForm HD · cfhd")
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
    list << makeOption("libvvenc", "H.266 / VVC · libvvenc") << makeUncommonOption("mpeg2video", "MPEG-2 · mpeg2video")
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
    list << makeOption("prores_ks", "Apple ProRes · prores_ks") << makeOption("cfhd", "GoPro CineForm HD · cfhd")
         << makeOption("vc2", "SMPTE VC-2 · vc2 · Dirac")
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
      list << makeUncommonOption("mpeg2video", "MPEG-2 · mpeg2video") << makeUncommonOption("mpeg1video", "MPEG-1 · mpeg1video")
           << makeUncommonOption("mjpeg", "Motion JPEG · mjpeg");
    }
    if (m_apvOutputAvailable)
      list << makeUncommonOption("apv_vulkan", "APV · apv_vulkan · HW");

    if (c == "mkv" || c == "nut") {
      list << makeOption("prores_ks", "Apple ProRes · prores_ks") << makeOption("dnxhd", "Avid DNxHR · dnxhd")
           << makeOption("cfhd", "GoPro CineForm HD · cfhd") << makeOption("ffv1", "FFV1 · ffv1 · lossless archive")
           << makeOption("utvideo", "Ut Video · utvideo · lossless") << makeOption("magicyuv", "MagicYUV · magicyuv · lossless")
           << makeOption("huffyuv", "HuffYUV · huffyuv · lossless") << makeOption("vc2", "SMPTE VC-2 · vc2 · Dirac")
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
    list << makeOption("mp2", "MPEG Audio Layer II · mp2") << makeOption("copy", "Stream copy · Copy");
  } else if (c == "spx") {
    list << makeUncommonOption("libspeex", "Speex · libspeex") << makeOption("copy", "Stream copy · Copy");
  } else if (c == "dts") {
    list << makeUncommonOption("dca", "DTS · dca") << makeOption("copy", "Stream copy · Copy");
  } else if (c == "m4a") {
    list << makeOption("aac", "AAC · aac") << makeOption("alac", "ALAC · alac · lossless")
         << makeOption("copy", "Stream copy · Copy");
  } else if (c == "aac") {
    list << makeOption("aac", "AAC · aac") << makeOption("copy", "Stream copy · Copy");
  } else if (c == "flac") {
    list << makeOption("flac", "FLAC · flac · lossless") << makeOption("copy", "Stream copy · Copy");
  } else if (c == "wav") {
    list << makeOption("pcm_s16le", "PCM 16-bit · pcm_s16le") << makeOption("pcm_s24le", "PCM 24-bit · pcm_s24le")
         << makeOption("pcm_s32le", "PCM 32-bit · pcm_s32le") << makeOption("pcm_f32le", "PCM 32-bit Float · pcm_f32le")
         << makeUncommonOption("pcm_u8", "PCM 8-bit · pcm_u8") << makeOption("adpcm_ima_wav", "IMA ADPCM · adpcm_ima_wav")
         << makeUncommonOption("adpcm_ms", "Microsoft ADPCM · adpcm_ms")
         // WAV's WAVE-tag table only knows GSM 6.10 (= gsm_ms), so the
         // libgsm option is transparently encoded with libgsm_ms at 8 kHz mono.
         << makeUncommonOption("libgsm", "GSM 6.10 · libgsm") << makeOption("pcm_alaw", "G.711 A-law · pcm_alaw")
         << makeOption("pcm_mulaw", "G.711 μ-law · pcm_mulaw") << makeOption("mp2", "MPEG Audio Layer II · mp2");
  } else if (c == "aiff" || c == "au") {
    list << makeOption("pcm_s16be", "PCM 16-bit BE · pcm_s16be") << makeOption("pcm_s24be", "PCM 24-bit BE · pcm_s24be");
  } else if (c == "caf") {
    list << makeOption("alac", "ALAC · alac · lossless") << makeOption("pcm_s16le", "PCM 16-bit · pcm_s16le");
  } else if (c == "ogg" || c == "ogv") {
    list << makeOption("libvorbis", "Vorbis · libvorbis") << makeOption("libopus", "Opus · libopus")
         << makeOption("flac", "FLAC · flac · lossless") << makeUncommonOption("libspeex", "Speex · libspeex");
  } else if (c == "opus") {
    list << makeOption("libopus", "Opus · libopus") << makeOption("copy", "Stream copy · Copy");
  } else if (c == "ac3") {
    list << makeOption("ac3", "Dolby AC-3 · ac3") << makeOption("copy", "Stream copy · Copy");
  } else if (c == "wma" || c == "wmv" || c == "asf") {
    list << makeOption("wmav2", "WMAv2 · wmav2") << makeOption("wmav1", "WMAv1 · wmav1")
         << makeOption("libmp3lame", "MP3 · libmp3lame") << makeOption("copy", "Stream copy · Copy");
  } else if (c == "amr") {
    list << makeOption("libopencore_amrnb", "AMR-NB · libopencore_amrnb");
  } else if (c == "apv" || c == "m1v") {
    list << makeOption("none", "No audio stream");
  } else if (c == "wv") {
    list << makeOption("wavpack", "WavPack · wavpack · lossless");
  } else if (c == "mpg" || c == "vob") {
    list << makeOption("mp2", "MPEG Audio Layer II · mp2") << makeOption("ac3", "Dolby AC-3 · ac3")
         << makeOption("copy", "Stream copy · Copy");
  } else if (c == "mxf") {
    list << makeOption("pcm_s16le", "PCM 16-bit · pcm_s16le") << makeOption("pcm_s24le", "PCM 24-bit · pcm_s24le");
  } else if (c == "3gp") {
    list << makeOption("aac", "AAC · aac") << makeOption("libopencore_amrnb", "AMR-NB · libopencore_amrnb")
         << makeOption("copy", "Stream copy · Copy");
  } else if (c == "flv" || c == "f4v") {
    list << makeOption("aac", "AAC · aac") << makeOption("libmp3lame", "MP3 · libmp3lame");
    // Nellymoser is the classic FLV speech codec (mono, fixed bitrate). It is
    // not a legal F4V/MP4 audio codec, so keep it FLV-only.
    if (c == "flv")
      list << makeUncommonOption("nellymoser", "Nellymoser · nellymoser");
    list << makeOption("copy", "Stream copy · Copy") << makeOption("none", "No audio stream");
  } else if (c == "mov") {
    list << makeOption("aac", "AAC · aac") << makeOption("alac", "ALAC · alac · lossless")
         << makeOption("libmp3lame", "MP3 · libmp3lame") << makeOption("ac3", "Dolby AC-3 · ac3")
         << makeOption("eac3", "Dolby Digital Plus (E-AC-3) · eac3") << makeOption("pcm_s16le", "PCM 16-bit · pcm_s16le")
         << makeOption("pcm_s24le", "PCM 24-bit · pcm_s24le") << makeOption("mp2", "MPEG Audio Layer II · mp2")
         << makeOption("copy", "Stream copy · Copy") << makeOption("none", "No audio stream");
  } else if (c == "m4v") {
    list << makeOption("aac", "AAC · aac") << makeOption("alac", "ALAC · alac · lossless") << makeOption("ac3", "Dolby AC-3 · ac3")
         << makeOption("eac3", "Dolby Digital Plus (E-AC-3) · eac3") << makeOption("copy", "Stream copy · Copy")
         << makeOption("none", "No audio stream");
  } else if (c == "avi") {
    list << makeOption("libmp3lame", "MP3 · libmp3lame") << makeOption("aac", "AAC · aac") << makeOption("ac3", "Dolby AC-3 · ac3")
         << makeOption("pcm_s16le", "PCM 16-bit · pcm_s16le") << makeUncommonOption("pcm_u8", "PCM 8-bit · pcm_u8")
         << makeUncommonOption("adpcm_ms", "Microsoft ADPCM · adpcm_ms") << makeOption("mp2", "MPEG Audio Layer II · mp2")
         << makeOption("copy", "Stream copy · Copy") << makeOption("none", "No audio stream");
  } else if (c == "rm" || c == "rmvb") {
    list << makeOption("ac3", "Dolby AC-3 · ac3") << makeOption("aac", "AAC · aac")
         << makeUncommonOption("real_144", "RealAudio 1.0 · real_144") << makeOption("copy", "Stream copy · Copy")
         << makeOption("none", "No audio stream");
  } else if (c == "amv") {
    // The AMV muxer needs exactly one audio stream; adpcm_ima_amv is fixed at
    // 22050 Hz mono, so the argument builder forces those values.
    list << makeUncommonOption("adpcm_ima_amv", "ADPCM IMA AMV · adpcm_ima_amv");
  } else if (c == "ts") {
    list << makeOption("aac", "AAC · aac") << makeOption("libmp3lame", "MP3 · libmp3lame") << makeOption("ac3", "Dolby AC-3 · ac3")
         << makeOption("eac3", "Dolby Digital Plus (E-AC-3) · eac3") << makeOption("mp2", "MPEG Audio Layer II · mp2")
         << makeOption("copy", "Stream copy · Copy") << makeOption("none", "No audio stream");
  } else if (c == "m3u8" || c == "m3u") {
    list << makeOption("aac", "AAC · aac") << makeOption("libmp3lame", "MP3 · libmp3lame") << makeOption("ac3", "Dolby AC-3 · ac3")
         << makeOption("copy", "Stream copy · Copy") << makeOption("none", "No audio stream");
  } else {
    // mp4, mkv, mka, nut
    list << makeOption("aac", "AAC · aac") << makeOption("libopus", "Opus · libopus")
         << makeOption("libmp3lame", "MP3 · libmp3lame") << makeOption("flac", "FLAC · flac · lossless")
         << makeOption("ac3", "Dolby AC-3 · ac3") << makeOption("eac3", "Dolby Digital Plus (E-AC-3) · eac3")
         << makeOption("alac", "ALAC · alac · lossless") << makeOption("pcm_s16le", "PCM 16-bit · pcm_s16le");
    if (c == "mp4") {
      list << makeUncommonOption("libvorbis", "Vorbis · libvorbis") << makeUncommonOption("dca", "DTS · dca")
           << makeOption("pcm_s24le", "PCM 24-bit · pcm_s24le") << makeOption("pcm_s32le", "PCM 32-bit · pcm_s32le")
           << makeOption("pcm_f32le", "PCM 32-bit Float · pcm_f32le") << makeOption("pcm_s16be", "PCM 16-bit BE · pcm_s16be")
           << makeOption("pcm_s24be", "PCM 24-bit BE · pcm_s24be");
    }
    if (c == "mkv" || c == "mka" || c == "nut") {
      list << makeOption("pcm_s24le", "PCM 24-bit · pcm_s24le") << makeOption("pcm_f32le", "PCM 32-bit Float · pcm_f32le")
           << makeOption("wavpack", "WavPack · wavpack · lossless") << makeOption("tta", "TTA · tta · lossless")
           << makeOption("truehd", "Dolby TrueHD · truehd · lossless") << makeOption("mlp", "MLP · mlp · lossless")
           << makeUncommonOption("dca", "DTS · dca") << makeOption("libvorbis", "Vorbis · libvorbis")
           << makeUncommonOption("libspeex", "Speex · libspeex")
           // Matroska also has no GSM WAVE tag; see the WAV note above.
           << makeUncommonOption("libgsm", "GSM 6.10 · libgsm") << makeOption("mp2", "MPEG Audio Layer II · mp2");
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

} // namespace FFChan
