// Internal declarations shared by the ImageService export translation units.
//
// The public API lives in services/ImageService.h. ImageExport.cpp keeps
// applyAlphaReplacement / exportImage / exportImageWithSnapshot and the main
// encode pipeline; ImageExportSupport.cpp holds the cohesive export helpers
// that were extracted to keep both translation units under the length budget.
// Every declaration is defined exactly once (image_export_detail namespace).
#pragma once

#include "services/image/ImageExif.h"

#include <QByteArray>
#include <QFile>
#include <QImage>
#include <QString>
#include <QVariantMap>

#include <utility>

namespace FFChan {
namespace image_export_detail {

struct ExportOutcome {
  bool ok = false;
  QString message;
};

struct PreparedExportMetadata {
  bool clearMode = false;
  QByteArray tiffBytes;
  image_detail::AuxiliaryMetadata aux;
};

// Lossless image stream copy branch: bypasses decoding and pixel re-encoding,
// copying the original encoded bitstream or rewriting its EXIF container.
// `snapSourcePath` / `snapSourceExifTiff` come from ImageService::ExportSnapshot.
ExportOutcome exportLosslessCopy(const QVariantMap &opts, const QString &reqInput, const QString &snapSourcePath,
                                 const QByteArray &snapSourceExifTiff);

// Resolve EXIF and auxiliary metadata (ICC/XMP/IPTC/COM) for an exported
// image according to `exifMode`, `stripMetadata`, and `exifFields`.
PreparedExportMetadata prepareExportMetadata(const QVariantMap &opts, const QString &reqInput,
                                             const QString &snapSourcePath, const QByteArray &snapSourceExifTiff,
                                             bool useExternalInput, const QString &format, const QString &backendName,
                                             const QString &overrideSourcePath, bool pixelsAutoOriented);

// Apply/strip EXIF and auxiliary metadata on an already-encoded export file.
bool applyExportExif(const QVariantMap &opts, const QString &reqInput, const QString &snapSourcePath,
                     const QByteArray &snapSourceExifTiff, bool useExternalInput, const QString &format,
                     const QString &encodedPath, const QString &backendName, const QString &overrideSourcePath,
                     bool pixelsAutoOriented, QString *outError);

// Encode and wrap a processed image (normal path) or >144 MP source (FFmpeg
// streaming path) into an ISO/IEC 23008-12 HEIC still-image container.
ExportOutcome exportHeicImage(const QImage &processed, const QVariantMap &opts, const QString &reqInput,
                              const QString &snapSourcePath, const QByteArray &snapSourceExifTiff,
                              bool useExternalInput, const QString &outputPath);
ExportOutcome exportLargeHeicImage(const QVariantMap &opts, const QString &inputPath, const QString &snapSourcePath,
                                   const QByteArray &snapSourceExifTiff, const QSize &sourceSize,
                                   const QString &outputPath);

// RAII guard for a detached temporary output path.
// On Windows, QTemporaryFile::close() retains an open OS handle without
// FILE_SHARE_DELETE until the QTemporaryFile object is destroyed, which makes
// QFile::rename() fail with ERROR_SHARING_VIOLATION. makeTempOutput() creates
// the unique file via a scoped QTemporaryFile, detaches and destroys it so the
// handle is closed immediately, and hands the path to TempOutputFile for
// automatic cleanup on any failure path.
class TempOutputFile {
public:
  TempOutputFile() = default;
  explicit TempOutputFile(QString path) : m_path(std::move(path)) {}
  TempOutputFile(const TempOutputFile &) = delete;
  TempOutputFile &operator=(const TempOutputFile &) = delete;
  TempOutputFile(TempOutputFile &&other) noexcept : m_path(std::exchange(other.m_path, QString())) {}
  TempOutputFile &operator=(TempOutputFile &&other) noexcept {
    if (this != &other) {
      removeIfPresent();
      m_path = std::exchange(other.m_path, QString());
    }
    return *this;
  }
  ~TempOutputFile() { removeIfPresent(); }

  bool isValid() const { return !m_path.isEmpty(); }
  explicit operator bool() const { return isValid(); }
  const QString &path() const { return m_path; }
  void release() { m_path.clear(); }

private:
  void removeIfPresent() {
    if (!m_path.isEmpty()) {
      QFile::remove(m_path);
      m_path.clear();
    }
  }
  QString m_path;
};

// Temporary output file placed next to the target (same filesystem, atomic
// rename by publishTemp) and atomic publish with a localized error message.
TempOutputFile makeTempOutput(const QString &outputPath, const QString &format, QString *errorMessage);
QString publishTemp(TempOutputFile &temp, const QString &outputPath, const QString &format);

} // namespace image_export_detail
} // namespace FFChan
