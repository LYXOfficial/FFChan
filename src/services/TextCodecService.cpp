#include "services/TextCodecService.h"
#ifndef FFCHAN_MOBILE
#include "core/Sysfetch.h"
#endif
#include "services/textcodec/TextCodecCharset.h"
#include "services/textcodec/TextCodecHelpers.h"
#include "services/textcodec/TextCodecInternal.h"

#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QSaveFile>
#include <QVariantList>

#include <cstring>
#include <utility>

namespace FFChan {
namespace {

using namespace textcodec;

constexpr qint64 kMaxFileBytes = 32 * 1024 * 1024;
constexpr qsizetype kMaxTextFileChars = 1024 * 1024;
constexpr qsizetype kMaxInputChars = 4 * 1024 * 1024;
constexpr qsizetype kMaxPreviewChars = 64 * 1024;

Options parseOptions(const QVariantMap &map) {
  Options options;
  options.uppercase = map.value(QStringLiteral("uppercase")).toBool();
  options.padding = map.value(QStringLiteral("padding"), true).toBool();
  options.wrap = map.value(QStringLiteral("wrap")).toBool();
  options.spaced = map.value(QStringLiteral("spaced"), true).toBool();
  options.wrapWidth = qBound(16, map.value(QStringLiteral("wrapWidth"), 76).toInt(), 200);
  return options;
}

bool isTextTarget(const QString &formatId) {
  return formatId == QLatin1String("text") || isTextBasedFormat(formatId);
}

// C escapes, URL encoding and quoted-printable let plain characters through,
// and the decoders turn a non-ASCII one into UTF-8 bytes. When the bridge reads
// those bytes with an explicit ASCII-compatible charset, re-spell such
// characters as escaped bytes in that charset first, so "你" next to "\xC4\xE3"
// stays the same character under "read as GBK".
QString spellLiteralsInCharset(const QString &input, const QString &formatId, const QString &charset, bool *lossyOut) {
  QString prefix;
  if (formatId == QLatin1String("escape"))
    prefix = QStringLiteral("\\x");
  else if (formatId == QLatin1String("url") || formatId == QLatin1String("urlform"))
    prefix = QStringLiteral("%");
  else if (formatId == QLatin1String("qp"))
    prefix = QStringLiteral("=");
  const QString id = charset.toLower();
  if (prefix.isEmpty() || id == QLatin1String("auto") || id.startsWith(QLatin1String("utf-")))
    return input;
  QString out;
  out.reserve(input.size());
  for (qsizetype i = 0; i < input.size();) {
    if (input.at(i).unicode() < 0x80) {
      out += input.at(i++);
      continue;
    }
    qsizetype end = i;
    while (end < input.size() && input.at(end).unicode() >= 0x80)
      ++end;
    const QString run = input.mid(i, end - i);
    const CharsetEncodeResult encoded = encodeTextWithCharset(run, charset, true);
    if (!encoded.ok) {
      out += run;
    } else {
      if (encoded.lossy && lossyOut)
        *lossyOut = true;
      for (const char byte : encoded.bytes)
        out += prefix + QStringLiteral("%1").arg(static_cast<uchar>(byte), 2, 16, QLatin1Char('0')).toUpper();
    }
    i = end;
  }
  return out;
}

QString optionString(const QVariantMap &map, const char *key, const QString &fallback) {
  const QString value = map.value(QLatin1String(key), fallback).toString().trimmed();
  return value.isEmpty() ? fallback : value;
}

QVariantMap failure(const QString &code, const QVariant &arg = QVariant()) {
  QVariantMap result;
  result.insert(QStringLiteral("ok"), false);
  result.insert(QStringLiteral("errorCode"), code);
  result.insert(QStringLiteral("errorArg"), arg);
  return result;
}

bool encodeForOutput(const QString &text, const QString &charset, QByteArray *bytes, QString *warningCode,
                     QString *errorCode, QVariant *errorArg) {
  const CharsetEncodeResult encoded = encodeTextWithCharset(text, charset, true);
  if (!encoded.ok) {
    *errorCode = encoded.errorCode.isEmpty() ? QStringLiteral("charsetEncodeFailed") : encoded.errorCode;
    *errorArg = encoded.errorArg;
    return false;
  }
  *bytes = encoded.bytes;
  if (encoded.lossy)
    *warningCode = QStringLiteral("charsetEncodeLossy");
  return true;
}

bool decodeForText(const QByteArray &bytes, const QString &charset, QString *text, QString *resolvedCharset,
                   QString *warningCode, QString *errorCode, QVariant *errorArg) {
  const CharsetDecodeResult decoded = decodeBytesWithCharset(bytes, charset);
  if (!decoded.ok) {
    *errorCode = decoded.errorCode.isEmpty() ? QStringLiteral("charsetDecodeFailed") : decoded.errorCode;
    *errorArg = decoded.errorArg;
    return false;
  }
  *text = decoded.text;
  *resolvedCharset = decoded.charset;
  if (decoded.lossy)
    *warningCode = QStringLiteral("charsetDecodeLossy");
  return true;
}

} // namespace

TextCodecService::TextCodecService(QObject *parent) : QObject(parent) {}

bool TextCodecService::decodeInput(const QString &input, const QString &sourceFormat, const QVariantMap &options,
                                   bool applyReadCharsetToLiterals, InputData *data, QString *warningCode,
                                   QString *errorCode, QVariant *errorArg) const {
  auto fail = [&](const QString &code, const QVariant &arg = QVariant()) {
    *errorCode = code;
    *errorArg = arg;
    return false;
  };
  if (sourceFormat == QLatin1String("raw")) {
    if (!m_hasLoadedFile)
      return fail(QStringLiteral("rawSourceUnavailable"));
    data->bytes = m_loadedBytes;
    return true;
  }
  if (input.size() > kMaxInputChars)
    return fail(QStringLiteral("inputTooLarge"), static_cast<qlonglong>(kMaxInputChars / (1024 * 1024)));
  if (sourceFormat == QLatin1String("text")) {
    data->isText = true;
    data->text = input;
    return true;
  }
  if (isTextBasedFormat(sourceFormat)) {
    const TextDecodeOutcome decoded = decodeTextFormat(input, sourceFormat);
    if (!decoded.ok)
      return fail(decoded.errorCode.isEmpty() ? QStringLiteral("unsupportedFormat") : decoded.errorCode,
                  decoded.errorArg);
    data->isText = true;
    data->text = decoded.text;
    return true;
  }
  if (isBaseFormat(sourceFormat)) {
    QString code;
    QVariant arg;
    if (!decodeBase(input, sourceFormat, parseOptions(options), &data->bytes, &code, &arg))
      return fail(code.isEmpty() ? QStringLiteral("unsupportedFormat") : code, arg);
    return true;
  }
  const QString readCharset = applyReadCharsetToLiterals
                                  ? optionString(options, "readCharset", QStringLiteral("auto"))
                                  : QStringLiteral("utf-8");
  bool literalLossy = false;
  const QString spelled = spellLiteralsInCharset(input, sourceFormat, readCharset, &literalLossy);
  if (literalLossy && warningCode)
    *warningCode = QStringLiteral("charsetEncodeLossy");
  const DecodeOutcome decoded = decodeTextRepresentation(spelled, sourceFormat, parseOptions(options));
  if (!decoded.ok)
    return fail(decoded.errorCode.isEmpty() ? QStringLiteral("unsupportedFormat") : decoded.errorCode,
                decoded.errorArg);
  data->bytes = decoded.bytes;
  return true;
}

namespace {

bool isWrapCapableFormat(const QString &formatId) {
  static const QStringList formats = {
      QStringLiteral("hex"),       QStringLiteral("hex0x"),      QStringLiteral("hexraw"),
      QStringLiteral("dec"),       QStringLiteral("oct"),        QStringLiteral("bin"),
      QStringLiteral("base16"),    QStringLiteral("base32"),     QStringLiteral("base32hex"),
      QStringLiteral("base32crockford"), QStringLiteral("base36"), QStringLiteral("base45"),
      QStringLiteral("base58btc"), QStringLiteral("base58xrp"), QStringLiteral("base58flickr"),
      QStringLiteral("base62"),    QStringLiteral("base64"),     QStringLiteral("base64url"),
      QStringLiteral("base85"),    QStringLiteral("z85"),        QStringLiteral("base91"),
      QStringLiteral("unicode"),  QStringLiteral("utf16"),      QStringLiteral("utf32"),
  };
  return formats.contains(formatId);
}

} // namespace

QVariantMap TextCodecService::convert(const QString &input, const QString &sourceFormat, const QString &targetFormat,
                                      const QVariantMap &options) {
  const Options parsed = parseOptions(options);
  const QString readCharset = optionString(options, "readCharset", QStringLiteral("auto"));
  const QString writeCharset = optionString(options, "writeCharset", QStringLiteral("utf-8"));
  const QString saveCharset = optionString(options, "saveCharset", QStringLiteral("utf-8"));
  const bool viaBytes = options.value(QStringLiteral("viaBytes")).toBool();
  const bool rawTarget = targetFormat == QLatin1String("raw");
  const bool wantText = !rawTarget && isTextTarget(targetFormat);
  const bool sourceIsText = sourceFormat != QLatin1String("raw") && isTextTarget(sourceFormat);
  const bool applyReadCharset = !sourceIsText && (wantText || viaBytes);

  InputData in;
  QString code;
  QVariant arg;
  QString warningCode;
  if (!decodeInput(input, sourceFormat, options, applyReadCharset, &in, &warningCode, &code, &arg))
    return failure(code.isEmpty() ? QStringLiteral("unsupportedFormat") : code, arg);

  // Walk the bridge. Text in hand is written to bytes first, bytes in hand are
  // read to text first; same-kind conversions only cross when asked to.
  const int steps = in.isText == wantText ? (viaBytes ? 2 : 0) : 1;
  bool holdingText = in.isText;
  QString text = in.text;
  QByteArray bytes = in.bytes;
  QString resolvedRead;
  for (int step = 0; step < steps; ++step) {
    QString stepWarning;
    if (holdingText) {
      if (!encodeForOutput(text, writeCharset, &bytes, &stepWarning, &code, &arg))
        return failure(code, arg);
    } else {
      if (!decodeForText(bytes, readCharset, &text, &resolvedRead, &stepWarning, &code, &arg))
        return failure(code, arg);
    }
    holdingText = !holdingText;
    if (!stepWarning.isEmpty())
      warningCode = stepWarning;
  }

  QVariantMap result;
  result.insert(QStringLiteral("ok"), true);
  result.insert(QStringLiteral("inputKind"), in.isText ? QStringLiteral("text") : QStringLiteral("bytes"));
  result.insert(QStringLiteral("inputBytes"), static_cast<qlonglong>(in.isText ? 0 : in.bytes.size()));
  result.insert(QStringLiteral("readCharset"), resolvedRead);
  if (!warningCode.isEmpty())
    result.insert(QStringLiteral("warningCode"), warningCode);

  if (rawTarget) {
    result.insert(QStringLiteral("binary"), true);
    result.insert(QStringLiteral("output"), QString());
    result.insert(QStringLiteral("preview"), hexDump(bytes, 8192));
    result.insert(QStringLiteral("truncated"), bytes.size() > 8192);
    result.insert(QStringLiteral("outputChars"), 0);
    result.insert(QStringLiteral("outputBytes"), static_cast<qlonglong>(bytes.size()));
    result.insert(QStringLiteral("saveBytes"), static_cast<qlonglong>(bytes.size()));
    m_lastOutputText.clear();
    m_lastSaveBytes = std::move(bytes);
    m_lastTargetFormat = targetFormat;
    m_hasResult = true;
    return result;
  }

  QString output;
  if (targetFormat == QLatin1String("text")) {
    output = std::move(text);
  } else if (isTextBasedFormat(targetFormat)) {
    const TextEncodeOutcome encoded = encodeTextFormat(text, targetFormat);
    if (!encoded.ok)
      return failure(encoded.errorCode.isEmpty() ? QStringLiteral("unsupportedFormat") : encoded.errorCode,
                     encoded.errorArg);
    output = encoded.text;
  } else if (isBaseFormat(targetFormat)) {
    QString encodeCode;
    QVariant encodeArg;
    if (!encodeBase(bytes, targetFormat, parsed, &output, &encodeCode, &encodeArg))
      return failure(encodeCode.isEmpty() ? QStringLiteral("unsupportedFormat") : encodeCode, encodeArg);
  } else {
    const EncodeOutcome encoded = encodeTextRepresentation(bytes, targetFormat, parsed);
    if (!encoded.ok)
      return failure(encoded.errorCode.isEmpty() ? QStringLiteral("unsupportedFormat") : encoded.errorCode,
                     encoded.errorArg);
    output = encoded.text;
  }

  if (parsed.wrap && isWrapCapableFormat(targetFormat))
    output = detail::wrapTextLines(output, parsed.wrapWidth,
                                   targetFormat != QLatin1String("base45"));

  m_lastOutputText = output;
  m_lastSaveBytes = output.toUtf8();
  m_lastTargetFormat = targetFormat;
  m_hasResult = true;

  const bool truncated = output.size() > kMaxPreviewChars;
  result.insert(QStringLiteral("binary"), false);
  result.insert(QStringLiteral("output"), truncated ? output.left(kMaxPreviewChars) : output);
  result.insert(QStringLiteral("truncated"), truncated);
  result.insert(QStringLiteral("outputChars"), static_cast<qlonglong>(output.size()));
  result.insert(QStringLiteral("outputBytes"), static_cast<qlonglong>(wantText ? 0 : bytes.size()));
  result.insert(QStringLiteral("saveBytes"), estimateSaveBytes(saveCharset));
  return result;
}

QVariantMap TextCodecService::hashes(const QString &input, const QString &sourceFormat, const QVariantMap &options,
                                     const QString &key) {
  // Digests work on bytes: text input crosses the bridge's write step.
  const QString writeCharset = optionString(options, "writeCharset", QStringLiteral("utf-8"));
  InputData in;
  QString code;
  QVariant arg;
  QString warningCode;
  if (!decodeInput(input, sourceFormat, options, false, &in, &warningCode, &code, &arg))
    return failure(code.isEmpty() ? QStringLiteral("unsupportedFormat") : code, arg);

  QByteArray bytes;
  QString charset;
  if (in.isText) {
    charset = writeCharset;
    QString stepWarning;
    if (!encodeForOutput(in.text, charset, &bytes, &stepWarning, &code, &arg))
      return failure(code, arg);
    if (!stepWarning.isEmpty())
      warningCode = stepWarning;
  } else {
    bytes = in.bytes;
  }

  QVariantList rows;
  for (const HashRow &row : computeHashes(bytes, key)) {
    QVariantMap entry;
    entry.insert(QStringLiteral("id"), row.id);
    entry.insert(QStringLiteral("hex"), row.hex);
    entry.insert(QStringLiteral("base64"), row.base64);
    entry.insert(QStringLiteral("bits"), row.bits);
    entry.insert(QStringLiteral("keyed"), row.keyed);
    rows.append(entry);
  }
  QVariantMap result;
  result.insert(QStringLiteral("ok"), true);
  result.insert(QStringLiteral("rows"), rows);
  result.insert(QStringLiteral("inputBytes"), static_cast<qlonglong>(bytes.size()));
  result.insert(QStringLiteral("charset"), charset);
  result.insert(QStringLiteral("keyed"), !key.isEmpty());
  if (!warningCode.isEmpty())
    result.insert(QStringLiteral("warningCode"), warningCode);
  return result;
}

QVariantMap TextCodecService::loadFile(const QString &path, const QString &charset) {
  const QFileInfo info(path);
  if (!info.exists() || !info.isFile())
    return failure(QStringLiteral("fileReadFailed"), info.fileName());
  if (info.size() > kMaxFileBytes) {
    QVariantMap result = failure(QStringLiteral("fileTooBig"));
    result.insert(QStringLiteral("errorArg"), static_cast<qlonglong>(kMaxFileBytes / (1024 * 1024)));
    return result;
  }
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly)) {
    QVariantMap result = failure(QStringLiteral("fileReadFailed"));
    result.insert(QStringLiteral("errorArg"), file.errorString());
    return result;
  }
  const QByteArray bytes = file.readAll();
  file.close();

  const CharsetLoadResult decoded = decodeFileBytesWithCharset(bytes, charset, kMaxTextFileChars);
  const bool autoDetect = charset.trimmed().isEmpty() || charset.trimmed() == QLatin1String("auto");

  QVariantMap result;
  result.insert(QStringLiteral("ok"), true);
  result.insert(QStringLiteral("path"), path);
  result.insert(QStringLiteral("fileName"), info.fileName());
  result.insert(QStringLiteral("size"), static_cast<qlonglong>(bytes.size()));

  if (!decoded.ok) {
    if (!autoDetect)
      return failure(decoded.errorCode.isEmpty() ? QStringLiteral("charsetDecodeFailed") : decoded.errorCode,
                     charset);
    m_loadedPath = path;
    m_loadedBytes = bytes;
    m_hasLoadedFile = true;
    result.insert(QStringLiteral("kind"), QStringLiteral("raw"));
    result.insert(QStringLiteral("hexPreview"), hexDump(bytes, 8192));
    result.insert(QStringLiteral("charset"), QString());
    return result;
  }
  if (decoded.tooLarge) {
    m_loadedPath = path;
    m_loadedBytes = bytes;
    m_hasLoadedFile = true;
    result.insert(QStringLiteral("kind"), QStringLiteral("raw"));
    result.insert(QStringLiteral("hexPreview"), hexDump(bytes, 8192));
    result.insert(QStringLiteral("charset"), decoded.charset);
    result.insert(QStringLiteral("warningCode"), QStringLiteral("textFileTooLarge"));
    return result;
  }

  m_loadedPath = path;
  m_loadedBytes = bytes;
  m_hasLoadedFile = true;
  result.insert(QStringLiteral("kind"), QStringLiteral("text"));
  result.insert(QStringLiteral("text"), decoded.text);
  result.insert(QStringLiteral("hexPreview"), hexDump(bytes, 8192));
  result.insert(QStringLiteral("charset"), decoded.charset);
  result.insert(QStringLiteral("encoding"), decoded.charset);
  if (decoded.lossy)
    result.insert(QStringLiteral("warningCode"), QStringLiteral("charsetDecodeLossy"));
  return result;
}

