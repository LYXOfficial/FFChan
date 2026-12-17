#pragma once

#include "services/image/ImageExifInternal.h"

#include <QByteArray>
#include <QVector>

namespace FFChan {
namespace image_detail {

struct IsoBox {
  QByteArray type;
  qsizetype start = 0;
  qsizetype headerSize = 0;
  qsizetype end = 0;
  bool sizeIs64 = false;
  qsizetype payloadStart() const { return start + headerSize; }
  qsizetype payloadSize() const { return end - payloadStart(); }
  qsizetype size() const { return end - start; }
};

struct IlocExtentRec {
  quint64 index = 0;
  quint64 offset = 0;
  quint64 length = 0;
};

struct IlocItemRec {
  quint32 itemId = 0;
  quint16 constructionMethod = 0;
  quint16 dataRefIdx = 0;
  quint64 baseOffset = 0;
  QVector<IlocExtentRec> extents;
};

bool readIsoU64BE(const QByteArray &b, qsizetype off, quint64 &out);
bool readIsoVarUintBE(const QByteArray &b, qsizetype &pos, qsizetype end, int sizeBytes, quint64 &out);
bool readIsoBox(const QByteArray &data, qsizetype pos, qsizetype limit, IsoBox &out);
bool isKnownIsoMetaChildBox(const QByteArray &type);
bool parseIsoIlocBox(const QByteArray &data, const IsoBox &ilocBox, quint8 &outVer, int &outOffsetSize,
                     int &outLengthSize, int &outBaseOffsetSize, int &outIndexSize, QVector<IlocItemRec> &outItems);

} // namespace image_detail
} // namespace FFChan
