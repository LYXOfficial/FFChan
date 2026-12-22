// Internal declarations shared by the ImageExif translation units.
//
// The public API lives in ImageExif.h; this header exposes the low-level TIFF
// helpers and container codecs that were split out of the single 3.6k-line
// implementation. Every function is defined exactly once in
// FFChan::image_detail; helpers used by only one translation unit stay in an
// anonymous namespace there.
#pragma once

#include "services/image/ImageExif.h"

#include <QByteArray>
#include <QMap>
#include <QSet>
#include <QString>
#include <QtGlobal>

namespace FFChan {
namespace image_detail {

// TIFF field types.
inline constexpr quint16 kTypeByte = 1;
inline constexpr quint16 kTypeAscii = 2;
inline constexpr quint16 kTypeShort = 3;
inline constexpr quint16 kTypeLong = 4;
inline constexpr quint16 kTypeRational = 5;
inline constexpr quint16 kTypeSByte = 6;
inline constexpr quint16 kTypeUndefined = 7;
inline constexpr quint16 kTypeSShort = 8;
inline constexpr quint16 kTypeSLong = 9;
inline constexpr quint16 kTypeSRational = 10;
inline constexpr quint16 kTypeFloat = 11;
inline constexpr quint16 kTypeDouble = 12;
inline constexpr quint16 kTypeIfd = 13;

// TIFF tag ids.
inline constexpr quint16 kTagNewSubfileType = 0x00FE;
inline constexpr quint16 kTagImageDescription = 0x010E;
inline constexpr quint16 kTagMake = 0x010F;
inline constexpr quint16 kTagModel = 0x0110;
inline constexpr quint16 kTagStripOffsets = 0x0111;
inline constexpr quint16 kTagOrientation = 0x0112;
inline constexpr quint16 kTagStripByteCounts = 0x0117;
inline constexpr quint16 kTagFreeOffsets = 0x0120;
inline constexpr quint16 kTagFreeByteCounts = 0x0121;
inline constexpr quint16 kTagSoftware = 0x0131;
inline constexpr quint16 kTagDateTime = 0x0132;
inline constexpr quint16 kTagArtist = 0x013B;
inline constexpr quint16 kTagTileOffsets = 0x0144;
inline constexpr quint16 kTagTileByteCounts = 0x0145;
inline constexpr quint16 kTagSubIfds = 0x014A;
inline constexpr quint16 kTagJpegInterchangeFormat = 0x0201;
inline constexpr quint16 kTagJpegInterchangeLen = 0x0202;
inline constexpr quint16 kTagXmp = 0x02BC;
inline constexpr quint16 kTagCopyright = 0x8298;
inline constexpr quint16 kTagExposureTime = 0x829A;
inline constexpr quint16 kTagFNumber = 0x829D;
inline constexpr quint16 kTagIptcNaa = 0x83BB;
inline constexpr quint16 kTagExifIfdPointer = 0x8769;
inline constexpr quint16 kTagIccProfile = 0x8773;
inline constexpr quint16 kTagGpsIfdPointer = 0x8825;
inline constexpr quint16 kTagIsoSpeedRatings = 0x8827;
inline constexpr quint16 kTagPhotographicSensitivity = 0x8830;
inline constexpr quint16 kTagRecommendedExposureIndex = 0x8832;
inline constexpr quint16 kTagDateTimeOriginal = 0x9003;
inline constexpr quint16 kTagDateTimeDigitized = 0x9004;
inline constexpr quint16 kTagFocalLength = 0x920A;
inline constexpr quint16 kTagMakerNote = 0x927C;
inline constexpr quint16 kTagUserComment = 0x9286;
inline constexpr quint16 kTagXpTitle = 0x9C9B;
inline constexpr quint16 kTagXpComment = 0x9C9C;
inline constexpr quint16 kTagXpAuthor = 0x9C9D;
inline constexpr quint16 kTagInteropIfdPointer = 0xA005;
inline constexpr quint16 kTagLensModel = 0xA434;

// GPS tag ids.
inline constexpr quint16 kGpsVersionId = 0x0000;
inline constexpr quint16 kGpsLatRef = 0x0001;
inline constexpr quint16 kGpsLat = 0x0002;
inline constexpr quint16 kGpsLonRef = 0x0003;
inline constexpr quint16 kGpsLon = 0x0004;
inline constexpr quint16 kGpsAltRef = 0x0005;
inline constexpr quint16 kGpsAlt = 0x0006;

inline constexpr int kJpegMaxExifTiffBytes = 65527; // 65535 - 2 (len) - 6 ("Exif\0\0")

// --- Low-level byte helpers ---
int typeUnitSize(quint16 type);
bool readU16(const QByteArray &b, qsizetype off, bool be, quint16 &out);
bool readU32(const QByteArray &b, qsizetype off, bool be, quint32 &out);
void appendU16LE(QByteArray &out, quint16 v);
void appendU32LE(QByteArray &out, quint32 v);
void writeU32At(QByteArray &out, qsizetype off, quint32 v, bool be);
void appendU32BE(QByteArray &out, quint32 v);
quint16 readU16LE(const QByteArray &b, qsizetype off = 0);
quint32 readU32LE(const QByteArray &b, qsizetype off = 0);

// --- ExifDocument / entry helpers ---
bool isImageLayoutTag(quint16 tag);
const ExifEntry *findEntry(const QVector<ExifEntry> &entries, quint16 tag);
void setOrReplaceEntry(QVector<ExifEntry> &entries, const ExifEntry &entry);
void removeEntry(QVector<ExifEntry> &entries, quint16 tag);
ExifEntry makeAsciiEntry(quint16 tag, const QString &value);
ExifEntry makeShortEntry(quint16 tag, quint16 value);
ExifEntry makeLongEntry(quint16 tag, quint32 value);
ExifEntry makeRationalEntry(quint16 tag, quint32 num, quint32 den);
ExifEntry makeUserCommentEntry(const QString &value);
QString decodeAscii(const QByteArray &data);
QString decodeUserComment(const QByteArray &data);
QString decodeXpUnicode(const QByteArray &data);
QString formatRationalDouble(quint32 num, quint32 den, bool preferFraction);
QString trimDecimal(double val, int precision);
double decodeGpsDms(const QByteArray &data);

// Parse one big-/little-endian TIFF IFD block into canonical Little-Endian entries.
bool parseIfdBlock(const QByteArray &tiff, quint32 offset, bool be, QSet<quint32> &visited,
                   QVector<ExifEntry> &outEntries, quint32 &outNextIfd,
                   QMap<quint16, quint32> *outValueOffsets = nullptr);

// --- Tag formatting ---
QString tagNameFor(const QString &ifd, quint16 tag);
QString formatEntryValue(const QString &ifd, const ExifEntry &e);
QString typeNameFor(quint16 type);
quint16 parseTypeName(const QString &name);
QString formatEditableValue(const QString &ifd, const ExifEntry &e, bool &outEditable);

// --- Raw tag parsing / building ---
bool parseFractionOrDouble(const QString &input, quint32 &outNum, quint32 &outDen);
bool parseTagIdFromText(const QString &ifd, const QString &text, quint16 &outTag);
bool buildRawExifEntry(quint16 tag, quint16 typeId, const QString &valueStr, ExifEntry &outEntry);

// --- Container helpers ---
bool looksLikeTiffHeader(const QByteArray &b, qsizetype off = 0);
QByteArray unwrapExifOffsetBlock(const QByteArray &raw);
bool isEncoderGeneratedComment(const QByteArray &com);
QByteArray zlibCompressBytes(const QByteArray &raw);
QByteArray zlibDecompressBytes(const QByteArray &compressed, qsizetype maxOutBytes = 8 * 1024 * 1024);
QByteArray extractIptcIimFromApp13(const QByteArray &app13);
QByteArray wrapIptcIimToApp13(const QByteArray &iimBytes, bool includePhotoshopHeader);
QByteArray decodePngRawIptcProfile(const QByteArray &textBody);
QByteArray encodePngRawIptcProfile(const QByteArray &bin);
QByteArray extractJpegExif(const QByteArray &data);
bool injectJpegExif(const QByteArray &src, const QByteArray &tiffBytes, const AuxiliaryMetadata &aux,
                    bool stripAllMetadata, QByteArray &out, QString *outError);
QByteArray extractPngExif(const QByteArray &data, ExifDocument *textFallbackDoc);
bool injectPngExif(const QByteArray &src, const QByteArray &tiffBytes, const AuxiliaryMetadata &aux,
                   bool stripAllMetadata, QByteArray &out, QString *outError);
QByteArray extractWebpExif(const QByteArray &data);
bool injectWebpExif(const QByteArray &src, const QByteArray &tiffBytes, const AuxiliaryMetadata &aux,
                    bool stripAllMetadata, QByteArray &out, QString *outError);
bool injectTiffExif(const QByteArray &src, const QByteArray &tiffBytes, const AuxiliaryMetadata &aux,
                    bool stripAllMetadata, QByteArray &out, QString *outError);
QByteArray extractIsobmffExif(const QByteArray &data);
bool extractIsobmffAuxiliary(const QByteArray &data, AuxiliaryMetadata &outAux);
bool injectIsobmffExif(const QByteArray &src, const QByteArray &tiffBytes, const AuxiliaryMetadata &aux,
                       bool stripAllMetadata, QByteArray &out, QString *outError);

} // namespace image_detail
} // namespace FFChan
