#pragma once

#include <QByteArray>
#include <QString>
#include <memory>

class QTemporaryFile;

namespace FFChan {
namespace image_detail {

struct ImageContainerInfo {
  QString extFormat;          // Canonicalized filename suffix (e.g. jpg, png, webp, tiff, heic, livp)
  QString magicFormat;        // Canonical container detected from file header bytes (empty if unknown)
  QString innerFormat;        // For Live Photo archives (.livp/.pvt), canonical format of the still photo
  bool mismatch = false;      // True when magicFormat and extFormat are both known and differ
  bool losslessSupported = false; // True only when magic == ext and lossless EXIF/stream copy is supported
  bool isLivePhotoArchive = false;
  bool hasEmbeddedVideo = false;  // True for Live Photo containers (.livp/.pvt) or HEIC with moov track
};

// Normalize alias extensions (jpeg->jpg, tif->tiff, heif/hif->heic, ...).
QString canonicalImageExtension(const QString &ext);

// Sniff canonical image container from header bytes (no disk I/O).
QString sniffImageFormatFromBytes(const QByteArray &header, const QString &extHint = QString());

// Inspect a file on disk: reads only the header for normal files, or inspects
// archive entries for Live Photo packages (.livp/.pvt).
ImageContainerInfo probeImageContainer(const QString &filePath);

// Extract the still image bytes and inner canonical format from a Live Photo
// archive (.livp ZIP or .pvt bundle directory).
bool extractLivePhotoStillImage(const QString &livePhotoPath, QByteArray &outBytes, QString &outInnerFormat,
                                QString *outError = nullptr);

// Resolve an image path for decoders/probers that expect a plain image file.
// For regular images, returns `filePath` untouched. For Live Photo archives
// (.livp/.pvt), extracts the still photo into `outTemp` and returns its path.
QString resolveImageInputFile(const QString &filePath, std::unique_ptr<QTemporaryFile> &outTemp,
                              QString *outInnerFormat = nullptr, QString *outError = nullptr);

} // namespace image_detail
} // namespace FFChan
