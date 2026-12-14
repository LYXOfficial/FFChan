#pragma once

#include <QString>
#include <QVariantMap>

namespace FFChan {
namespace document {

// Read PDF document metadata (/Info dictionary, Qt PDFium metadata when built,
// and XMP fallback). Returns a QVariantMap for QML:
//   valid, encrypted, canEditMetadata, hasMetadata, tagCount, fields, allTags.
QVariantMap readPdfMetadata(const QString &filePath);

// Losslessly apply PDF metadata edits or clear all metadata (/Info + synced XMP
// /Metadata object) via ISO 32000-1 incremental update (classic xref table or
// PDF 1.5+ cross-reference stream). Never auto-stamps Producer or Creator.
// `mode`: "preserve" | "edit" | "clear".
bool applyPdfMetadataToFile(const QString &sourcePath, const QString &targetPath, const QString &mode,
                            const QVariantMap &fields, QString *outError = nullptr);

} // namespace document
} // namespace FFChan
