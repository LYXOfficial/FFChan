#pragma once

#include <QByteArray>
#include <QString>
#include <QVariantList>
#include <QVariantMap>
#include <QVector>
#include <QtGlobal>

namespace FFChan {
namespace image_detail {

// Single canonical Little-Endian TIFF IFD entry.
// All multi-byte values in `data` are normalized to Little-Endian on parse.
struct ExifEntry {
  quint16 tag = 0;
  quint16 type = 0;
  quint32 count = 0;
  QByteArray data;
};

struct ExifDocument {
  QVector<ExifEntry> ifd0;
  QVector<ExifEntry> exifIfd;
  QVector<ExifEntry> gpsIfd;
  QVector<ExifEntry> interopIfd;
  QVector<ExifEntry> ifd1;
  QByteArray thumbnailBytes;
  bool sourceBigEndian = false;
  quint32 makerNoteOffset = 0;

  bool isEmpty() const {
    return ifd0.isEmpty() && exifIfd.isEmpty() && gpsIfd.isEmpty() && interopIfd.isEmpty() && ifd1.isEmpty();
  }
  void clear() {
    ifd0.clear();
    exifIfd.clear();
    gpsIfd.clear();
    interopIfd.clear();
    ifd1.clear();
    thumbnailBytes.clear();
    sourceBigEndian = false;
    makerNoteOffset = 0;
  }
};

struct AuxiliaryMetadata {
  QByteArray iccProfile;      // Raw ICC color profile bytes
  QByteArray xmpPacket;       // UTF-8 XMP XML packet
  QByteArray iptcApp13;       // JPEG APP13 Photoshop/IPTC payload
  QByteArray tiffIptc;        // Raw TIFF tag 33723 (IPTC-NAA) payload
  QList<QByteArray> comments; // Non-encoder JPEG COM payloads

  bool isEmpty() const {
    return iccProfile.isEmpty() && xmpPacket.isEmpty() && iptcApp13.isEmpty() && tiffIptc.isEmpty() &&
           comments.isEmpty();
  }
};

// Parse raw TIFF bytes (starting with "II*\0" or "MM\0*") into ExifDocument.
// When `stripImageLayoutTags` is true, TIFF pixel-layout tags (StripOffsets,
// ImageWidth, etc.) are filtered out of IFD0 so metadata can safely move across
// formats.
bool parseTiffExif(const QByteArray &tiffBytes, ExifDocument &outDoc, bool stripImageLayoutTags = true);

// Serialize ExifDocument into canonical Little-Endian TIFF bytes.
// If `maxBytes > 0` (e.g. 65527 for JPEG APP1), drops IFD1 thumbnail and then
// MakerNote if needed to fit within the limit.
QByteArray serializeTiffExif(const ExifDocument &doc, int maxBytes = 0);

// Extract raw TIFF EXIF payload (or populate ExifDocument directly via PNG
// text / FFprobe fallback) from an image file on disk.
// `outTiffBytes` receives raw TIFF bytes when the container embeds a TIFF/EXIF
// block; `outDoc` receives the parsed tags (including FFprobe/PNG-text tags).
bool readExifFromImageFile(const QString &filePath, QByteArray &outTiffBytes, ExifDocument &outDoc,
                           bool allowFfprobeFallback = true);

// Read EXIF Orientation (1..8) directly from raw container headers without
// invoking FFprobe. Returns 0 when absent or unreadable.
int readExifOrientationFromFile(const QString &filePath);

// Extract non-EXIF auxiliary metadata (ICC profile, XMP, IPTC, non-Lavc COM)
// from a source image file so re-encode preserve/edit exports can carry them.
bool extractAuxiliaryMetadataFromFile(const QString &filePath, AuxiliaryMetadata &outAux);

// Build QVariantMap consumed by QML (`hasExif`, `canWriteLossless`,
// `containerFormat`, `tagCount`, `fields`, `allTags`).
QVariantMap exifDocumentToVariantMap(const ExifDocument &doc, const QString &filePath = QString());

// Apply user-edited fields (`make`, `model`, `lensModel`, `dateTimeOriginal`,
// `dateTimeDigitized`, `dateTime`, `exposureTime`, `fNumber`, `iso`,
// `focalLength`, `artist`, `copyright`, `description`, `userComment`,
// `software`, `orientation`, `gpsLatitude`, `gpsLongitude`, `gpsAltitude`)
// onto `doc`. Empty strings remove the corresponding tag; unparseable numeric/
// GPS strings preserve the existing tag.
void applyExifFieldEdits(ExifDocument &doc, const QVariantMap &fields);

// True if a rawEdits map entry targets IFD0 Software (0x0131 / 0131 / 305 / Software).
bool isSoftwareRawEditEntry(const QVariantMap &rawEditItem);

// Force Orientation = 1 when exporting already auto-oriented pixels.
void normalizeExifOrientationForExport(ExifDocument &doc);

// True for containers we can inject/strip EXIF losslessly without re-encoding.
bool canLosslesslyWriteExifFormat(const QString &ext);

// Losslessly write or clear EXIF inside an existing encoded image file (or a
// copy of `sourcePath` written to `targetPath` atomically).
// Supports: jpg, jpeg, jfif, png, webp, tif, tiff, heic, heif, hif.
bool writeExifLosslessToFile(const QString &sourcePath, const QString &targetPath, const QByteArray &tiffBytes,
                             bool clearMetadata, QString *outError = nullptr);

// Inject or strip EXIF directly in `fileBytes` for the given container suffix.
bool injectExifIntoBytes(const QByteArray &fileBytes, const QString &ext, const QByteArray &tiffBytes,
                         bool clearMetadata, QByteArray &outBytes, QString *outError = nullptr);

// Inject or strip EXIF plus optional auxiliary metadata (ICC/XMP/IPTC/COM) in
// `fileBytes` for the given container suffix.
bool injectMetadataIntoBytes(const QByteArray &fileBytes, const QString &ext, const QByteArray &tiffBytes,
                             const AuxiliaryMetadata &aux, bool clearMetadata, QByteArray &outBytes,
                             QString *outError = nullptr);

} // namespace image_detail
} // namespace FFChan
