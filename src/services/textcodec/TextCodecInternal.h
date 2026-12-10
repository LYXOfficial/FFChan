// Internal helpers for the text-codec page (character representations, base-N
// encodings and digests). Only TextCodecService.cpp and the sibling
// textcodec/*.cpp files include this header; QML talks to TextCodecService.
#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>
#include <QVariant>
#include <QVector>

namespace FFChan::textcodec {

struct Options {
  bool uppercase = false;
  bool padding = true;
  bool wrap = false;
  int wrapWidth = 76;
  // Text -> text only: reinterpret the input's bytes using the source charset
  // and decode them with the target charset (mojibake repair).
  bool reinterpret = false;
  // Byte-list separators for the output side. Input decoding always accepts
  // whitespace/separators regardless of this flag.
  bool spaced = true;
};

struct DecodeOutcome {
  bool ok = false;
  QByteArray bytes;
  // Translation key suffix (textCodec.error.*); errorArg fills %1.
  QString errorCode;
  QVariant errorArg;
};

struct EncodeOutcome {
  bool ok = false;
  QString text;
  QString errorCode;
  QVariant errorArg;
};

struct DetectOutcome {
  QString formatId = QStringLiteral("text");
  double confidence = 0.0;
  QByteArray bytes;
  QStringList candidates;
};

struct TextDecodeOutcome {
  bool ok = false;
  QString text;
  QString errorCode;
  QVariant errorArg;
};

struct TextEncodeOutcome {
  bool ok = false;
  QString text;
  QString errorCode;
  QVariant errorArg;
};

// Byte-oriented representations (hex, escapes, Base, URL, QP, ...). Text
// formats (Unicode escapes, HTML, UTF-16 units, ...) use decodeTextFormat /
// encodeTextFormat instead.
DecodeOutcome decodeTextRepresentation(const QString &input, const QString &formatId, const Options &options);
EncodeOutcome encodeTextRepresentation(const QByteArray &bytes, const QString &formatId, const Options &options);
DetectOutcome detectTextRepresentation(const QString &input);

bool isTextBasedFormat(const QString &formatId);
TextDecodeOutcome decodeTextFormat(const QString &input, const QString &formatId);
TextEncodeOutcome encodeTextFormat(const QString &text, const QString &formatId);

namespace detail {
bool decodeEscapeText(const QString &input, QByteArray *out, QString *errorCode, QVariant *errorArg);
QString encodeEscapeText(const QByteArray &bytes);
QString encodeUnicodeEscapeText(const QString &text, bool braces);
bool decodeAscii85Text(const QString &input, QByteArray *out, QString *errorCode, QVariant *errorArg);
QString encodeAscii85Text(const QByteArray &bytes);
bool decodeZ85Text(const QString &input, QByteArray *out, QString *errorCode, QVariant *errorArg);
QString encodeZ85Text(const QByteArray &bytes, QString *errorCode, QVariant *errorArg);
bool decodeBase91Text(const QString &input, QByteArray *out, QString *errorCode, QVariant *errorArg);
QString encodeBase91Text(const QByteArray &bytes);
bool decodeQuotedPrintableText(const QString &input, QByteArray *out, QString *errorCode, QVariant *errorArg);
QString encodeQuotedPrintableText(const QByteArray &bytes);
bool decodeUrlFormText(const QString &input, QByteArray *out, QString *errorCode, QVariant *errorArg);
QString encodeUrlFormText(const QByteArray &bytes);
bool decodeUrlUnicodeToText(const QString &input, QString *text, QString *errorCode, QVariant *errorArg);
QString encodeUrlUnicodeFromText(const QString &text);
bool decodeUtf16UnitsToText(const QString &input, QString *text, QString *errorCode, QVariant *errorArg);
QString encodeUtf16UnitsFromText(const QString &text);
bool decodeUtf32UnitsToText(const QString &input, QString *text, QString *errorCode, QVariant *errorArg);
QString encodeUtf32UnitsFromText(const QString &text);
} // namespace detail

// Base-N codecs.
bool isBaseFormat(const QString &formatId);
// base36 / base58 / base62 use byte-by-byte big-integer arithmetic, so their
// input is capped much lower than the linear bit codecs.
bool isBigIntBaseFormat(const QString &formatId);
qint64 bigIntBaseInputLimit();
bool decodeBase(const QString &input, const QString &formatId, const Options &options, QByteArray *out,
                QString *errorCode, QVariant *errorArg);
bool encodeBase(const QByteArray &bytes, const QString &formatId, const Options &options, QString *out,
                QString *errorCode, QVariant *errorArg);

// Digests. Plain hashes are one-way (computation only); HMAC rows are emitted
// only when |key| is not empty.
struct HashRow {
  QString id;
  QString hex;
  QString base64;
  int bits = 0;
  bool keyed = false;
};
QVector<HashRow> computeHashes(const QByteArray &bytes, const QString &key);

// Human-readable hex dump used for binary file previews / raw-byte results.
QString hexDump(const QByteArray &bytes, int maxBytes = 4096);

} // namespace FFChan::textcodec
