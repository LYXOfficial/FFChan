#include "services/TextCodecService.h"
#include "core/Sysfetch.h"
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
  options.reinterpret = map.value(QStringLiteral("reinterpret")).toBool();
  return options;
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

bool printableText(const QString &text) {
  if (text.isEmpty())
    return true;
  int printable = 0;
  for (const QChar c : text) {
    if (c.isPrint() || c.isSpace())
      ++printable;
  }
  return static_cast<qint64>(printable) * 100 >= static_cast<qint64>(text.size()) * 85;
}

bool encodeForOutput(const QString &text, const QString &charset, QByteArray *bytes, QString *warningCode,
                     QString *errorCode, QVariant *errorArg) {
  const CharsetEncodeResult encoded = encodeTextWithCharset(text, charset);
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
                                   InputData *data, QString *errorCode, QVariant *errorArg) const {
  Q_UNUSED(options);
  auto fail = [&](const QString &code, const QVariant &arg = QVariant()) {
    *errorCode = code;
    *errorArg = arg;
    return false;
  };
  if (sourceFormat == QLatin1String("raw")) {
    if (!m_hasLoadedFile)
      return fail(QStringLiteral("rawSourceUnavailable"));
    data->bytes = m_loadedBytes;
    data->resolvedFormat = QStringLiteral("raw");
    data->confidence = 1.0;
    return true;
  }
  if (input.size() > kMaxInputChars)
    return fail(QStringLiteral("inputTooLarge"), static_cast<qlonglong>(kMaxInputChars / (1024 * 1024)));
  if (sourceFormat == QLatin1String("auto")) {
    const DetectOutcome detected = detectTextRepresentation(input);
    data->resolvedFormat = detected.formatId;
    data->confidence = detected.confidence;
    if (detected.formatId == QLatin1String("text")) {
      data->isText = true;
      data->text = input;
      return true;
    }
    if (isTextBasedFormat(detected.formatId)) {
      const TextDecodeOutcome decoded = decodeTextFormat(input, detected.formatId);
      if (!decoded.ok)
        return fail(decoded.errorCode.isEmpty() ? QStringLiteral("unsupportedFormat") : decoded.errorCode,
                    decoded.errorArg);
      data->isText = true;
      data->text = decoded.text;
      return true;
    }
    data->bytes = detected.bytes;
    return true;
  }
  if (sourceFormat == QLatin1String("text")) {
    data->isText = true;
    data->text = input;
    data->resolvedFormat = QStringLiteral("text");
    data->confidence = 1.0;
    return true;
  }
  if (isTextBasedFormat(sourceFormat)) {
    const TextDecodeOutcome decoded = decodeTextFormat(input, sourceFormat);
    if (!decoded.ok)
      return fail(decoded.errorCode.isEmpty() ? QStringLiteral("unsupportedFormat") : decoded.errorCode,
                  decoded.errorArg);
    data->isText = true;
    data->text = decoded.text;
    data->resolvedFormat = sourceFormat;
    data->confidence = 1.0;
    return true;
  }
  if (isBaseFormat(sourceFormat)) {
    QString code;
    QVariant arg;
    if (!decodeBase(input, sourceFormat, parseOptions(options), &data->bytes, &code, &arg))
      return fail(code.isEmpty() ? QStringLiteral("unsupportedFormat") : code, arg);
    data->resolvedFormat = sourceFormat;
    data->confidence = 1.0;
    return true;
  }
  const DecodeOutcome decoded = decodeTextRepresentation(input, sourceFormat, parseOptions(options));
  if (!decoded.ok)
    return fail(decoded.errorCode.isEmpty() ? QStringLiteral("unsupportedFormat") : decoded.errorCode,
                decoded.errorArg);
  data->bytes = decoded.bytes;
  data->resolvedFormat = sourceFormat;
  data->confidence = 1.0;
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
  const QString sourceRequested = optionString(options, "sourceCharset", QStringLiteral("auto"));
  const QString targetRequested = optionString(options, "targetCharset", QStringLiteral("source"));

  InputData in;
  QString code;
  QVariant arg;
  if (!decodeInput(input, sourceFormat, options, &in, &code, &arg))
    return failure(code.isEmpty() ? QStringLiteral("unsupportedFormat") : code, arg);

  QString sourceCharset;
  QString targetCharset;
  QString warningCode;
  QString text;
  if (in.isText) {
    text = in.text;
    if (sourceRequested != QLatin1String("auto"))
      sourceCharset = sourceRequested;
    else
      sourceCharset = m_loadedCharset.isEmpty() ? QStringLiteral("utf-8") : m_loadedCharset;
  }
  const bool needsText = targetFormat == QLatin1String("text") || isTextBasedFormat(targetFormat);
  if (!in.isText && needsText) {
    if (!decodeForText(in.bytes, sourceRequested, &text, &sourceCharset, &warningCode, &code, &arg))
      return failure(code, arg);
  }
  if (in.isText || needsText) {
    // Text in hand already carries a resolved source charset; the decoded
    // byte input filled sourceCharset in decodeForText().
    targetCharset = targetRequested == QLatin1String("source") ? sourceCharset : targetRequested;
  } else {
    sourceCharset = sourceRequested == QLatin1String("auto") ? QString() : sourceRequested;
    targetCharset = targetRequested == QLatin1String("source") ? sourceCharset : targetRequested;
  }

  if (in.isText && targetFormat == QLatin1String("text") && parsed.reinterpret) {
    QByteArray encoded;
    QString encodeWarning;
    if (!encodeForOutput(text, sourceCharset, &encoded, &encodeWarning, &code, &arg))
      return failure(code, arg);
    QString decoded;
    QString resolvedCharset;
    QString decodeWarning;
    if (!decodeForText(encoded, targetCharset, &decoded, &resolvedCharset, &decodeWarning, &code, &arg))
      return failure(code, arg);
    text = decoded;
    targetCharset = resolvedCharset;
    warningCode = decodeWarning.isEmpty() ? encodeWarning : decodeWarning;
  }

  QByteArray inputBytes = in.isText ? QByteArray() : in.bytes;
  if (in.isText) {
    QByteArray encoded;
    QString tempWarning;
    if (encodeForOutput(in.text, sourceCharset, &encoded, &tempWarning, &code, &arg))
      inputBytes = encoded;
    else
      inputBytes = in.text.toUtf8();
  }

  QVariantMap result;
  result.insert(QStringLiteral("ok"), true);
  result.insert(QStringLiteral("inputBytes"), static_cast<qlonglong>(inputBytes.size()));
  result.insert(QStringLiteral("detected"), in.resolvedFormat);
  result.insert(QStringLiteral("confidence"), in.confidence);
  result.insert(QStringLiteral("auto"), sourceFormat == QLatin1String("auto"));
  result.insert(QStringLiteral("charset"), sourceCharset);
  result.insert(QStringLiteral("targetCharset"), targetCharset);

  if (targetFormat == QLatin1String("raw")) {
    QByteArray bytes;
    if (in.isText) {
      if (!encodeForOutput(text, targetCharset, &bytes, &warningCode, &code, &arg))
        return failure(code, arg);
    } else {
      bytes = in.bytes;
    }
    result.insert(QStringLiteral("binary"), true);
    result.insert(QStringLiteral("output"), QString());
    result.insert(QStringLiteral("preview"), hexDump(bytes, 8192));
    result.insert(QStringLiteral("truncated"), bytes.size() > 8192);
    result.insert(QStringLiteral("outputBytes"), static_cast<qlonglong>(bytes.size()));
    result.insert(QStringLiteral("outputChars"), 0);
    if (!warningCode.isEmpty())
      result.insert(QStringLiteral("warningCode"), warningCode);
    m_lastOutputText.clear();
    m_lastSaveBytes = bytes;
    m_lastTargetFormat = QStringLiteral("raw");
    m_lastTargetCharset = targetCharset;
    m_hasResult = true;
    return result;
  }

  if (targetFormat == QLatin1String("text")) {
    QByteArray saveBytes;
    QString saveWarning;
    QString saveError;
    QVariant saveArg;
    if (!encodeForOutput(text, targetCharset, &saveBytes, &saveWarning, &saveError, &saveArg)) {
      saveWarning = saveError.isEmpty() ? QStringLiteral("charsetEncodeFailed") : saveError;
      saveBytes.clear();
    }
    if (!saveWarning.isEmpty())
      warningCode = saveWarning;
    const bool truncated = text.size() > kMaxPreviewChars;
    result.insert(QStringLiteral("binary"), false);
    result.insert(QStringLiteral("output"), truncated ? text.left(kMaxPreviewChars) : text);
    result.insert(QStringLiteral("truncated"), truncated);
    result.insert(QStringLiteral("outputChars"), static_cast<qlonglong>(text.size()));
    result.insert(QStringLiteral("outputBytes"), static_cast<qlonglong>(saveBytes.size()));
    if (!warningCode.isEmpty())
      result.insert(QStringLiteral("warningCode"), warningCode);
    m_lastOutputText = text;
    m_lastSaveBytes = saveBytes;
    m_lastTargetFormat = QStringLiteral("text");
    m_lastTargetCharset = targetCharset;
    m_hasResult = true;
    return result;
  }

  QByteArray bytes;
  if (in.isText) {
    if (!encodeForOutput(text, targetCharset, &bytes, &warningCode, &code, &arg))
      return failure(code, arg);
  } else {
    bytes = in.bytes;
  }

  QString output;
  if (isTextBasedFormat(targetFormat)) {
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

  const bool truncated = output.size() > kMaxPreviewChars;
  result.insert(QStringLiteral("binary"), false);
  result.insert(QStringLiteral("output"), truncated ? output.left(kMaxPreviewChars) : output);
  result.insert(QStringLiteral("truncated"), truncated);
  result.insert(QStringLiteral("outputChars"), static_cast<qlonglong>(output.size()));
  result.insert(QStringLiteral("outputBytes"), static_cast<qlonglong>(bytes.size()));
  if (!warningCode.isEmpty())
    result.insert(QStringLiteral("warningCode"), warningCode);

  m_lastOutputText = output;
  m_lastSaveBytes = output.toUtf8();
  m_lastTargetFormat = targetFormat;
  m_lastTargetCharset = targetCharset;
  m_hasResult = true;
  return result;
}

QVariantMap TextCodecService::detect(const QString &input) {
  const DetectOutcome detected = detectTextRepresentation(input);
  QVariantMap result;
  result.insert(QStringLiteral("format"), detected.formatId);
  result.insert(QStringLiteral("confidence"), detected.confidence);
  result.insert(QStringLiteral("bytes"), static_cast<qlonglong>(detected.bytes.size()));
  result.insert(QStringLiteral("candidates"), detected.candidates);
  return result;
}

QVariantMap TextCodecService::hashes(const QString &input, const QString &sourceFormat, const QVariantMap &options,
                                     const QString &key) {
  const QString sourceRequested = optionString(options, "sourceCharset", QStringLiteral("auto"));
  InputData in;
  QString code;
  QVariant arg;
  if (!decodeInput(input, sourceFormat, options, &in, &code, &arg))
    return failure(code.isEmpty() ? QStringLiteral("unsupportedFormat") : code, arg);

  QByteArray bytes;
  QString charset;
  QString warningCode;
  if (in.isText) {
    charset = sourceRequested == QLatin1String("auto")
                  ? (m_loadedCharset.isEmpty() ? QStringLiteral("utf-8") : m_loadedCharset)
                  : sourceRequested;
    if (!encodeForOutput(in.text, charset, &bytes, &warningCode, &code, &arg))
      return failure(code, arg);
  } else {
    bytes = in.bytes;
    charset = sourceRequested == QLatin1String("auto") ? QString() : sourceRequested;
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
  result.insert(QStringLiteral("detected"), in.resolvedFormat);
  result.insert(QStringLiteral("confidence"), in.confidence);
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

  const CharsetDecodeResult decoded = decodeBytesWithCharset(bytes, charset);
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
    m_loadedCharset.clear();
    m_hasLoadedFile = true;
    result.insert(QStringLiteral("kind"), QStringLiteral("raw"));
    result.insert(QStringLiteral("hexPreview"), hexDump(bytes, 8192));
    result.insert(QStringLiteral("charset"), QString());
    return result;
  }
  if (decoded.lossy || !printableText(decoded.text)) {
    if (!autoDetect && decoded.lossy)
      return failure(QStringLiteral("charsetDecodeFailed"), charset);
    m_loadedPath = path;
    m_loadedBytes = bytes;
    m_loadedCharset.clear();
    m_hasLoadedFile = true;
    result.insert(QStringLiteral("kind"), QStringLiteral("raw"));
    result.insert(QStringLiteral("hexPreview"), hexDump(bytes, 8192));
    result.insert(QStringLiteral("charset"), decoded.charset);
    return result;
  }
  if (decoded.text.size() > kMaxTextFileChars) {
    m_loadedPath = path;
    m_loadedBytes = bytes;
    m_loadedCharset.clear();
    m_hasLoadedFile = true;
    result.insert(QStringLiteral("kind"), QStringLiteral("raw"));
    result.insert(QStringLiteral("hexPreview"), hexDump(bytes, 8192));
    result.insert(QStringLiteral("charset"), decoded.charset);
    result.insert(QStringLiteral("warningCode"), QStringLiteral("textFileTooLarge"));
    return result;
  }

  m_loadedPath = path;
  m_loadedCharset = decoded.charset;
  m_loadedBytes.clear();
  m_hasLoadedFile = false;
  const DetectOutcome detected = detectTextRepresentation(decoded.text);
  result.insert(QStringLiteral("kind"), QStringLiteral("text"));
  result.insert(QStringLiteral("text"), decoded.text);
  result.insert(QStringLiteral("charset"), decoded.charset);
  result.insert(QStringLiteral("encoding"), decoded.charset);
  result.insert(QStringLiteral("detected"), detected.formatId);
  result.insert(QStringLiteral("confidence"), detected.confidence);
  return result;
}

QVariantMap TextCodecService::saveResult(const QString &path) {
  if (!m_hasResult)
    return failure(QStringLiteral("noResult"));
  QByteArray payload = m_lastSaveBytes;
  if (m_lastTargetFormat == QLatin1String("text") && payload.isEmpty() && !m_lastOutputText.isEmpty()) {
    const CharsetEncodeResult encoded = encodeTextWithCharset(m_lastOutputText, m_lastTargetCharset);
    if (!encoded.ok)
      return failure(encoded.errorCode.isEmpty() ? QStringLiteral("charsetEncodeFailed") : encoded.errorCode,
                     encoded.errorArg);
    payload = encoded.bytes;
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
  return result;
}

QString TextCodecService::suggestedPath(const QString &targetFormat) const {
  if (m_loadedPath.isEmpty())
    return QString();
  // Reuse the app-wide default output naming rule. A text result keeps the
  // source extension (charset transcoding should stay .txt/.json/...); encoded
  // representations are always text, so they suggest .txt.
  QString extension;
  if (targetFormat == QLatin1String("text") && !m_hasLoadedFile)
    extension = QFileInfo(m_loadedPath).suffix();
  else
    extension = QStringLiteral("txt");
  Sysfetch naming;
  return naming.suggestOutputPath(m_loadedPath, extension);
}

void TextCodecService::clearLoadedFile() {
  m_loadedBytes.clear();
  m_loadedPath.clear();
  m_loadedCharset.clear();
  m_hasLoadedFile = false;
  m_lastOutputText.clear();
  m_lastSaveBytes.clear();
  m_lastTargetFormat.clear();
  m_lastTargetCharset.clear();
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
