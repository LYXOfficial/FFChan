// Internal declarations shared by the ImageService export translation units.
//
// The public API lives in services/ImageService.h. ImageExport.cpp keeps
// applyAlphaReplacement / exportImage / exportImageWithSnapshot and the main
// encode pipeline; ImageExportSupport.cpp holds the cohesive export helpers
// that were extracted to keep both translation units under the length budget.
// Every declaration is defined exactly once (image_export_detail namespace).
#pragma once

#include <QByteArray>
#include <QString>
#include <QVariantMap>
#include <QTemporaryFile>

#include <memory>

namespace FFChan {
namespace image_export_detail {

struct ExportOutcome {
  bool ok = false;
  QString message;
};

// Lossless image stream copy branch: bypasses decoding and pixel re-encoding,
// copying the original encoded bitstream or rewriting its EXIF container.
// `snapSourcePath` / `snapSourceExifTiff` come from ImageService::ExportSnapshot.
ExportOutcome exportLosslessCopy(const QVariantMap &opts, const QString &reqInput, const QString &snapSourcePath,
                                 const QByteArray &snapSourceExifTiff);

// Apply/strip EXIF and auxiliary metadata on an already-encoded export file.
bool applyExportExif(const QVariantMap &opts, const QString &reqInput, const QString &snapSourcePath,
                     const QByteArray &snapSourceExifTiff, bool useExternalInput, const QString &format,
                     const QString &encodedPath, const QString &backendName, const QString &overrideSourcePath,
                     bool pixelsAutoOriented, QString *outError);

// Temporary output file placed next to the target (same filesystem, atomic
// rename by publishTemp) and atomic publish with a localized error message.
std::unique_ptr<QTemporaryFile> makeTempOutput(const QString &outputPath, const QString &format,
                                               QString *errorMessage);
QString publishTemp(const QString &tempPath, const QString &outputPath, const QString &format);

} // namespace image_export_detail
} // namespace FFChan
