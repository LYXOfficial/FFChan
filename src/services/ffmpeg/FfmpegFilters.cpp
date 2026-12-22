#include "services/FFmpegService.h"
#include "services/ffmpeg/FfmpegUtils.h"

#include <QVariantList>
#include <QVariantMap>
#include <QtMath>

namespace FFChan {

using namespace ffmpeg;

namespace {

void appendAudioReverseFilter(QStringList &afilters, const QVariantMap &opts, bool forPreview) {
  double trimDur = 0.0;
  if (forPreview) {
    trimDur = qBound(1.0, opts.value("previewDurationSec", 8.0).toDouble(), 15.0);
  } else {
    const double startTime = qMax(0.0, opts.value("startTime", 0.0).toDouble());
    const double endTime = opts.value("endTime", 0.0).toDouble();
    if (endTime > startTime && endTime > 0.0) {
      trimDur = endTime - startTime;
    }
  }
  if (trimDur > 0.0) {
    afilters << QStringLiteral("atrim=duration=%1").arg(trimDur, 0, 'f', 3) << QStringLiteral("asetpts=PTS-STARTPTS");
  }
  afilters << QStringLiteral("areverse");
}

void appendAudioSpeedFilter(QStringList &afilters, const QVariantMap &opts, const FFmpegService *service,
                            double audioSpeed, bool forPreview) {
  const QString speedMode =
      opts.value(QStringLiteral("audioSpeedMode"), QStringLiteral("stretch")).toString().trimmed().toLower();
  if (speedMode == QStringLiteral("resample")) {
    int srcSr = opts.value(QStringLiteral("sourceSampleRate"), 0).toInt();
    if (srcSr <= 0 && service) {
      const QString inputPath = opts.value(QStringLiteral("inputPath")).toString();
      if (!inputPath.isEmpty()) {
        srcSr = service->probeMedia(inputPath).value(QStringLiteral("sampleRate"), 0).toInt();
      }
    }
    if (srcSr <= 0) {
      srcSr = 48000;
      afilters << QStringLiteral("aresample=48000");
    }
    const int scaledRate = qMax(1, qRound(srcSr * audioSpeed));
    const int requestedSr = opts.value(QStringLiteral("sampleRate"), 0).toInt();
    const int outSr = requestedSr > 0 ? requestedSr : (forPreview ? 48000 : srcSr);
    afilters << QStringLiteral("asetrate=%1").arg(scaledRate) << QStringLiteral("aresample=%1").arg(outSr);
  } else {
    double remaining = audioSpeed;
    while (remaining > 2.0 + 1e-6) {
      afilters << QStringLiteral("atempo=2.0");
      remaining /= 2.0;
    }
    while (remaining < 0.5 - 1e-6) {
      afilters << QStringLiteral("atempo=0.5");
      remaining /= 0.5;
    }
    if (qAbs(remaining - 1.0) > 1e-4) {
      afilters << QStringLiteral("atempo=%1").arg(remaining, 0, 'g', 6);
    }
  }
}

} // namespace

QStringList FFmpegService::buildVideoFilters(const QVariantMap &opts, bool forPreview, bool appendVaapiUpload) const {
  QStringList vfilters;

  // 1. Video Crop
  const int cropW = opts.value("cropW", 0).toInt();
  const int cropH = opts.value("cropH", 0).toInt();
  if (cropW > 0 && cropH > 0) {
    const int cropX = qMax(0, opts.value("cropX", 0).toInt());
    const int cropY = qMax(0, opts.value("cropY", 0).toInt());
    vfilters << QStringLiteral("crop=%1:%2:%3:%4").arg(cropW).arg(cropH).arg(cropX).arg(cropY);
  }

  // 2. Rotate & Flip
  const int rot = opts.value("rotateDeg", 0).toInt();
  if (rot == 90)
    vfilters << QStringLiteral("transpose=1");
  else if (rot == -90 || rot == 270)
    vfilters << QStringLiteral("transpose=2");
  else if (rot == 180 || rot == -180)
    vfilters << QStringLiteral("hflip,vflip");
  if (opts.value("flipH", false).toBool())
    vfilters << QStringLiteral("hflip");
  if (opts.value("flipV", false).toBool())
    vfilters << QStringLiteral("vflip");

  // 3. Scale + Aspect Ratio Fit Mode (in preview cap at 640px wide & force even dimensions >= 2 for x264/yuv420p!)
  if (forPreview) {
    vfilters << QStringLiteral("scale='max(2,min(640,trunc(iw/2)*2))':-2:flags=bilinear");
  } else {
    const int w = opts.value("width", 0).toInt();
    const int h = opts.value("height", 0).toInt();
    if (w > 0 || h > 0) {
      const QString algo = sanitizeScaleAlgo(opts.value("scaleAlgo", "lanczos").toString());
      const QString aspectMode = opts.value("aspectMode", "stretch").toString();
      if (w > 0 && h > 0 && aspectMode == "crop") {
        vfilters << QStringLiteral("scale=%1:%2:force_original_aspect_ratio=increase:flags=%3").arg(w).arg(h).arg(algo);
        vfilters << QStringLiteral("crop=%1:%2").arg(w).arg(h);
      } else if (w > 0 && h > 0 && aspectMode == "pad") {
        QString padCol = opts.value("padColor", "#000000").toString();
        if (padCol.startsWith('#'))
          padCol = QStringLiteral("0x") + padCol.mid(1);
        vfilters << QStringLiteral("scale=%1:%2:force_original_aspect_ratio=decrease:flags=%3").arg(w).arg(h).arg(algo);
        vfilters << QStringLiteral("pad=%1:%2:(ow-iw)/2:(oh-ih)/2:color=%3").arg(w).arg(h).arg(padCol);
      } else {
        const QString wStr = w > 0 ? QString::number(w) : QStringLiteral("-2");
        const QString hStr = h > 0 ? QString::number(h) : QStringLiteral("-2");
        vfilters << QStringLiteral("scale=%1:%2:flags=%3").arg(wStr, hStr, algo);
      }
    }
  }

  // 4. Color EQ (brightness / contrast / saturation)
  const int vBright = opts.value("brightness", 0).toInt();
  const int vContrast = opts.value("contrast", 0).toInt();
  const int vSat = opts.value("saturation", 0).toInt();
  if (vBright != 0 || vContrast != 0 || vSat != 0) {
    const double br = qBound(-1.0, vBright / 100.0, 1.0);
    const double ct = qBound(0.1, 1.0 + vContrast / 100.0, 2.5);
    const double st = qBound(0.0, 1.0 + vSat / 100.0, 3.0);
    vfilters << QStringLiteral("eq=brightness=%1:contrast=%2:saturation=%3")
                    .arg(br, 0, 'f', 2)
                    .arg(ct, 0, 'f', 2)
                    .arg(st, 0, 'f', 2);
  }

  // 5. Video Filter Presets + Blur + Sharpen
  const QString vFilter = opts.value("filterPreset", "none").toString();
  if (vFilter == "grayscale") {
    vfilters << QStringLiteral("hue=s=0");
  } else if (vFilter == "sepia") {
    vfilters << QStringLiteral("colorchannelmixer=.393:.769:.189:0:.349:.686:.168:0:.272:.534:.131");
  } else if (vFilter == "invert") {
    vfilters << QStringLiteral("negate");
  } else if (vFilter == "cool") {
    vfilters << QStringLiteral("colorbalance=bs=0.18:bm=0.12:rs=-0.08");
  } else if (vFilter == "warm") {
    vfilters << QStringLiteral("colorbalance=rs=0.15:rm=0.10:bs=-0.10");
  }

  const int vBlur = opts.value("blurRadius", 0).toInt();
  if (vBlur > 0) {
    const int r = qBound(1, vBlur, 20);
    const QString blurAlgo = opts.value("blurAlgo", "gaussian").toString();
    if (blurAlgo == QStringLiteral("box")) {
      vfilters << QStringLiteral("boxblur=luma_radius='min(%1,max(1,trunc(min(iw,ih)/2)-1))':luma_power=1").arg(r);
    } else if (blurAlgo == QStringLiteral("avg")) {
      vfilters << QStringLiteral("avgblur=sizeX=%1:sizeY=%1").arg(r);
    } else {
      vfilters << QStringLiteral("gblur=sigma=%1").arg(r);
    }
  }
  const int vSharpen = opts.value("sharpen", 0).toInt();
  if (vSharpen > 0) {
    const double amt = (qBound(0, vSharpen, 100) / 100.0) * 2.0;
    vfilters << QStringLiteral("unsharp=5:5:%1:5:5:0.0").arg(amt, 0, 'f', 2);
  }

  if (opts.value("reverseVideo", false).toBool()) {
    double trimDur = 0.0;
    if (forPreview) {
      trimDur = qBound(1.0, opts.value("previewDurationSec", 8.0).toDouble(), 15.0);
    } else {
      const double startTime = qMax(0.0, opts.value("startTime", 0.0).toDouble());
      const double endTime = opts.value("endTime", 0.0).toDouble();
      if (endTime > startTime && endTime > 0.0) {
        trimDur = endTime - startTime;
      }
    }
    if (trimDur > 0.0) {
      vfilters << QStringLiteral("trim=duration=%1").arg(trimDur, 0, 'f', 3) << QStringLiteral("setpts=PTS-STARTPTS");
    }
    vfilters << QStringLiteral("reverse");
  }

  const double videoSpeed = resolvedSpeedFactor(opts.value("videoSpeed", 1.0));
  if (hasSpeedChange(videoSpeed)) {
    vfilters << QStringLiteral("setpts=(PTS-STARTPTS)/%1").arg(videoSpeed, 0, 'g', 6);
  }

  if (appendVaapiUpload) {
    const QString hdrMode = opts.value(QStringLiteral("hdrMode"), QStringLiteral("auto")).toString();
    const QString videoCodec = opts.value(QStringLiteral("videoCodec")).toString().trimmed().toLower();
    const QString pixFmt = opts.value(QStringLiteral("pixFmt")).toString().trimmed().toLower();
    const bool wants10Bit = (hdrMode == QLatin1String("hdr10") || hdrMode == QLatin1String("hlg")) ||
                            pixFmt.contains(QStringLiteral("10")) || pixFmt.contains(QStringLiteral("p010"));
    const bool vaapiSupports10Bit = videoCodec == QLatin1String("hevc_vaapi") ||
                                    videoCodec == QLatin1String("av1_vaapi") ||
                                    videoCodec == QLatin1String("vp9_vaapi");
    vfilters << (wants10Bit && vaapiSupports10Bit ? QStringLiteral("format=p010") : QStringLiteral("format=nv12"))
             << QStringLiteral("hwupload");
  }

  return vfilters;
}

QStringList FFmpegService::buildAudioFilters(const QVariantMap &opts, bool forPreview) const {
  QStringList afilters;

  const double audioSpeed = resolvedSpeedFactor(opts.value("audioSpeed", 1.0));
  const bool speedActive = hasSpeedChange(audioSpeed);
  const bool reverseAudio = opts.value("reverseAudio", false).toBool();

  // When speed change is active, trim/reverse on source time first, then apply
  // speed (so loudnorm's 192 kHz internal rate never distorts asetrate and
  // atrim always measures the source clip window).
  if (speedActive) {
    if (reverseAudio) {
      appendAudioReverseFilter(afilters, opts, forPreview);
    }
    appendAudioSpeedFilter(afilters, opts, this, audioSpeed, forPreview);
  }

  // 1. Musical 5-band Equalizer (Low-Shelf 100Hz, Bells 250Hz / 1kHz / 3.5kHz, High-Shelf 8kHz)
  const QVariantList eqBands = opts.value("eqBands").toList();
  if (eqBands.size() >= 1 && !qFuzzyIsNull(eqBands[0].toDouble())) {
    afilters << QStringLiteral("bass=g=%1:f=100:w=0.6").arg(eqBands[0].toDouble(), 0, 'f', 1);
  }
  if (eqBands.size() >= 2 && !qFuzzyIsNull(eqBands[1].toDouble())) {
    afilters << QStringLiteral("equalizer=f=250:t=o:w=1.4:g=%1").arg(eqBands[1].toDouble(), 0, 'f', 1);
  }
  if (eqBands.size() >= 3 && !qFuzzyIsNull(eqBands[2].toDouble())) {
    afilters << QStringLiteral("equalizer=f=1000:t=o:w=1.4:g=%1").arg(eqBands[2].toDouble(), 0, 'f', 1);
  }
  if (eqBands.size() >= 4 && !qFuzzyIsNull(eqBands[3].toDouble())) {
    afilters << QStringLiteral("equalizer=f=3500:t=o:w=1.4:g=%1").arg(eqBands[3].toDouble(), 0, 'f', 1);
  }
  if (eqBands.size() >= 5 && !qFuzzyIsNull(eqBands[4].toDouble())) {
    afilters << QStringLiteral("treble=g=%1:f=8000:w=0.6").arg(eqBands[4].toDouble(), 0, 'f', 1);
  }

  // 2. Dynamics: Compressor
  if (opts.value("compEnabled", false).toBool()) {
    const double threshDb = qBound(-40.0, opts.value("compThresholdDb", -18.0).toDouble(), 0.0);
    const double threshLin = qBound(0.001, qPow(10.0, threshDb / 20.0), 1.0);
    const double ratio = qBound(1.0, opts.value("compRatio", 4.0).toDouble(), 20.0);
    const double attack = qBound(1.0, opts.value("compAttackMs", 20.0).toDouble(), 500.0);
    const double release = qBound(10.0, opts.value("compReleaseMs", 250.0).toDouble(), 2000.0);
    const double makeupDb = qBound(0.0, opts.value("compMakeupDb", 2.0).toDouble(), 24.0);
    const double makeupLin = qBound(1.0, qPow(10.0, makeupDb / 20.0), 64.0);
    afilters << QStringLiteral("acompressor=threshold=%1:ratio=%2:attack=%3:release=%4:makeup=%5")
                    .arg(threshLin, 0, 'f', 4)
                    .arg(ratio, 0, 'f', 1)
                    .arg(attack, 0, 'f', 1)
                    .arg(release, 0, 'f', 1)
                    .arg(makeupLin, 0, 'f', 3);
  }

  // 3. Lush Multi-Stage Audible Reverb (cascaded aecho reflections so Room/Hall/Plate/Cathedral sound genuinely
  // distinct!)
  const QString reverbPreset = opts.value("reverbPreset", "none").toString();
  const int reverbWetPct = qBound(0, opts.value("reverbWet", 35).toInt(), 100);
  if (reverbPreset != "none" && reverbWetPct > 0) {
    // Audible wet response curve (35% -> ~0.58 effective gain so reverb is immediately clear and musical!)
    const double wet = qBound(0.15, 0.30 + 0.70 * (reverbWetPct / 100.0), 1.0);
    auto fmtDecays = [wet](const QList<double> &base) {
      QStringList out;
      for (double d : base) {
        out << QString::number(qBound(0.05, d * wet, 0.90), 'f', 2);
      }
      return out.join('|');
    };

    if (reverbPreset == "room") {
      afilters << QStringLiteral("aecho=0.8:0.88:35|72|118:%1").arg(fmtDecays({0.58, 0.40, 0.24}));
    } else if (reverbPreset == "hall") {
      afilters << QStringLiteral("aecho=0.8:0.88:60|125|210|320:%1").arg(fmtDecays({0.66, 0.50, 0.36, 0.24}));
      afilters << QStringLiteral("aecho=0.8:0.86:45|95:%1").arg(fmtDecays({0.46, 0.28}));
    } else if (reverbPreset == "plate") {
      afilters << QStringLiteral("aecho=0.8:0.88:22|48|82|130:%1").arg(fmtDecays({0.64, 0.48, 0.34, 0.22}));
      afilters << QStringLiteral("aecho=0.8:0.86:31|67:%1").arg(fmtDecays({0.42, 0.24}));
    } else if (reverbPreset == "cathedral") {
      afilters << QStringLiteral("aecho=0.8:0.90:90|190|330|490:%1").arg(fmtDecays({0.74, 0.58, 0.44, 0.32}));
      afilters << QStringLiteral("aecho=0.8:0.86:70|155:%1").arg(fmtDecays({0.54, 0.36}));
    } else { // custom
      const int d1 = qBound(15, opts.value("reverbDelayMs", 60).toInt(), 300);
      const int d2 = qRound(d1 * 1.65);
      const int d3 = qRound(d1 * 2.45);
      const double dec = qBound(0.10, opts.value("reverbDecay", 0.40).toDouble(), 0.88);
      afilters << QStringLiteral("aecho=0.8:0.88:%1|%2|%3:%4")
                      .arg(d1)
                      .arg(d2)
                      .arg(d3)
                      .arg(fmtDecays({qMin(0.88, dec * 1.15), dec * 0.82, dec * 0.52}));
    }
  }

  // 4. Master Volume Gain (the slider's bottom stop is a true mute)
  const double volDb = opts.value("volumeDb", 0.0).toDouble();
  if (volDb <= -60.0) {
    afilters << QStringLiteral("volume=0");
  } else if (!qFuzzyIsNull(volDb)) {
    afilters << QStringLiteral("volume=%1dB").arg(volDb, 0, 'f', 1);
  }

  // 5. Dynamics: Brickwall Limiter
  if (opts.value("limiterEnabled", false).toBool()) {
    const double ceilDb = qBound(-12.0, opts.value("limiterCeilingDb", -1.0).toDouble(), 0.0);
    const double ceilLin = qBound(0.0625, qPow(10.0, ceilDb / 20.0), 1.0);
    afilters << QStringLiteral("alimiter=limit=%1:attack=5:release=50").arg(ceilLin, 0, 'f', 4);
  }

  // 6. Dynamics: EBU R128 Loudness Normalization
  if (opts.value("loudnormEnabled", false).toBool()) {
    const double targetI = qBound(-24.0, opts.value("loudnormI", -14.0).toDouble(), -9.0);
    afilters << QStringLiteral("loudnorm=I=%1:TP=-1.5:LRA=11").arg(targetI, 0, 'f', 1);
  }

  // 7. Reverse Audio (kept at end when speed == 1.0 for filter-chain compatibility)
  if (!speedActive && reverseAudio) {
    appendAudioReverseFilter(afilters, opts, forPreview);
  }

  return afilters;
}

} // namespace FFChan
