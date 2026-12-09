// Internal declarations shared by the ImageService translation units.
//
// The public API lives in services/ImageService.h; this header only exposes the
// stateless helpers that were split out of the single 3.4k-line implementation.
// Every declaration is defined exactly once (image_detail namespace); only the
// linkage changed (anonymous namespace -> FFChan::image_detail).
#pragma once

#include <QImage>
#include <QImageIOHandler>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <QVector>
#include <Qt>

class QProcess;

namespace FFChan {

struct MattingStroke;

namespace image_detail {

// Refuse absurd export canvases before any full-resolution allocation happens.
// The limit mirrors the documented "<= 100 MP per still image" guidance while
// still allowing extreme aspect ratios such as 100000x1.
inline constexpr qint64 kMaxExportPixels = 100000000;

qint64 maxSourcePixels();
qint64 maxEditablePixels();
qint64 animFrameBudgetBytes();
void ensureProcessImageAllocationLimit();
bool imageHasTransparentPixels(const QImage &image);
bool isAllowedImageExt(const QString &ext);
QString resolvedFFmpegPath();
QString resolvedFFprobePath();
bool startProcess(QProcess &proc, const QString &program, const QStringList &args, QString *errorMessage);
QString processFailureMessage(QProcess &proc, const QString &toolLabel, bool timedOut);
QString tempOutputSuffix(const QString &format);
bool commitTempOutput(const QString &tempPath, const QString &targetPath);
QString formatLabel(const QString &format);
QString formatPixelLabel(qint64 pixels);
QString ffmpegScaleFlags(const QString &algo);
QImage flippedImage(const QImage &image, Qt::Orientations orientations);
QImage applyImageTransformation(const QImage &src, QImageIOHandler::Transformations transformation);
QString gifPaletteFilterGraph(const QVariantMap &opts, bool animated);
QSize estimateExportSize(const QSize &sourceSize, const QVariantMap &opts);
bool validateExportSize(const QSize &sourceSize, const QVariantMap &opts, QString *errorMessage);
double colorDistanceRgb(QRgb a, QRgb b);
void applyBrushStrokes(const QImage &img, const QVector<quint8> &origAlpha, QVector<quint8> &mask,
                       const QVector<MattingStroke> &strokes, double thresh);

} // namespace image_detail
} // namespace FFChan
