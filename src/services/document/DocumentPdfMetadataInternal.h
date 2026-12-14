// Internal declarations shared by the PDF metadata translation units.
//
// The public API lives in DocumentPdfMetadata.h. The former single
// DocumentPdfMetadata.cpp is split into three cohesive translation units:
//   DocumentPdfMetadata.cpp      metadata reading + public readPdfMetadata
//   DocumentPdfMetadataParse.cpp raw PDF object/dictionary/trailer parsing
//   DocumentPdfMetadataWrite.cpp incremental update + synced XMP + atomic write
// Only the linkage changed (anonymous namespace ->
// FFChan::document::pdf_metadata_detail); every declaration is defined exactly
// once.
#pragma once

#include <QByteArray>
#include <QMap>
#include <QString>
#include <QtGlobal>

namespace FFChan {
namespace document {
namespace pdf_metadata_detail {

// Last trailer / cross-reference stream summary used by both reader and writer.
struct TrailerInfo {
  bool valid = false;
  bool isXrefStream = false;
  bool encrypted = false;
  qint64 prevXrefOffset = -1;
  int size = 0;
  int rootObj = -1;
  int rootGen = 0;
  int infoObj = -1;
  int infoGen = 0;
  QByteArray idRaw; // raw `[<...> <...>]` slice if present
};

bool isPdfDelimiter(char c);
void skipPdfWsAndComments(const QByteArray &data, qsizetype &pos, qsizetype limit);

// Find matching `>>` for a `<<` starting at `dictStart`, returning the index
// right AFTER `>>` (or -1 if malformed).
qsizetype findDictEnd(const QByteArray &data, qsizetype dictStart, qsizetype limit);

// Parse string entries from a PDF dictionary `<< ... >>`.
QMap<QString, QString> parseInfoDictionary(const QByteArray &data, qsizetype dictStart, qsizetype dictEnd);

// Locate the LAST indirect object definition `objNum genNum obj` in `data`.
// Returns offset right after "obj" keyword, or -1 if not found.
qsizetype findLastIndirectObjectBody(const QByteArray &data, int objNum, int genNum);

TrailerInfo parseLastTrailer(const QByteArray &data);
int findCatalogMetadataObject(const QByteArray &data, const TrailerInfo &trailer, int &outGen);

// Combined /Info dictionary + Qt PDF metadata + XMP fallback read.
QMap<QString, QString> readPdfInfoMapInternal(const QString &filePath, const QByteArray &data,
                                              const TrailerInfo &trailer, bool &outEncrypted);

QString formatPdfDateForDisplay(const QString &raw);

} // namespace pdf_metadata_detail
} // namespace document
} // namespace FFChan
