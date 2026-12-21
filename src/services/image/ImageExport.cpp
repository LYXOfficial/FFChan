#include "core/Localization.h"
#include "services/ImageService.h"
#include "services/image/ImageContainer.h"
#include "services/image/ImageExportInternal.h"
#include "services/image/ImageInternal.h"

#include <QColor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QImageWriter>
#include <QList>
#include <QPainter>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QTextStream>
#include <QVariantList>
#include <QVariantMap>
#include <QVector>

#include <memory>

namespace FFChan {

using namespace image_detail;

QImage ImageService::applyAlphaReplacement(const QImage &src, const QString &mode, const QColor &fillColor) const {
  if (src.isNull())
    return src;
  QImage out(src.size(), QImage::Format_RGB32);
  QPainter p(&out);
  if (mode == "checker") {
    const int step = qMax(8, qMin(src.width(), src.height()) / 40);
    out.fill(QColor("#FFFFFF"));
    const QColor grey("#DCDFE6");
    for (int y = 0; y < out.height(); y += step) {
      for (int x = 0; x < out.width(); x += step) {
        if (((x / step) + (y / step)) % 2 == 1) {
          p.fillRect(x, y, step, step, grey);
        }
      }
    }
  } else {
    out.fill(fillColor.isValid() ? fillColor : Qt::white);
  }
  p.drawImage(0, 0, src);
  p.end();
  return out;
}

bool ImageService::exportImage(const QVariantMap &opts) {
  const QVariantMap res = exportImageWithSnapshot(opts, captureExportSnapshot());
  m_lastSuccess = res.value(QStringLiteral("ok"), false).toBool();
  m_lastMessage = res.value(QStringLiteral("message")).toString();
  emit statusChanged();
  return m_lastSuccess;
}

QVariantMap ImageService::exportImageWithSnapshot(const QVariantMap &opts, const ExportSnapshot &snap) const {
  auto finish = [](bool ok, const QString &msg) -> QVariantMap {
    return QVariantMap{{QStringLiteral("ok"), ok}, {QStringLiteral("message"), msg}};
  };

  QVariantMap effectiveOpts = opts;
  const QString reqInput = opts.value("inputPath").toString();

  // Lossless image stream copy: bypass decoding and pixel re-encoding completely,
  // copying the original encoded bitstream and only applying EXIF changes.
  if (effectiveOpts.value(QStringLiteral("losslessCopy"), false).toBool()) {
    const image_export_detail::ExportOutcome copy =
        image_export_detail::exportLosslessCopy(effectiveOpts, reqInput, snap.sourcePath, snap.sourceExifTiff);
    return finish(copy.ok, copy.message);
  }
  // Conversion-only export: the original file is processed by FFmpeg, so the
  // in-process image (when present) is only a <=640 px preview. The decision is
  // per input file, not per currently-previewed image, so a batch containing a
  // small file still uses the normal Qt editing path while a large one streams
  // through FFmpeg.
  const bool largeExport = reqInput.isEmpty()
                               ? (snap.largeSource || m_largeSource)
                               : (isLargeImage(reqInput) || (reqInput == snap.sourcePath && snap.largeSource));
  QImage localStatic;
  QVector<QImage> localAnimFrames;
  QVector<int> localAnimDelays;
  const bool useExternalInput =
      !largeExport && !reqInput.isEmpty() && (reqInput != snap.sourcePath || snap.sourceImage.isNull());
  if (useExternalInput) {
    QString decodeError;
    if (!decodeImageFile(reqInput, localStatic, localAnimFrames, localAnimDelays, nullptr, &decodeError, nullptr,
                         nullptr)) {
      const QString detail = decodeError.isEmpty() ? QString() : QStringLiteral("（%1）").arg(decodeError);
      return finish(false,
                    localizeText(QStringLiteral("无法解码图片：%1%2")).arg(QFileInfo(reqInput).fileName(), detail));
    }
    localStatic = localStatic.convertToFormat(QImage::Format_ARGB32);
    effectiveOpts[QStringLiteral("ignoreStrokes")] = true;
  }

  const QImage &srcImage = useExternalInput ? localStatic : snap.sourceImage;
  const QVector<QImage> &animFrames = useExternalInput ? localAnimFrames : snap.animFrames;
  const QVector<int> &animDelays = useExternalInput ? localAnimDelays : snap.animDelaysMs;
  const QVector<MattingStroke> *strokesPtr = useExternalInput ? nullptr : &snap.strokes;

  if (!largeExport && srcImage.isNull()) {
    return finish(false, localizeText(QStringLiteral("尚未加载图片")));
  }

  const QString outputPath = effectiveOpts.value("outputPath").toString();
  const QString format = effectiveOpts.value("format", "png").toString().toLower();
  const int quality = qBound(1, effectiveOpts.value("quality", 90).toInt(), 100);
  const QString scaleAlgo = effectiveOpts.value("scaleAlgo", "lanczos").toString();

  if (outputPath.isEmpty()) {
    return finish(false, localizeText(QStringLiteral("输出路径不能为空")));
  }

  const bool exportAnimated = effectiveOpts.value("exportAnimated", true).toBool();
  const int defaultFrameIdx = useExternalInput ? 0 : snap.animIndex;
  const int selectedFrame = animFrames.isEmpty()
                                ? 0
                                : qBound(0, effectiveOpts.value("selectedFrame", defaultFrameIdx).toInt(),
                                         static_cast<int>(animFrames.size()) - 1);
  const QImage &baseFrame = animFrames.isEmpty() ? srcImage : animFrames[selectedFrame];

  // Every encoder below writes into a temporary file next to the target and
  // only publishes it with an atomic rename. A failed/interrupted export can
  // therefore never truncate or half-overwrite an existing user file.
  auto makeTempOutput = [&](QString *errorMessage) -> image_export_detail::TempOutputFile {
    return image_export_detail::makeTempOutput(outputPath, format, errorMessage);
  };
  auto publishTemp = [&](image_export_detail::TempOutputFile &temp) -> QString {
    return image_export_detail::publishTemp(temp, outputPath, format);
  };

  auto applyExportExif = [&](const QString &encodedPath, const QString &backendName, QString *outError,
                             const QString &overrideSourcePath = QString(), bool pixelsAutoOriented = true) -> bool {
    return image_export_detail::applyExportExif(effectiveOpts, reqInput, snap.sourcePath, snap.sourceExifTiff,
                                                useExternalInput, format, encodedPath, backendName, overrideSourcePath,
                                                pixelsAutoOriented, outError);
  };

  if (largeExport) {
    const QString origInputPath = reqInput.isEmpty() ? snap.sourcePath : reqInput;
    if (origInputPath.isEmpty()) {
      return finish(false, localizeText(QStringLiteral("尚未加载图片")));
    }
    std::unique_ptr<QTemporaryFile> liveTemp;
    QString liveError;
    const QString inputPath = image_detail::resolveImageInputFile(origInputPath, liveTemp, nullptr, &liveError);
    if (inputPath.isEmpty()) {
      return finish(false, liveError.isEmpty() ? localizeText(QStringLiteral("无法解码该图片文件")) : liveError);
    }
    effectiveOpts[QStringLiteral("inputPath")] = inputPath;
    effectiveOpts[QStringLiteral("outputPath")] = outputPath;

    // ICO is the one format without an FFmpeg muxer. The bounded preview is
    // more than enough for 16..256 px icon layers.
    if (format == QLatin1String("ico")) {
      QImage base;
      if (inputPath == snap.sourcePath && !snap.sourceImage.isNull())
        base = snap.sourceImage;
      if (base.isNull()) {
        QString previewError;
        if (!decodeLargePreview(inputPath, base, &previewError))
          return finish(false, previewError);
      }
      if (base.width() > 640 || base.height() > 640)
        base = base.scaled(640, 640, Qt::KeepAspectRatio, Qt::SmoothTransformation);
      const double rawRot = effectiveOpts.value(QStringLiteral("rotateDeg"), 0.0).toDouble();
      const double nearestQuarter = qRound(rawRot / 90.0) * 90.0;
      const double snappedDeg =
          (!qFuzzyIsNull(rawRot) && std::abs(rawRot - nearestQuarter) < 1e-6) ? nearestQuarter : 0.0;
      const bool flipH = effectiveOpts.value(QStringLiteral("flipH"), false).toBool();
      const bool flipV = effectiveOpts.value(QStringLiteral("flipV"), false).toBool();
      if (!qFuzzyIsNull(snappedDeg) || flipH || flipV)
        base = applyTransform(base, snappedDeg, flipH, flipV, false, false, true, QStringLiteral("neighbor"));
      QList<int> sizes;
      for (const QVariant &v : effectiveOpts.value(QStringLiteral("icoSizes")).toList())
        sizes.append(v.toInt());
      QString tempError;
      image_export_detail::TempOutputFile outTemp = makeTempOutput(&tempError);
      if (!outTemp)
        return finish(false, tempError);
      QString icoError;
      if (!writeIcoFile(base, outTemp.path(), sizes, scaleAlgo, &icoError))
        return finish(false, icoError.isEmpty() ? localizeText(QStringLiteral("ICO 编码失败")) : icoError);
      const QString publishError = publishTemp(outTemp);
      return finish(publishError.isEmpty(),
                    publishError.isEmpty() ? localizeText(QStringLiteral("图片导出成功")) : publishError);
    }

    if (format == QLatin1String("heic")) {
      const QSize srcSize = probeImageDimensions(inputPath);
      const image_export_detail::ExportOutcome heicOut = image_export_detail::exportLargeHeicImage(
          effectiveOpts, inputPath, snap.sourcePath, snap.sourceExifTiff, srcSize, outputPath);
      return finish(heicOut.ok, heicOut.message);
    }

    QStringList args = buildLargeExportArgs(effectiveOpts);
    if (args.isEmpty())
      return finish(false, localizeText(QStringLiteral("当前格式不支持超大图片导出")));
    QString tempError;
    image_export_detail::TempOutputFile outTemp = makeTempOutput(&tempError);
    if (!outTemp)
      return finish(false, tempError);
    if (!args.isEmpty())
      args.last() = outTemp.path();

    QProcess proc;
    QString startError;
    if (!startProcess(proc, resolvedFFmpegPath(), args, &startError))
      return finish(false, startError);
    // Full-resolution decode + Lanczos scaling of a 100 MP+ source can take a
    // while on slower machines; 180 s is generous but still bounded.
    if (!proc.waitForFinished(180000))
      return finish(false, processFailureMessage(proc, QStringLiteral("FFmpeg"), true));
    if (proc.exitCode() != 0)
      return finish(false, processFailureMessage(proc, QStringLiteral("FFmpeg"), false));
    QString ffEncoderName = format;
    const qsizetype cvIdx = args.indexOf(QStringLiteral("-c:v"));
    if (cvIdx >= 0 && cvIdx + 1 < args.size() && !args.at(cvIdx + 1).isEmpty())
      ffEncoderName = args.at(cvIdx + 1);
    QString exifErr;
    if (!applyExportExif(outTemp.path(), ffEncoderName, &exifErr, inputPath, true))
      return finish(false, exifErr.isEmpty() ? localizeText(QStringLiteral("EXIF 写入失败")) : exifErr);
    const QString publishError = publishTemp(outTemp);
    return finish(publishError.isEmpty(),
                  publishError.isEmpty() ? localizeText(QStringLiteral("图片导出成功")) : publishError);
  }

  if (format == "ico") {
    QVariantMap icoOpts = effectiveOpts;
    icoOpts["scaleMode"] = QStringLiteral("exact");
    icoOpts["width"] = 0;
    icoOpts["height"] = 0;
    const QImage processed = processImage(baseFrame, icoOpts, false, strokesPtr);
    if (processed.isNull()) {
      return finish(false, localizeText(QStringLiteral("图像处理失败（内存不足或参数过大）")));
    }

    QList<int> sizes;
    const QVariantList rawSizes = effectiveOpts.value("icoSizes").toList();
    for (const QVariant &v : rawSizes) {
      const int s = v.toInt();
      if (s >= 16 && s <= 256 && !sizes.contains(s))
        sizes.append(s);
    }
    if (sizes.isEmpty())
      sizes = {16, 32, 48, 64, 128, 256};

    QString icoError;
    const bool ok = writeIcoFile(processed, outputPath, sizes, scaleAlgo, &icoError);
    return finish(ok, ok ? localizeText(QStringLiteral("已生成多尺寸 ICO · %1 种尺寸")).arg(sizes.size())
                         : (icoError.isEmpty() ? localizeText(QStringLiteral("ICO 写入失败")) : icoError));
  }

  // Reject absurd canvases before any full-resolution allocation happens.
  QString sizeError;
  if (!validateExportSize(baseFrame.size(), effectiveOpts, &sizeError)) {
    return finish(false, sizeError);
  }

  // Multi-frame animated GIF / WebP export (ONLY when input is animated AND user chose animated mode!)
  if (animFrames.size() > 1 && exportAnimated && (format == "gif" || format == "webp")) {
    QTemporaryDir tmpDir;
    if (!tmpDir.isValid()) {
      return finish(false, localizeText(QStringLiteral("无法创建临时目录")));
    }

    const bool gifReserveTrans = effectiveOpts.value("gifReserveTransparent", true).toBool();
    const QString fillMode = effectiveOpts.value("alphaFillMode", "color").toString();
    const QColor fillColor(effectiveOpts.value("alphaFillColor", "#ffffff").toString());

    const QString listPath = tmpDir.filePath(QStringLiteral("frames.txt"));
    QFile listFile(listPath);
    if (!listFile.open(QIODevice::WriteOnly | QIODevice::Text)) {
      return finish(false, localizeText(QStringLiteral("无法写入动图帧序列")));
    }
    QTextStream ts(&listFile);
    QString lastFramePath;
    double lastDurSec = 0.08;
    int writtenFrames = 0;
    for (int i = 0; i < animFrames.size(); ++i) {
      QImage processedFrame = processImage(animFrames[i], effectiveOpts, false, strokesPtr);
      if (processedFrame.isNull()) {
        return finish(false, localizeText(QStringLiteral("动图第 %1 帧处理失败（内存不足或参数过大）")).arg(i + 1));
      }
      if (format == "gif" && !gifReserveTrans) {
        processedFrame = applyAlphaReplacement(processedFrame, fillMode, fillColor);
      }
      const QString fp = tmpDir.filePath(QStringLiteral("f_%1.png").arg(i, 4, 10, QLatin1Char('0')));
      if (!processedFrame.save(fp, "PNG")) {
        return finish(false, localizeText(QStringLiteral("动图第 %1 帧写入临时文件失败")).arg(i + 1));
      }
      ++writtenFrames;
      lastFramePath = fp;
      QString escaped = fp;
      escaped.replace(QStringLiteral("'"), QStringLiteral("'\\''"));
      const double durSec = qMax(0.02, animDelays.value(i, 80) / 1000.0);
      lastDurSec = durSec;
      ts << "file '" << escaped << "'\n";
      ts << "duration " << QString::number(durSec, 'f', 3) << "\n";
    }
    if (writtenFrames == 0) {
      return finish(false, localizeText(QStringLiteral("没有可导出的动图帧")));
    }
    // GIF muxer determines each frame's delay from the next PTS (and honors
    // -final_delay for the last frame); duplicating the trailing file here
    // emits an extra 40 ms frame in GIF. WebP still needs the concat tail.
    if (format != "gif" && !lastFramePath.isEmpty()) {
      QString escaped = lastFramePath;
      escaped.replace(QStringLiteral("'"), QStringLiteral("'\\''"));
      ts << "file '" << escaped << "'\n";
    }
    listFile.close();

    const int loopCount = qMax(0, effectiveOpts.value("gifLoop", 0).toInt());
    QStringList args;
    args << QStringLiteral("-y") << QStringLiteral("-f") << QStringLiteral("concat") << QStringLiteral("-safe")
         << QStringLiteral("0") << QStringLiteral("-i") << listPath << QStringLiteral("-fflags")
         << QStringLiteral("+bitexact");
    if (format == "gif") {
      const int finalDelayCs = qBound(2, static_cast<int>(qRound(lastDurSec * 100.0)), 65535);
      args << QStringLiteral("-vf") << gifPaletteFilterGraph(effectiveOpts, true) << QStringLiteral("-loop")
           << QString::number(loopCount) << QStringLiteral("-final_delay") << QString::number(finalDelayCs);
    } else {
      const bool lossless = effectiveOpts.value("webpLossless", false).toBool();
      const int method = qBound(0, effectiveOpts.value("webpMethod", 4).toInt(), 6);
      args << QStringLiteral("-c:v") << QStringLiteral("libwebp_anim") << QStringLiteral("-lossless")
           << (lossless ? QStringLiteral("1") : QStringLiteral("0")) << QStringLiteral("-compression_level")
           << QString::number(method) << QStringLiteral("-quality") << QString::number(quality)
           << QStringLiteral("-loop") << QString::number(loopCount);
    }

    QString tempError;
    image_export_detail::TempOutputFile outTemp = makeTempOutput(&tempError);
    if (!outTemp)
      return finish(false, tempError);
    args << outTemp.path();

    QProcess proc;
    if (!startProcess(proc, resolvedFFmpegPath(), args, &tempError)) {
      return finish(false, tempError);
    }
    const bool finished = proc.waitForFinished(45000);
    if (!finished) {
      return finish(false, processFailureMessage(proc, QStringLiteral("FFmpeg"), true));
    }
    if (proc.exitCode() != 0) {
      return finish(false, processFailureMessage(proc, QStringLiteral("FFmpeg"), false));
    }
    QString exifErr;
    if (!applyExportExif(outTemp.path(), format == QLatin1String("webp") ? QStringLiteral("libwebp_anim")
                                                                         : QStringLiteral("gif"),
                         &exifErr))
      return finish(false, exifErr.isEmpty() ? localizeText(QStringLiteral("EXIF 写入失败")) : exifErr);
    const QString publishError = publishTemp(outTemp);
    if (!publishError.isEmpty())
      return finish(false, publishError);
    return finish(true, localizeText(QStringLiteral("动图导出成功 · %1 帧")).arg(writtenFrames));
  }

  // Static Single-Frame Export (uses exact selectedFrame when input is animated!)
  QImage processed = processImage(baseFrame, effectiveOpts, false, strokesPtr);
  if (processed.isNull()) {
    return finish(false, localizeText(QStringLiteral("图像处理失败（内存不足或参数过大）")));
  }

  const bool gifStaticNoAlpha = (format == "gif" && !effectiveOpts.value("gifReserveTransparent", true).toBool());
  const bool pngRgb24 = (format == "png" && effectiveOpts.value("pngColorMode", "auto").toString() == "rgb24");
  if (format == "jpg" || format == "jpeg" || format == "jfif" || format == "bmp" || format == "ppm" ||
      gifStaticNoAlpha || pngRgb24) {
    const QString fillMode = effectiveOpts.value("alphaFillMode", "color").toString();
    const QColor fillColor(effectiveOpts.value("alphaFillColor", "#ffffff").toString());
    processed = applyAlphaReplacement(processed, fillMode, fillColor);
    if (processed.isNull()) {
      return finish(false, localizeText(QStringLiteral("透明度合成失败（内存不足）")));
    }
  }

  if (format == "bmp" || format == "ppm") {
    QString tempError;
    image_export_detail::TempOutputFile outTemp = makeTempOutput(&tempError);
    if (!outTemp)
      return finish(false, tempError);
    {
      QImageWriter writer(outTemp.path(), format.toUpper().toLatin1().constData());
      if (!writer.write(processed)) {
        return finish(false, writer.errorString().isEmpty() ? localizeText(QStringLiteral("图片保存失败"))
                                                            : writer.errorString());
      }
    }
    const QString publishError = publishTemp(outTemp);
    return finish(publishError.isEmpty(),
                  publishError.isEmpty() ? localizeText(QStringLiteral("图片导出成功")) : publishError);
  }

  if (format == "png") {
    const QString pngColorMode = effectiveOpts.value("pngColorMode", "auto").toString();
    const int pngComp = qBound(0, effectiveOpts.value("pngCompression", 6).toInt(), 9);
    if (pngColorMode != "indexed8") {
      QString tempError;
      image_export_detail::TempOutputFile outTemp = makeTempOutput(&tempError);
      if (!outTemp)
        return finish(false, tempError);
      {
        QImageWriter writer(outTemp.path(), "PNG");
        // Qt's PNG handler maps quality 0..100 inversely to zlib level 9..0;
        // calling setCompression() is unsupported by QPngHandler and suppresses setQuality().
        const int pngQuality = (pngComp >= 9) ? 0 : qBound(0, 100 - pngComp * 11, 100);
        writer.setQuality(pngQuality);
        if (!writer.write(processed)) {
          return finish(false, writer.errorString().isEmpty() ? localizeText(QStringLiteral("PNG 编码失败"))
                                                              : writer.errorString());
        }
      }
      QString exifErr;
      if (!applyExportExif(outTemp.path(), QStringLiteral("Qt"), &exifErr))
        return finish(false, exifErr.isEmpty() ? localizeText(QStringLiteral("EXIF 写入失败")) : exifErr);
      const QString publishError = publishTemp(outTemp);
      return finish(publishError.isEmpty(),
                    publishError.isEmpty() ? localizeText(QStringLiteral("图片导出成功")) : publishError);
    }
    // indexed8 falls through to FFmpeg palette quantization below!
  }

  if (format == QLatin1String("heic")) {
    const image_export_detail::ExportOutcome heicOut = image_export_detail::exportHeicImage(
        processed, effectiveOpts, reqInput, snap.sourcePath, snap.sourceExifTiff, useExternalInput, outputPath);
    return finish(heicOut.ok, heicOut.message);
  }

  // Encode WebP / AVIF / JPG / GIF (static) / PNG (indexed8) / TIFF / TGA / JP2 / QOI / EXR / HDR via FFmpeg
  QTemporaryFile tmp(QDir::tempPath() + "/ffchan_img_exp_XXXXXX.png");
  if (!tmp.open()) {
    return finish(false, localizeText(QStringLiteral("无法创建临时文件")));
  }
  const QString tmpName = tmp.fileName();
  tmp.close();

  if (!processed.save(tmpName, "PNG")) {
    return finish(false, localizeText(QStringLiteral("临时图像写入失败")));
  }

  QStringList args;
  args << "-y" << "-i" << tmpName << "-fflags" << "+bitexact";
  if (effectiveOpts.value(QStringLiteral("stripMetadata"), false).toBool())
    args << "-map_metadata" << "-1";
  if (format == "gif") {
    args << "-vf" << gifPaletteFilterGraph(effectiveOpts, false) << "-frames:v" << "1";
  } else if (format == "png") {
    // 8-bit indexed palette PNG for ultra-compact file size
    const int pngComp = qBound(0, effectiveOpts.value("pngCompression", 6).toInt(), 9);
    args << "-vf"
         << "split[s0][s1];[s0]palettegen=max_colors=256:reserve_transparent=1[p];[s1][p]paletteuse=dither=floyd_"
            "steinberg"
         << "-compression_level" << QString::number(pngComp);
  } else if (format == "webp") {
    const bool lossless = effectiveOpts.value("webpLossless", false).toBool();
    const int method = qBound(0, effectiveOpts.value("webpMethod", 4).toInt(), 6);
    args << "-c:v" << "libwebp"
         << "-lossless" << (lossless ? "1" : "0") << "-compression_level" << QString::number(method) << "-quality"
         << QString::number(quality);
  } else if (format == "avif") {
    const int crf = qBound(0, 63 - (quality * 63) / 100, 63);
    const int speed = qBound(0, effectiveOpts.value("avifSpeed", 6).toInt(), 8);
    const int bitDepth = effectiveOpts.value("avifBitDepth", 8).toInt();
    args << "-c:v" << "libaom-av1" << "-still-picture" << "1"
         << "-crf" << QString::number(crf) << "-cpu-used" << QString::number(speed) << "-pix_fmt"
         << (bitDepth == 10 ? "yuv420p10le" : "yuv420p");
  } else if (format == "jpg" || format == "jpeg" || format == "jfif") {
    const QString sub = effectiveOpts.value("jpgSubsampling", "420").toString();
    const bool progressive = effectiveOpts.value("jpgProgressive", false).toBool();
    const QString jpegtranBin = progressive ? QStandardPaths::findExecutable(QStringLiteral("jpegtran")) : QString();
    if (progressive && (sub == "420" || jpegtranBin.isEmpty())) {
      QString tempError;
      image_export_detail::TempOutputFile outTemp = makeTempOutput(&tempError);
      if (!outTemp)
        return finish(false, tempError);
      {
        QImageWriter writer(outTemp.path(), "JPG");
        writer.setQuality(quality);
        writer.setProgressiveScanWrite(true);
        if (!writer.write(processed)) {
          return finish(false, writer.errorString().isEmpty() ? localizeText(QStringLiteral("JPG 编码失败"))
                                                              : writer.errorString());
        }
      }
      QString exifErr;
      if (!applyExportExif(outTemp.path(), QStringLiteral("Qt"), &exifErr))
        return finish(false, exifErr.isEmpty() ? localizeText(QStringLiteral("EXIF 写入失败")) : exifErr);
      const QString publishError = publishTemp(outTemp);
      return finish(publishError.isEmpty(),
                    publishError.isEmpty() ? localizeText(QStringLiteral("图片导出成功")) : publishError);
    }
    const int qscale = qBound(2, 31 - (quality * 29) / 100, 31);
    const QString pixFmt = (sub == "444")   ? QStringLiteral("yuvj444p")
                           : (sub == "422") ? QStringLiteral("yuvj422p")
                                            : QStringLiteral("yuvj420p");
    if (progressive && !jpegtranBin.isEmpty()) {
      QTemporaryFile tmpJpg(QDir::tempPath() + "/ffchan_jpg_prog_XXXXXX.jpg");
      if (tmpJpg.open()) {
        const QString tmpJpgName = tmpJpg.fileName();
        tmpJpg.close();
        QProcess encProc;
        QString procError;
        if (startProcess(encProc, resolvedFFmpegPath(),
                         QStringList() << "-y" << "-i" << tmpName << "-fflags" << "+bitexact" << "-c:v" << "mjpeg"
                                       << "-pix_fmt" << pixFmt << "-q:v" << QString::number(qscale) << tmpJpgName,
                         &procError)) {
          if (encProc.waitForFinished(25000) && encProc.exitCode() == 0) {
            QString tempError;
            image_export_detail::TempOutputFile outTemp = makeTempOutput(&tempError);
            if (!outTemp)
              return finish(false, tempError);
            QProcess jtProc;
            const QString jtCopyMode = effectiveOpts.value(QStringLiteral("stripMetadata"), false).toBool()
                                           ? QStringLiteral("none")
                                           : QStringLiteral("all");
            if (!startProcess(jtProc, jpegtranBin,
                              QStringList() << "-progressive" << "-copy" << jtCopyMode << "-outfile"
                                            << outTemp.path() << tmpJpgName,
                              &procError)) {
              return finish(false, procError);
            }
            const bool jtFinished = jtProc.waitForFinished(15000);
            if (!jtFinished || jtProc.exitCode() != 0) {
              return finish(false, processFailureMessage(jtProc, QStringLiteral("jpegtran"), !jtFinished));
            }
            QString exifErr;
            if (!applyExportExif(outTemp.path(), QStringLiteral("mjpeg+jpegtran"), &exifErr))
              return finish(false, exifErr.isEmpty() ? localizeText(QStringLiteral("EXIF 写入失败")) : exifErr);
            const QString publishError = publishTemp(outTemp);
            return finish(publishError.isEmpty(),
                          publishError.isEmpty() ? localizeText(QStringLiteral("图片导出成功")) : publishError);
          }
        }
      }
    }
    args << "-c:v" << "mjpeg" << "-pix_fmt" << pixFmt << "-q:v" << QString::number(qscale);
    if (format == "jfif")
      args << "-f" << "image2" << "-update" << "1";
  } else if (format == "jp2") {
    const bool lossless = effectiveOpts.value("jp2Lossless", false).toBool();
    args << "-c:v" << "jpeg2000";
    if (lossless)
      args << "-pred" << "1";
    else
      args << "-q:v" << QString::number(qBound(1, 31 - (quality * 29) / 100, 31));
  } else if (format == "tiff") {
    const QString comp = effectiveOpts.value("tiffCompression", "deflate").toString();
    args << "-c:v" << "tiff" << "-compression_algo" << comp;
  } else if (format == "tga") {
    const bool rle = effectiveOpts.value("tgaRle", true).toBool();
    args << "-c:v" << "targa" << "-rle" << (rle ? "1" : "0");
  } else if (format == "qoi") {
    args << "-c:v" << "qoi";
  } else if (format == "exr") {
    const QString comp = effectiveOpts.value("exrCompression", "zip1").toString();
    args << "-c:v" << "exr" << "-compression" << comp;
  } else if (format == "hdr") {
    args << "-c:v" << "hdr";
  }

  QString tempError;
  image_export_detail::TempOutputFile outTemp = makeTempOutput(&tempError);
  if (!outTemp)
    return finish(false, tempError);
  args << outTemp.path();

  QProcess proc;
  if (!startProcess(proc, resolvedFFmpegPath(), args, &tempError)) {
    return finish(false, tempError);
  }
  const bool finished = proc.waitForFinished(25000);
  if (!finished) {
    return finish(false, processFailureMessage(proc, QStringLiteral("FFmpeg"), true));
  }
  if (proc.exitCode() != 0) {
    return finish(false, processFailureMessage(proc, QStringLiteral("FFmpeg"), false));
  }
  QString ffEncoderName = format;
  const qsizetype cvIdx = args.indexOf(QStringLiteral("-c:v"));
  if (cvIdx >= 0 && cvIdx + 1 < args.size() && !args.at(cvIdx + 1).isEmpty()) {
    ffEncoderName = args.at(cvIdx + 1);
  }
  QString exifErr;
  if (!applyExportExif(outTemp.path(), ffEncoderName, &exifErr))
    return finish(false, exifErr.isEmpty() ? localizeText(QStringLiteral("EXIF 写入失败")) : exifErr);
  const QString publishError = publishTemp(outTemp);
  return finish(publishError.isEmpty(),
                publishError.isEmpty() ? localizeText(QStringLiteral("图片导出成功")) : publishError);
}

} // namespace FFChan
