#include "core/Localization.h"
#include "services/ImageService.h"
#include "services/image/ImageContainer.h"
#include "services/image/ImageInternal.h"

#include <QColor>
#include <QSize>
#include <QStandardPaths>
#include <QStringList>
#include <QVariantMap>
#include <QtMath>

#include <algorithm>
#include <cmath>

namespace FFChan {

using namespace image_detail;

QString ImageService::previewExportCommand(const QVariantMap &opts) const {
  if (opts.value(QStringLiteral("losslessCopy"), false).toBool())
    return {};
  const QString format = opts.value("format", "png").toString().toLower();
  const QString inputPath = opts.value("inputPath", m_sourcePath).toString();
  const QString outputPath = opts.value("outputPath").toString();
  if (inputPath.isEmpty() || outputPath.isEmpty())
    return {};

  // Conversion-only sources always go through FFmpeg (format + size), so the
  // command preview must show that real command instead of the Qt-writer cases.
  if (m_largeSource) {
    if (format == QLatin1String("heic")) {
      const int quality = qBound(1, opts.value(QStringLiteral("quality"), 88).toInt(), 100);
      const int crf = qBound(0, (100 - quality) / 2, 51);
      const int bitDepth = opts.value(QStringLiteral("heicBitDepth"), 8).toInt() == 10 ? 10 : 8;
      const QString preset = opts.value(QStringLiteral("heicPreset"), QStringLiteral("medium")).toString();
      const QString pixFmt = bitDepth == 10 ? QStringLiteral("yuv420p10le") : QStringLiteral("yuv420p");
      const QString quotedIn = inputPath.contains(QLatin1Char(' ')) ? QStringLiteral("\"%1\"").arg(inputPath) : inputPath;
      const QString quotedOut = outputPath.contains(QLatin1Char(' ')) ? QStringLiteral("\"%1\"").arg(outputPath) : outputPath;
      return QStringLiteral("%1 -y -i %2 -frames:v 1 -vf scale=out_color_matrix=bt601:out_range=full,format=%3 "
                            "-c:v libx265 -preset %4 -crf %5 -tag:v hvc1 %6")
          .arg(resolvedFFmpegPath(), quotedIn, pixFmt, preset)
          .arg(crf)
          .arg(quotedOut);
    }
    const QStringList ffArgs = buildLargeExportArgs(opts);
    if (ffArgs.isEmpty())
      return {};
    QStringList parts;
    parts << resolvedFFmpegPath();
    for (const QString &arg : ffArgs) {
      parts << (arg.contains(QLatin1Char(' ')) ? QStringLiteral("\"%1\"").arg(arg) : arg);
    }
    return parts.join(QLatin1Char(' '));
  }

  const int quality = qBound(1, opts.value("quality", 90).toInt(), 100);
  const bool exportAnimated = opts.value("exportAnimated", true).toBool();
  const bool animatedExport = isAnimated() && exportAnimated && (format == "gif" || format == "webp");

  // Formats that are written entirely by Qt's image writer (no FFmpeg child).
  if (format == "ico" || format == "bmp" || format == "ppm")
    return {};
  if (format == "png" && opts.value("pngColorMode", "auto").toString() != "indexed8")
    return {};
  if (format == "jpg" || format == "jpeg" || format == "jfif") {
    const bool progressive = opts.value("jpgProgressive", false).toBool();
    const QString sub = opts.value("jpgSubsampling", "420").toString();
    if (progressive && (sub == "420" || QStandardPaths::findExecutable(QStringLiteral("jpegtran")).isEmpty()))
      return {};
  }

  auto gifPaletteFilter = [&](bool animated) -> QString {
    const int maxColors = qBound(4, opts.value("gifMaxColors", 256).toInt(), 256);
    const bool reserveTrans = opts.value("gifReserveTransparent", true).toBool();
    const QString statsMode = animated ? opts.value("gifStatsMode", "diff").toString() : QStringLiteral("full");
    const QString dither = opts.value("gifDither", "bayer").toString();
    const int bayerScale = qBound(0, opts.value("gifBayerScale", 3).toInt(), 5);
    QString pgen = QStringLiteral("palettegen=max_colors=%1:reserve_transparent=%2:stats_mode=%3")
                       .arg(maxColors)
                       .arg(reserveTrans ? 1 : 0)
                       .arg(statsMode);
    QString puse = QStringLiteral("paletteuse=dither=%1").arg(dither);
    if (dither == "bayer")
      puse += QStringLiteral(":bayer_scale=%1").arg(bayerScale);
    if (animated && statsMode == "single")
      puse += QStringLiteral(":new=1");
    return QStringLiteral("split[s0][s1];[s0]%1[p];[s1][p]%2").arg(pgen, puse);
  };

  QStringList args;
  args << QStringLiteral("-y");
  if (animatedExport) {
    // The real export renders edited PNG frames first; the frame list itself is temporary.
    args << QStringLiteral("-f") << QStringLiteral("concat") << QStringLiteral("-safe") << QStringLiteral("0")
         << QStringLiteral("-i") << localizeText(QStringLiteral("<FFChan 临时帧序列>"));
  } else {
    // The real export encodes a processed temporary PNG; the source file is shown
    // so the command stays readable and close to what the encode stage runs.
    args << QStringLiteral("-i") << inputPath;
  }

  if (format == "gif") {
    args << QStringLiteral("-vf") << gifPaletteFilter(animatedExport);
    if (animatedExport)
      args << QStringLiteral("-loop") << QString::number(qMax(0, opts.value("gifLoop", 0).toInt()));
    else
      args << QStringLiteral("-frames:v") << QStringLiteral("1");
  } else if (format == "png") { // indexed palette PNG
    const int pngComp = qBound(0, opts.value("pngCompression", 6).toInt(), 9);
    args << QStringLiteral("-vf")
         << QStringLiteral("split[s0][s1];[s0]palettegen=max_colors=256:reserve_transparent=1[p];[s1][p]paletteuse="
                           "dither=floyd_steinberg")
         << QStringLiteral("-compression_level") << QString::number(pngComp);
  } else if (format == "webp") {
    const bool lossless = opts.value("webpLossless", false).toBool();
    const int method = qBound(0, opts.value("webpMethod", 4).toInt(), 6);
    args << QStringLiteral("-c:v") << (animatedExport ? QStringLiteral("libwebp_anim") : QStringLiteral("libwebp"))
         << QStringLiteral("-lossless") << (lossless ? QStringLiteral("1") : QStringLiteral("0"))
         << QStringLiteral("-compression_level") << QString::number(method) << QStringLiteral("-quality")
         << QString::number(quality);
    if (animatedExport)
      args << QStringLiteral("-loop") << QString::number(qMax(0, opts.value("gifLoop", 0).toInt()));
  } else if (format == "avif") {
    const int crf = qBound(0, 63 - (quality * 63) / 100, 63);
    const int speed = qBound(0, opts.value("avifSpeed", 6).toInt(), 8);
    const int bitDepth = opts.value("avifBitDepth", 8).toInt();
    args << QStringLiteral("-c:v") << QStringLiteral("libaom-av1") << QStringLiteral("-still-picture")
         << QStringLiteral("1") << QStringLiteral("-crf") << QString::number(crf) << QStringLiteral("-cpu-used")
         << QString::number(speed) << QStringLiteral("-pix_fmt")
         << (bitDepth == 10 ? QStringLiteral("yuv420p10le") : QStringLiteral("yuv420p"));
  } else if (format == "heic") {
    const int crf = qBound(0, (100 - quality) / 2, 51);
    const QString preset = opts.value(QStringLiteral("heicPreset"), QStringLiteral("medium")).toString();
    const int bitDepth = opts.value(QStringLiteral("heicBitDepth"), 8).toInt() == 10 ? 10 : 8;
    args << QStringLiteral("-vf")
         << QStringLiteral("scale=out_color_matrix=bt601:out_range=full,format=%1")
                .arg(bitDepth == 10 ? QStringLiteral("yuv420p10le") : QStringLiteral("yuv420p"))
         << QStringLiteral("-c:v") << QStringLiteral("libx265") << QStringLiteral("-preset") << preset
         << QStringLiteral("-crf") << QString::number(crf) << QStringLiteral("-tag:v") << QStringLiteral("hvc1");
  } else if (format == "jpg" || format == "jpeg" || format == "jfif") {
    const QString sub = opts.value("jpgSubsampling", "420").toString();
    const QString pixFmt = (sub == "444")   ? QStringLiteral("yuvj444p")
                           : (sub == "422") ? QStringLiteral("yuvj422p")
                                            : QStringLiteral("yuvj420p");
    const int qscale = qBound(2, 31 - (quality * 29) / 100, 31);
    args << QStringLiteral("-c:v") << QStringLiteral("mjpeg") << QStringLiteral("-pix_fmt") << pixFmt
         << QStringLiteral("-q:v") << QString::number(qscale);
  } else if (format == "jp2") {
    const bool lossless = opts.value("jp2Lossless", false).toBool();
    args << QStringLiteral("-c:v") << QStringLiteral("jpeg2000");
    if (lossless)
      args << QStringLiteral("-pred") << QStringLiteral("1");
    else
      args << QStringLiteral("-q:v") << QString::number(qBound(1, 31 - (quality * 29) / 100, 31));
  } else if (format == "tiff") {
    args << QStringLiteral("-c:v") << QStringLiteral("tiff") << QStringLiteral("-compression_algo")
         << opts.value("tiffCompression", "deflate").toString();
  } else if (format == "tga") {
    args << QStringLiteral("-c:v") << QStringLiteral("targa") << QStringLiteral("-rle")
         << (opts.value("tgaRle", true).toBool() ? QStringLiteral("1") : QStringLiteral("0"));
  } else if (format == "qoi") {
    args << QStringLiteral("-c:v") << QStringLiteral("qoi");
  } else if (format == "exr") {
    args << QStringLiteral("-c:v") << QStringLiteral("exr") << QStringLiteral("-compression")
         << opts.value("exrCompression", "zip1").toString();
  } else if (format == "hdr") {
    args << QStringLiteral("-c:v") << QStringLiteral("hdr");
  } else {
    return {};
  }
  args << outputPath;

  QStringList parts;
  parts << resolvedFFmpegPath();
  for (const QString &arg : args) {
    parts << (arg.contains(' ') ? QStringLiteral("\"%1\"").arg(arg) : arg);
  }
  return parts.join(QLatin1Char(' '));
}

QStringList ImageService::largeExportArguments(const QVariantMap &opts) const { return buildLargeExportArgs(opts); }

QStringList ImageService::buildLargeExportArgs(const QVariantMap &opts) const {
  const QString inputPath = opts.value(QStringLiteral("inputPath"), m_sourcePath).toString();
  const QString outputPath = opts.value(QStringLiteral("outputPath")).toString();
  const QString format = opts.value(QStringLiteral("format"), QStringLiteral("png")).toString().toLower();
  if (inputPath.isEmpty() || outputPath.isEmpty())
    return {};
  // ICO has no FFmpeg muxer and HEIC requires an ISO BMFF still-image wrapper
  // after libx265 encoding; both run inside exportImageWithSnapshot() instead of
  // raw FFmpeg CLI output.
  if (format == QLatin1String("ico") || format == QLatin1String("heic"))
    return {};
  if (probeImageContainer(inputPath).isLivePhotoArchive)
    return {};

  const QSize sourceSize = probeImageDimensions(inputPath);
  if (!sourceSize.isValid() || sourceSize.width() <= 0 || sourceSize.height() <= 0)
    return {};

  const int quality = qBound(1, opts.value(QStringLiteral("quality"), 90).toInt(), 100);
  const QString scaleAlgo = opts.value(QStringLiteral("scaleAlgo"), QStringLiteral("lanczos")).toString();
  const bool stripMetadata = opts.value(QStringLiteral("stripMetadata"), false).toBool();
  const bool animatedOut = opts.value(QStringLiteral("exportAnimated"), false).toBool() &&
                           (format == QLatin1String("gif") || format == QLatin1String("webp"));
  // Only format, output size, and axis-aligned ±90°/180° rotation/flip are
  // supported in large-image mode; ignore crop/free-angle/matting/filter edits.
  const double rawRot = opts.value(QStringLiteral("rotateDeg"), 0.0).toDouble();
  const double nearestQuarter = qRound(rawRot / 90.0) * 90.0;
  const int quarterTurns = (!qFuzzyIsNull(rawRot) && std::abs(rawRot - nearestQuarter) < 1e-6)
                               ? (((qRound(nearestQuarter / 90.0) % 4) + 4) % 4)
                               : 0;
  const bool flipH = opts.value(QStringLiteral("flipH"), false).toBool();
  const bool flipV = opts.value(QStringLiteral("flipV"), false).toBool();

  const QSize orientedSize =
      (quarterTurns == 1 || quarterTurns == 3) ? QSize(sourceSize.height(), sourceSize.width()) : sourceSize;

  QVariantMap scaleOpts = opts;
  scaleOpts[QStringLiteral("cropEnabled")] = false;
  scaleOpts[QStringLiteral("rotateDeg")] = 0;
  scaleOpts[QStringLiteral("flipH")] = false;
  scaleOpts[QStringLiteral("flipV")] = false;
  const QSize targetSize = estimateExportSize(orientedSize, scaleOpts);

  QStringList args;
  args << QStringLiteral("-y") << QStringLiteral("-i") << inputPath << QStringLiteral("-fflags")
       << QStringLiteral("+bitexact");
  if (stripMetadata)
    args << QStringLiteral("-map_metadata") << QStringLiteral("-1");

  QStringList vfilters;
  if (flipH)
    vfilters << QStringLiteral("hflip");
  if (flipV)
    vfilters << QStringLiteral("vflip");
  if (quarterTurns == 1)
    vfilters << QStringLiteral("transpose=1");
  else if (quarterTurns == 2)
    vfilters << QStringLiteral("hflip,vflip");
  else if (quarterTurns == 3)
    vfilters << QStringLiteral("transpose=2");
  if (targetSize.isValid() && targetSize.width() > 0 && targetSize.height() > 0 &&
      (targetSize.width() != orientedSize.width() || targetSize.height() != orientedSize.height())) {
    vfilters << QStringLiteral("scale=%1:%2:flags=%3")
                    .arg(targetSize.width())
                    .arg(targetSize.height())
                    .arg(ffmpegScaleFlags(scaleAlgo));
  }
  QString filter = vfilters.join(QLatin1Char(','));

  const QString pngColorMode = opts.value(QStringLiteral("pngColorMode"), QStringLiteral("auto")).toString();
  const bool nonAlphaFormat =
      format == QLatin1String("jpg") || format == QLatin1String("jpeg") || format == QLatin1String("jfif") ||
      format == QLatin1String("bmp") ||
      format == QLatin1String("ppm") || format == QLatin1String("hdr") ||
      (format == QLatin1String("gif") && !opts.value(QStringLiteral("gifReserveTransparent"), true).toBool()) ||
      (format == QLatin1String("png") && pngColorMode == QLatin1String("rgb24"));
  const bool flattenAlpha = opts.value(QStringLiteral("flattenAlpha"), false).toBool() && nonAlphaFormat;
  if (flattenAlpha) {
    const QSize canvas = targetSize.isValid() ? targetSize : orientedSize;
    QString background;
    if (opts.value(QStringLiteral("alphaFillMode"), QStringLiteral("color")).toString() == QLatin1String("checker")) {
      // Checkerboard background: white/light-grey cells, same visual as the Qt
      // preview's alpha replacement.
      const int step = qMax(8, qMin(canvas.width(), canvas.height()) / 40);
      background = QStringLiteral("color=c=white:s=%1x%2,geq=r='if(mod(floor(X/%3)+floor(Y/%3),2),255,220)'"
                                  ":g='if(mod(floor(X/%3)+floor(Y/%3),2),255,223)'"
                                  ":b='if(mod(floor(X/%3)+floor(Y/%3),2),255,230)'"
                                  ":a=255[bg]")
                       .arg(canvas.width())
                       .arg(canvas.height())
                       .arg(step);
    } else {
      const QColor fill(opts.value(QStringLiteral("alphaFillColor"), QStringLiteral("#ffffff")).toString());
      const QRgb rgb = fill.isValid() ? fill.rgb() : qRgb(255, 255, 255);
      const quint32 rgbValue = static_cast<quint32>(rgb) & 0xffffffu;
      const QString hex = QStringLiteral("0x%1").arg(QString::number(rgbValue, 16).rightJustified(6, QLatin1Char('0')));
      background = QStringLiteral("color=c=%1:s=%2x%3[bg]").arg(hex).arg(canvas.width()).arg(canvas.height());
    }
    const QString foreground =
        filter.isEmpty() ? QStringLiteral("format=rgba[fg]") : (filter + QStringLiteral(",format=rgba[fg]"));
    filter = foreground + QLatin1Char(';') + background + QStringLiteral(";[bg][fg]overlay=shortest=1:format=auto");
  }

  QString palette;
  if (format == QLatin1String("gif")) {
    palette = gifPaletteFilterGraph(opts, animatedOut);
  } else if (format == QLatin1String("png") && pngColorMode == QLatin1String("indexed8")) {
    palette = QStringLiteral("split[s0][s1];[s0]palettegen=max_colors=256:reserve_transparent=1[p];[s1][p]paletteuse="
                             "dither=floyd_steinberg");
  }
  if (!palette.isEmpty())
    filter = filter.isEmpty() ? palette : (filter + QLatin1Char(',') + palette);
  if (!filter.isEmpty())
    args << QStringLiteral("-vf") << filter;

  if (format == QLatin1String("png")) {
    args << QStringLiteral("-c:v") << QStringLiteral("png") << QStringLiteral("-compression_level")
         << QString::number(qBound(0, opts.value(QStringLiteral("pngCompression"), 6).toInt(), 9));
    if (pngColorMode == QLatin1String("rgb24"))
      args << QStringLiteral("-pix_fmt") << QStringLiteral("rgb24");

  } else if (format == QLatin1String("jpg") || format == QLatin1String("jpeg") || format == QLatin1String("jfif")) {
    const QString sub = opts.value(QStringLiteral("jpgSubsampling"), QStringLiteral("420")).toString();
    const QString pixFmt = (sub == QLatin1String("444"))   ? QStringLiteral("yuvj444p")
                           : (sub == QLatin1String("422")) ? QStringLiteral("yuvj422p")
                                                           : QStringLiteral("yuvj420p");
    const int qscale = qBound(2, 31 - (quality * 29) / 100, 31);
    // Progressive JPEG needs jpegtran/Qt post-processing; the large-image path
    // uses FFmpeg's baseline MJPEG encoder and ignores that toggle.
    args << QStringLiteral("-c:v") << QStringLiteral("mjpeg") << QStringLiteral("-pix_fmt") << pixFmt
         << QStringLiteral("-q:v") << QString::number(qscale);
  } else if (format == QLatin1String("webp")) {
    const bool lossless = opts.value(QStringLiteral("webpLossless"), false).toBool();
    const int method = qBound(0, opts.value(QStringLiteral("webpMethod"), 4).toInt(), 6);
    args << QStringLiteral("-c:v") << (animatedOut ? QStringLiteral("libwebp_anim") : QStringLiteral("libwebp"))
         << QStringLiteral("-lossless") << (lossless ? QStringLiteral("1") : QStringLiteral("0"))
         << QStringLiteral("-compression_level") << QString::number(method) << QStringLiteral("-quality")
         << QString::number(quality);
    if (animatedOut)
      args << QStringLiteral("-loop") << QString::number(qMax(0, opts.value(QStringLiteral("gifLoop"), 0).toInt()));
  } else if (format == QLatin1String("gif")) {
    args << QStringLiteral("-c:v") << QStringLiteral("gif");
    if (animatedOut)
      args << QStringLiteral("-loop") << QString::number(qMax(0, opts.value(QStringLiteral("gifLoop"), 0).toInt()));
  } else if (format == QLatin1String("avif")) {
    const int crf = qBound(0, 63 - (quality * 63) / 100, 63);
    const int speed = qBound(0, opts.value(QStringLiteral("avifSpeed"), 6).toInt(), 8);
    const int bitDepth = opts.value(QStringLiteral("avifBitDepth"), 8).toInt();
    args << QStringLiteral("-c:v") << QStringLiteral("libaom-av1") << QStringLiteral("-still-picture")
         << QStringLiteral("1") << QStringLiteral("-crf") << QString::number(crf) << QStringLiteral("-cpu-used")
         << QString::number(speed) << QStringLiteral("-pix_fmt")
         << (bitDepth == 10 ? QStringLiteral("yuv420p10le") : QStringLiteral("yuv420p"));
  } else if (format == QLatin1String("jp2")) {
    const bool lossless = opts.value(QStringLiteral("jp2Lossless"), false).toBool();
    args << QStringLiteral("-c:v") << QStringLiteral("jpeg2000");
    if (lossless)
      args << QStringLiteral("-pred") << QStringLiteral("1");
    else
      args << QStringLiteral("-q:v") << QString::number(qBound(1, 31 - (quality * 29) / 100, 31));
  } else if (format == QLatin1String("tiff")) {
    args << QStringLiteral("-c:v") << QStringLiteral("tiff") << QStringLiteral("-compression_algo")
         << opts.value(QStringLiteral("tiffCompression"), QStringLiteral("deflate")).toString();
  } else if (format == QLatin1String("tga")) {
    args << QStringLiteral("-c:v") << QStringLiteral("targa") << QStringLiteral("-rle")
         << (opts.value(QStringLiteral("tgaRle"), true).toBool() ? QStringLiteral("1") : QStringLiteral("0"));
  } else if (format == QLatin1String("qoi")) {
    args << QStringLiteral("-c:v") << QStringLiteral("qoi");
  } else if (format == QLatin1String("exr")) {
    args << QStringLiteral("-c:v") << QStringLiteral("exr") << QStringLiteral("-compression")
         << opts.value(QStringLiteral("exrCompression"), QStringLiteral("zip1")).toString();
  } else if (format == QLatin1String("bmp")) {
    args << QStringLiteral("-c:v") << QStringLiteral("bmp");
  } else if (format == QLatin1String("ppm")) {
    args << QStringLiteral("-c:v") << QStringLiteral("ppm");
  } else if (format == QLatin1String("hdr")) {
    args << QStringLiteral("-c:v") << QStringLiteral("hdr");
  } else {
    return {};
  }

  if (!animatedOut)
    args << QStringLiteral("-frames:v") << QStringLiteral("1");
  args << outputPath;
  return args;
}

} // namespace FFChan
