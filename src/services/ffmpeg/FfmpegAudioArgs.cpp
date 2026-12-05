#include "services/ffmpeg/FfmpegTranscodeInternal.h"

#include <QSet>
#include <QString>
#include <QStringList>
#include <QVariantMap>

namespace FFChan {
namespace ffmpeg {

// Extracted verbatim from the original FFmpegService::buildTranscodeArgs()
// "Audio configuration & Mixing FX chain" block.
void appendAudioArguments(QStringList &args, const TranscodeContext &ctx) {
  const QVariantMap &opts = ctx.opts;
  const QString &container = ctx.container;
  const QString &audioCodec = ctx.audioCodec;
  const bool keepAudio = ctx.keepAudio;
  const QSet<QString> &availableEncoders = *ctx.availableEncoders;

  // Audio configuration & Mixing FX Chain
  if (!keepAudio) {
    args << QStringLiteral("-an");
  } else {
    // The WAV/Matroska muxers only know the Microsoft GSM 6.10 codec tag, so
    // the libgsm UI option is encoded with libgsm_ms when it is available.
    // The stream is still 8 kHz mono GSM either way.
    QString effectiveAudioCodec = audioCodec;
    if (audioCodec == "libgsm" && availableEncoders.contains(QStringLiteral("libgsm_ms"))) {
      effectiveAudioCodec = QStringLiteral("libgsm_ms");
    }
    args << QStringLiteral("-c:a") << effectiveAudioCodec;
    if (audioCodec != "copy") {
      if (audioCodec == "libopencore_amrnb") {
        // AMR-NB strictly requires 8000 Hz mono and bitrate <= 12.2 kbps
        args << QStringLiteral("-b:a") << QStringLiteral("12.2k") << QStringLiteral("-ar") << QStringLiteral("8000")
             << QStringLiteral("-ac") << QStringLiteral("1");
      } else {
        const bool lossless = (audioCodec == "flac" || audioCodec == "alac" || audioCodec == "wavpack" ||
                               audioCodec == "tta" || audioCodec == "truehd" || audioCodec == "mlp" ||
                               audioCodec.startsWith("pcm_") || audioCodec == "adpcm_ima_wav" || audioCodec == "g722");
        // Classic fixed-rate speech codecs: no -b:a (the bitrate is part of
        // the bitstream definition).
        const bool fixedBitrate =
            (audioCodec == "adpcm_ms" || audioCodec == "libgsm" || audioCodec == "libgsm_ms" ||
             audioCodec == "nellymoser" || audioCodec == "real_144" || audioCodec == "adpcm_ima_amv");
        if (audioCodec == "truehd" || audioCodec == "dca" || audioCodec == "mlp") {
          args << QStringLiteral("-strict") << QStringLiteral("-2");
        }
        const QString aRateMode = opts.value("audioRateMode", "cbr").toString();
        if ((audioCodec == "libmp3lame" || audioCodec == "libvorbis") && aRateMode == "vbr") {
          const int q = opts.value("audioVbrQuality", audioCodec == "libvorbis" ? 5 : 2).toInt();
          args << QStringLiteral("-q:a") << QString::number(q);
        } else if (!lossless && !fixedBitrate) {
          int aBitrate = opts.value("audioBitrateKbps", 192).toInt();
          if (audioCodec == "mp2") {
            aBitrate = qBound(32, aBitrate, 384);
          } else if (audioCodec == "dca" && container == "dts") {
            // Raw DTS needs a real DTS bitrate; map the UI's arbitrary value
            // to the nearest supported 384/768/1536 kbps tier.  5.1 needs at
            // least the 768 kbps tier.
            aBitrate = (aBitrate < 576) ? 384 : (aBitrate < 1152 ? 768 : 1536);
            if (opts.value("channels", 0).toInt() > 2 && aBitrate < 768)
              aBitrate = 768;
          }
          if (aBitrate > 0) {
            args << QStringLiteral("-b:a") << QStringLiteral("%1k").arg(aBitrate);
          }
        }
        if (audioCodec == "flac" || audioCodec == "wavpack") {
          const int compLvl = opts.value("audioCompressionLevel", -1).toInt();
          if (compLvl >= 0) {
            args << QStringLiteral("-compression_level") << QString::number(compLvl);
          }
        } else if (audioCodec == "libopus") {
          const QString vbrMode = opts.value("opusVbrMode").toString();
          if (vbrMode == "on" || vbrMode == "constrained" || vbrMode == "off") {
            args << QStringLiteral("-vbr") << vbrMode;
          }
          const QString app = opts.value("opusApplication").toString();
          if (app == "audio" || app == "voip" || app == "lowdelay") {
            args << QStringLiteral("-application") << app;
          }
        } else if (audioCodec == "aac") {
          const QString prof = opts.value("aacProfile").toString();
          if (prof == "aac_low" || prof == "aac_he" || prof == "aac_he_v2") {
            args << QStringLiteral("-profile:a") << prof;
          }
        }
        int sr = opts.value("sampleRate", 0).toInt();
        int ch = opts.value("channels", 0).toInt();
        if (audioCodec == "aac" && sr > 96000) {
          sr = (sr == 176400) ? 88200 : 96000;
        } else if (sr == 0 && opts.value("loudnormEnabled", false).toBool()) {
          // loudnorm upsamples internally to 192 kHz; pin output to 48 kHz when unspecified
          sr = 48000;
        }
        if (audioCodec == "mp2") {
          // MPEG Audio Layer II only accepts these rates and max. two channels.
          static const QList<int> mp2Rates{16000, 22050, 24000, 32000, 44100, 48000};
          if (sr > 0 && !mp2Rates.contains(sr))
            sr = 48000;
          if (ch > 2)
            ch = 2;
        } else if (audioCodec == "libspeex") {
          // Speex supports 8/16/32 kHz and at most two channels.
          static const QList<int> speexRates{8000, 16000, 32000};
          if (sr > 0 && !speexRates.contains(sr))
            sr = 32000;
          if (ch > 2)
            ch = 2;
        } else if (audioCodec == "dca") {
          // DCA accepts 22.05/32/44.1/48 kHz and up to 5.1 channels.
          static const QList<int> dcaRates{22050, 32000, 44100, 48000};
          if (sr > 0 && !dcaRates.contains(sr))
            sr = 48000;
          if (ch > 6)
            ch = 6;
        } else if (audioCodec == "libgsm" || audioCodec == "libgsm_ms" || audioCodec == "real_144") {
          // Both GSM 6.10 and RealAudio 1.0 are fixed at 8 kHz mono.
          sr = 8000;
          ch = 1;
        } else if (audioCodec == "nellymoser") {
          // FLV's Nellymoser stream is mono and only supports four rates.
          static const QList<int> nellyRates{8000, 11025, 22050, 44100};
          if (!nellyRates.contains(sr))
            sr = 44100;
          ch = 1;
        } else if (audioCodec == "adpcm_ima_amv") {
          // AMV stores one 22050 Hz mono ADPCM stream with 882-sample blocks.
          sr = 22050;
          ch = 1;
          args << QStringLiteral("-block_size") << QStringLiteral("882");
        }
        // mxfenc only implements 48 kHz PCM ("only 48khz is implemented"), and
        // the UI's default sample-rate option is "keep source" (0).  Pin MXF
        // output to 48 kHz instead of failing on any 44.1 kHz source.
        if (container == "mxf") {
          sr = 48000;
        }
        if (sr > 0) {
          args << QStringLiteral("-ar") << QString::number(sr);
        }
        if (ch > 0) {
          args << QStringLiteral("-ac") << QString::number(ch);
        }
      }
      const QStringList afilters = ctx.buildAudioFilters(opts, false);
      if (!afilters.isEmpty()) {
        args << QStringLiteral("-af") << afilters.join(',');
      }
    }
  }
}

} // namespace ffmpeg
} // namespace FFChan