QVariantMap TextCodecService::saveResult(const QString &path, const QString &charset) {
  if (!m_hasResult)
    return failure(QStringLiteral("noResult"));
  // Raw outputs write the bytes themselves; textual outputs are encoded with
  // the caller-chosen save charset, replacing unrepresentable characters with '?'.
  QByteArray payload = m_lastSaveBytes;
  bool lossy = false;
  if (m_lastTargetFormat != QLatin1String("raw")) {
    const CharsetEncodeResult encoded = encodeTextWithCharset(m_lastOutputText, charset, true);
    if (!encoded.ok)
      return failure(encoded.errorCode.isEmpty() ? QStringLiteral("charsetEncodeFailed") : encoded.errorCode,
                     encoded.errorArg);
    payload = encoded.bytes;
    lossy = encoded.lossy;
  }
  QSaveFile file(path);
  if (!file.open(QIODevice::WriteOnly)) {
    QVariantMap result = failure(QStringLiteral("fileWriteFailed"));
    result.insert(QStringLiteral("errorArg"), file.errorString());
    return result;
  }
  if (file.write(payload) != payload.size() || !file.commit()) {
    QVariantMap result = failure(QStringLiteral("fileWriteFailed"));
    result.insert(QStringLiteral("errorArg"), file.errorString());
    return result;
  }
  QVariantMap result;
  result.insert(QStringLiteral("ok"), true);
  result.insert(QStringLiteral("path"), path);
  result.insert(QStringLiteral("bytes"), static_cast<qlonglong>(payload.size()));
  result.insert(QStringLiteral("lossy"), lossy);
  return result;
}

