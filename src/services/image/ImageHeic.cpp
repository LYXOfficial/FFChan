#include "core/Localization.h"
#include "services/image/ImageExportInternal.h"
#include "services/image/ImageHeicMux.h"
#include "services/image/ImageInternal.h"

#include <QDir>
#include <QFile>
#include <QImageWriter>
#include <QPainter>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QtMath>

#include <cmath>

namespace FFChan {
namespace image_export_detail {

using namespace image_detail;

namespace {

struct HeicEncodeParams {
  int quality = 88;
  int crf = 6;
  int bitDepth = 8;
  QString preset = QStringLiteral("medium");
};

HeicEncodeParams parseHeicParams(const QVariantMap &opts) {
  HeicEncodeParams p;
  p.quality = qBound(1, opts.value(QStringLiteral("quality"), 88).toInt(), 100);
  p.crf = qBound(0, (100 - p.quality) / 2, 51);
  p.bitDepth = opts.value(QStringLiteral("heicBitDepth"), 8).toInt() == 10 ? 10 : 8;
  const QString rawPreset =
      opts.value(QStringLiteral("heicPreset"), QStringLiteral("medium")).toString().trimmed().toLower();
  static const QStringList kPresets = {QStringLiteral("ultrafast"), QStringLiteral("superfast"),
                                       QStringLiteral("veryfast"),  QStringLiteral("faster"),
                                       QStringLiteral("fast"),      QStringLiteral("medium"),
                                       QStringLiteral("slow"),      QStringLiteral("slower"),
                                       QStringLiteral("veryslow")};
  p.preset = kPresets.contains(rawPreset) ? rawPreset : QStringLiteral("medium");
  return p;
}

QString pixFmtForBitDepth(int bitDepth) {
  return bitDepth == 10 ? QStringLiteral("yuv420p10le") : QStringLiteral("yuv420p");
}

QStringList buildHevcColorArgs(const QString &inputPath, const QStringList &preFilters, const HeicEncodeParams &params,
                               const QString &outMp4Path) {
  QStringList filters = preFilters;
  filters << QStringLiteral("scale=out_color_matrix=bt601:out_range=full,format=%1")
                 .arg(pixFmtForBitDepth(params.bitDepth));
  return {QStringLiteral("-y"),
          QStringLiteral("-i"),
          inputPath,
          QStringLiteral("-frames:v"),
          QStringLiteral("1"),
          QStringLiteral("-vf"),
          filters.join(QLatin1Char(',')),
          QStringLiteral("-c:v"),
          QStringLiteral("libx265"),
          QStringLiteral("-preset"),
          params.preset,
          QStringLiteral("-crf"),
          QString::number(params.crf),
          QStringLiteral("-tag:v"),
          QStringLiteral("hvc1"),
          QStringLiteral("-color_range"),
          QStringLiteral("pc"),
          QStringLiteral("-color_primaries"),
          QStringLiteral("bt709"),
          QStringLiteral("-color_trc"),
          QStringLiteral("iec61966-2-1"),
          QStringLiteral("-colorspace"),
          QStringLiteral("smpte170m"),
          QStringLiteral("-x265-params"),
          QStringLiteral("log-level=error:colorprim=bt709:transfer=iec61966-2-1:colormatrix=smpte170m:range=full"),
          outMp4Path};
}

QStringList buildHevcAlphaArgs(const QString &inputPath, const QStringList &preFilters, const HeicEncodeParams &params,
                               const QString &outMp4Path) {
  QStringList filters = preFilters;
  filters << QStringLiteral("alphaextract,scale=out_range=full,format=%1").arg(pixFmtForBitDepth(params.bitDepth));
  return {QStringLiteral("-y"),
          QStringLiteral("-i"),
          inputPath,
          QStringLiteral("-frames:v"),
          QStringLiteral("1"),
          QStringLiteral("-vf"),
          filters.join(QLatin1Char(',')),
          QStringLiteral("-c:v"),
          QStringLiteral("libx265"),
          QStringLiteral("-preset"),
          params.preset,
          QStringLiteral("-crf"),
          QString::number(qMin(params.crf, 12)),
          QStringLiteral("-tag:v"),
          QStringLiteral("hvc1"),
          QStringLiteral("-x265-params"),
          QStringLiteral("log-level=error:range=full"),
          outMp4Path};
}

QImage padImageToEven(const QImage &src) {
  const int w = src.width();
  const int h = src.height();
  const int cw = (w + 1) & ~1;
  const int ch = (h + 1) & ~1;
  if (cw == w && ch == h)
    return src;
  QImage out(cw, ch, src.format());
  QPainter p(&out);
  p.setCompositionMode(QPainter::CompositionMode_Source);
  p.drawImage(0, 0, src);
  if (cw > w)
    p.drawImage(QRect(w, 0, 1, h), src, QRect(w - 1, 0, 1, h));
  if (ch > h)
    p.drawImage(QRect(0, h, w, 1), src, QRect(0, h - 1, w, 1));
  if (cw > w && ch > h)
    p.drawImage(QRect(w, h, 1, 1), src, QRect(w - 1, h - 1, 1, 1));
  p.end();
  return out;
}

bool isMissingLibx265Error(const QString &stderrText) {
  return stderrText.contains(QStringLiteral("Unknown encoder 'libx265'"), Qt::CaseInsensitive) ||
         stderrText.contains(QStringLiteral("Encoder libx265"), Qt::CaseInsensitive) ||
         (stderrText.contains(QStringLiteral("libx265"), Qt::CaseInsensitive) &&
          stderrText.contains(QStringLiteral("not found"), Qt::CaseInsensitive));
}

bool encodeHevcMp4(const QStringList &args, int timeoutMs, QByteArray &outHvcC, QByteArray &outSample,
                   bool &outMissingEncoder, QString &outError) {
  outMissingEncoder = false;
  QProcess proc;
  QString startErr;
  if (!startProcess(proc, resolvedFFmpegPath(), args, &startErr)) {
    outError = startErr;
    return false;
  }
  if (!proc.waitForFinished(timeoutMs)) {
    outError = processFailureMessage(proc, QStringLiteral("FFmpeg"), true);
    return false;
  }
  if (proc.exitCode() != 0) {
    const QString stderrText = QString::fromUtf8(proc.readAllStandardError());
    outMissingEncoder = isMissingLibx265Error(stderrText);
    outError = stderrText.trimmed().isEmpty()
                   ? localizeText(QStringLiteral("FFmpeg 执行失败（退出码 %1）")).arg(proc.exitCode())
                   : stderrText.trimmed().right(240);
    return false;
  }
  QFile mp4File(args.last());
  if (!mp4File.open(QIODevice::ReadOnly)) {
    outError = localizeText(QStringLiteral("无法读取 HEVC 编码临时文件"));
    return false;
  }
  const QByteArray mp4Bytes = mp4File.readAll();
  mp4File.close();
  if (!extractMp4HevcData(mp4Bytes, outHvcC, outSample)) {
    outError = localizeText(QStringLiteral("无法解析 HEVC 码流容器"));
    return false;
  }
  return true;
}

bool probeLargeSourceHasAlpha(const QString &inputPath) {
  QProcess proc;
  const QStringList args{QStringLiteral("-v"),
                         QStringLiteral("error"),
                         QStringLiteral("-select_streams"),
                         QStringLiteral("v:0"),
                         QStringLiteral("-show_entries"),
                         QStringLiteral("stream=pix_fmt"),
                         QStringLiteral("-of"),
                         QStringLiteral("default=noprint_wrappers=1:nokey=1"),
                         inputPath};
  if (!startProcess(proc, resolvedFFprobePath(), args, nullptr))
    return false;
  if (!proc.waitForFinished(8000) || proc.exitCode() != 0)
    return false;
  const QString fmt = QString::fromUtf8(proc.readAllStandardOutput()).trimmed().toLower();
  return fmt.contains(QStringLiteral("rgba")) || fmt.contains(QStringLiteral("bgra")) ||
         fmt.contains(QStringLiteral("argb")) || fmt.contains(QStringLiteral("abgr")) ||
         fmt.contains(QStringLiteral("yuva")) || fmt.contains(QStringLiteral("gbrap")) ||
         fmt.startsWith(QStringLiteral("ya"));
}

ExportOutcome fallbackEncodeHeic(const QImage &processed, const QString &pngPath, int quality,
                                 const QString &outputPath) {
  QString tempErr;
  std::unique_ptr<QTemporaryFile> outTemp = makeTempOutput(outputPath, QStringLiteral("heic"), &tempErr);
  if (!outTemp)
    return {false, tempErr};

  const QString heifEncBin = QStandardPaths::findExecutable(QStringLiteral("heif-enc"));
  if (!heifEncBin.isEmpty() && !pngPath.isEmpty()) {
    QProcess proc;
    QString startErr;
    const QStringList args{QStringLiteral("-q"), QString::number(quality), pngPath, QStringLiteral("-o"),
                           outTemp->fileName()};
    if (startProcess(proc, heifEncBin, args, &startErr) && proc.waitForFinished(45000) && proc.exitCode() == 0) {
      const QString publishErr = publishTemp(outTemp->fileName(), outputPath, QStringLiteral("heic"));
      return {publishErr.isEmpty(),
              publishErr.isEmpty() ? localizeText(QStringLiteral("图片导出成功")) : publishErr};
    }
  }

  if (!processed.isNull()) {
    const QList<QByteArray> writers = QImageWriter::supportedImageFormats();
    for (const char *fmtName : {"HEIC", "HEIF"}) {
      if (writers.contains(QByteArray(fmtName).toLower()) || writers.contains(fmtName)) {
        QImageWriter writer(outTemp->fileName(), fmtName);
        writer.setQuality(quality);
        if (writer.write(processed)) {
          const QString publishErr = publishTemp(outTemp->fileName(), outputPath, QStringLiteral("heic"));
          return {publishErr.isEmpty(),
                  publishErr.isEmpty() ? localizeText(QStringLiteral("图片导出成功")) : publishErr};
        }
      }
    }
  }

  return {false, localizeText(QStringLiteral("当前 FFmpeg 未包含 libx265 编码器，无法导出 HEIC"))};
}

ExportOutcome finalizeHeicExport(HeicMuxInput &mux, const QVariantMap &opts, const QString &reqInput,
                                 const QString &snapSourcePath, const QByteArray &snapSourceExifTiff,
                                 bool useExternalInput, const QString &overrideSourcePath, const QString &outputPath) {
  const PreparedExportMetadata meta =
      prepareExportMetadata(opts, reqInput, snapSourcePath, snapSourceExifTiff, useExternalInput,
                            QStringLiteral("heic"), QStringLiteral("libx265"), overrideSourcePath, true);
  if (!meta.clearMode) {
    mux.exifTiff = meta.tiffBytes;
    mux.iccProfile = meta.aux.iccProfile;
    mux.xmpPacket = meta.aux.xmpPacket;
  }

  const QByteArray heicBytes = buildHeicBytes(mux);
  if (heicBytes.isEmpty())
    return {false, localizeText(QStringLiteral("HEIC 容器封装失败"))};

  QString tempErr;
  std::unique_ptr<QTemporaryFile> outTemp = makeTempOutput(outputPath, QStringLiteral("heic"), &tempErr);
  if (!outTemp)
    return {false, tempErr};

  QFile outFile(outTemp->fileName());
  if (!outFile.open(QIODevice::WriteOnly | QIODevice::Truncate))
    return {false, localizeText(QStringLiteral("无法写入 HEIC 临时文件"))};
  const qint64 written = outFile.write(heicBytes);
  const bool flushed = outFile.flush();
  outFile.close();
  if (written != heicBytes.size() || !flushed)
    return {false, localizeText(QStringLiteral("写入 HEIC 临时文件失败（磁盘空间可能不足）"))};

  const QString publishErr = publishTemp(outTemp->fileName(), outputPath, QStringLiteral("heic"));
  return {publishErr.isEmpty(),
          publishErr.isEmpty() ? localizeText(QStringLiteral("图片导出成功")) : publishErr};
}

} // namespace

ExportOutcome exportHeicImage(const QImage &processed, const QVariantMap &opts, const QString &reqInput,
                              const QString &snapSourcePath, const QByteArray &snapSourceExifTiff,
                              bool useExternalInput, const QString &outputPath) {
  if (processed.isNull())
    return {false, localizeText(QStringLiteral("图像处理失败（内存不足或参数过大）"))};

  QTemporaryDir tmpDir;
  if (!tmpDir.isValid())
    return {false, localizeText(QStringLiteral("无法创建临时目录"))};

  const HeicEncodeParams params = parseHeicParams(opts);
  const QImage padded = padImageToEven(processed);
  const QString srcPngPath = tmpDir.filePath(QStringLiteral("src.png"));
  if (!padded.save(srcPngPath, "PNG"))
    return {false, localizeText(QStringLiteral("临时图像写入失败"))};

  HeicMuxInput mux;
  mux.origW = processed.width();
  mux.origH = processed.height();
  mux.codedW = padded.width();
  mux.codedH = padded.height();
  mux.bitDepth = params.bitDepth;

  bool missingLibx265 = false;
  QString err;
  const QStringList colorArgs =
      buildHevcColorArgs(srcPngPath, {}, params, tmpDir.filePath(QStringLiteral("color.mp4")));
  if (!encodeHevcMp4(colorArgs, 45000, mux.colorHvcC, mux.colorSample, missingLibx265, err)) {
    if (missingLibx265) {
      const QString rawPngPath =
          (padded.size() == processed.size()) ? srcPngPath : tmpDir.filePath(QStringLiteral("raw.png"));
      if (rawPngPath != srcPngPath)
        processed.save(rawPngPath, "PNG");
      return fallbackEncodeHeic(processed, rawPngPath, params.quality, outputPath);
    }
    return {false, err};
  }

  if (imageHasTransparentPixels(processed)) {
    bool alphaMissing = false;
    QString alphaErr;
    const QStringList alphaArgs =
        buildHevcAlphaArgs(srcPngPath, {}, params, tmpDir.filePath(QStringLiteral("alpha.mp4")));
    if (!encodeHevcMp4(alphaArgs, 45000, mux.alphaHvcC, mux.alphaSample, alphaMissing, alphaErr))
      return {false, alphaErr};
    mux.hasAlpha = true;
  }

  return finalizeHeicExport(mux, opts, reqInput, snapSourcePath, snapSourceExifTiff, useExternalInput, QString(),
                            outputPath);
}

ExportOutcome exportLargeHeicImage(const QVariantMap &opts, const QString &inputPath, const QString &snapSourcePath,
                                   const QByteArray &snapSourceExifTiff, const QSize &sourceSize,
                                   const QString &outputPath) {
  if (!sourceSize.isValid() || sourceSize.width() <= 0 || sourceSize.height() <= 0)
    return {false, localizeText(QStringLiteral("无法读取图片尺寸"))};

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
  const int origW = targetSize.width();
  const int origH = targetSize.height();
  const int codedW = (origW + 1) & ~1;
  const int codedH = (origH + 1) & ~1;

  QStringList baseFilters;
  if (flipH)
    baseFilters << QStringLiteral("hflip");
  if (flipV)
    baseFilters << QStringLiteral("vflip");
  if (quarterTurns == 1)
    baseFilters << QStringLiteral("transpose=1");
  else if (quarterTurns == 2)
    baseFilters << QStringLiteral("hflip,vflip");
  else if (quarterTurns == 3)
    baseFilters << QStringLiteral("transpose=2");
  const QString scaleAlgo = opts.value(QStringLiteral("scaleAlgo"), QStringLiteral("lanczos")).toString();
  if (origW != orientedSize.width() || origH != orientedSize.height()) {
    baseFilters << QStringLiteral("scale=%1:%2:flags=%3").arg(origW).arg(origH).arg(ffmpegScaleFlags(scaleAlgo));
  }
  if (codedW != origW || codedH != origH) {
    baseFilters << QStringLiteral("pad=%1:%2:0:0:color=black").arg(codedW).arg(codedH);
  }

  QTemporaryDir tmpDir;
  if (!tmpDir.isValid())
    return {false, localizeText(QStringLiteral("无法创建临时目录"))};

  const HeicEncodeParams params = parseHeicParams(opts);
  HeicMuxInput mux;
  mux.origW = origW;
  mux.origH = origH;
  mux.codedW = codedW;
  mux.codedH = codedH;
  mux.bitDepth = params.bitDepth;

  bool missingLibx265 = false;
  QString err;
  const QStringList colorArgs =
      buildHevcColorArgs(inputPath, baseFilters, params, tmpDir.filePath(QStringLiteral("large_color.mp4")));
  if (!encodeHevcMp4(colorArgs, 180000, mux.colorHvcC, mux.colorSample, missingLibx265, err)) {
    if (missingLibx265)
      return {false, localizeText(QStringLiteral("当前 FFmpeg 未包含 libx265 编码器，无法导出 HEIC"))};
    return {false, err};
  }

  if (probeLargeSourceHasAlpha(inputPath)) {
    bool alphaMissing = false;
    QString alphaErr;
    const QStringList alphaArgs =
        buildHevcAlphaArgs(inputPath, baseFilters, params, tmpDir.filePath(QStringLiteral("large_alpha.mp4")));
    if (!encodeHevcMp4(alphaArgs, 180000, mux.alphaHvcC, mux.alphaSample, alphaMissing, alphaErr))
      return {false, alphaErr};
    mux.hasAlpha = true;
  }

  return finalizeHeicExport(mux, opts, inputPath, snapSourcePath, snapSourceExifTiff, false, inputPath, outputPath);
}

} // namespace image_export_detail
} // namespace FFChan
