#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>
#include <QVariant>

namespace FFChan::textcodec {

// Character-set (charset) layer. The text-codec page works on raw bytes for the
// byte-oriented formats; this layer is the only place that maps those bytes to
// Unicode text, so adding a charset does not touch the Base/hex/escape codecs.
struct CharsetDecodeResult {
  bool ok = false;
  QString text;
  QString charset; // resolved id, e.g. "utf-8", "gb18030"
  QString errorCode;
  QVariant errorArg;
  bool lossy = false;
};

struct CharsetEncodeResult {
  bool ok = false;
  QByteArray bytes;
  QString errorCode;
  QVariant errorArg;
  bool lossy = false;
};

struct CharsetLoadResult {
  bool ok = false;
  bool tooLarge = false;
  QString text;
  QString charset;
  QString errorCode;
  QVariant errorArg;
  bool lossy = false;
};

// Ids: auto, raw, utf-8, utf-8-bom, utf-16, utf-16-be-bom, utf-16le, utf-16be,
// utf-32, utf-32-be-bom, utf-32le, utf-32be, gb18030, gbk, gb2312, big5,
// shift_jis, euc-kr, ascii, windows-1252, iso-8859-1.
// "auto" only makes sense when decoding; encoding with it falls back to UTF-8.
QStringList availableCharsets();
bool isKnownCharset(const QString &charsetId);

CharsetDecodeResult decodeBytesWithCharset(const QByteArray &bytes, const QString &charsetId);
CharsetLoadResult decodeFileBytesWithCharset(const QByteArray &bytes, const QString &charsetId, qsizetype maxChars);
CharsetEncodeResult encodeTextWithCharset(const QString &text, const QString &charsetId,
                                          bool replaceUnsupported = false);

} // namespace FFChan::textcodec