qlonglong TextCodecService::estimateSaveBytes(const QString &charset) const {
  if (!m_hasResult)
    return 0;
  if (m_lastTargetFormat == QLatin1String("raw"))
    return static_cast<qlonglong>(m_lastSaveBytes.size());
  const QString id = charset.trimmed().toLower();
  if (id.isEmpty() || id == QLatin1String("utf-8") || id == QLatin1String("auto"))
    return static_cast<qlonglong>(m_lastSaveBytes.size());
  const CharsetEncodeResult encoded = encodeTextWithCharset(m_lastOutputText, id, true);
  return encoded.ok ? static_cast<qlonglong>(encoded.bytes.size()) : static_cast<qlonglong>(m_lastSaveBytes.size());
}

QString TextCodecService::suggestedPath(const QString &targetFormat) const {
  if (m_loadedPath.isEmpty())
    return QString();
  // Reuse the app-wide default output naming rule. Plain text out of a text
  // file and raw bytes keep the source extension (transcoding should stay
  // .txt/.json/...); any other notation is a text dump, so it suggests .txt.
  const bool keepSuffix = targetFormat == QLatin1String("raw") || targetFormat == QLatin1String("text");
  const QString extension = keepSuffix ? QFileInfo(m_loadedPath).suffix() : QStringLiteral("txt");
#ifdef FFCHAN_MOBILE
  // The desktop naming helper also brings in QFileDialog/Widgets. Mobile only
  // needs a safe, non-overwriting sibling path; the system picker chooses the
  // final destination anyway.
  const QFileInfo sourceInfo(m_loadedPath);
  const QString dir = sourceInfo.absolutePath();
  const QString base = sourceInfo.completeBaseName();
  QString candidate = QDir(dir).filePath(base + QStringLiteral("-out.") + extension);
  int suffix = 2;
  while (QFileInfo::exists(candidate) && suffix < 10000)
    candidate = QDir(dir).filePath(base + QStringLiteral("-out-") + QString::number(suffix++) + QLatin1Char('.') + extension);
  return candidate;
#else
  Sysfetch naming;
  return naming.suggestOutputPath(m_loadedPath, extension);
#endif
}

void TextCodecService::clearLoadedFile() {
  m_loadedBytes.clear();
  m_loadedPath.clear();
  m_hasLoadedFile = false;
  m_lastOutputText.clear();
  m_lastSaveBytes.clear();
  m_lastTargetFormat.clear();
  m_hasResult = false;
}

bool TextCodecService::copyResult() const {
  if (!m_hasResult || m_lastTargetFormat == QLatin1String("raw") || m_lastOutputText.isEmpty())
    return false;
  if (!qobject_cast<QGuiApplication *>(QCoreApplication::instance()))
    return false;
  QGuiApplication::clipboard()->setText(m_lastOutputText);
  return true;
}

} // namespace FFChan
