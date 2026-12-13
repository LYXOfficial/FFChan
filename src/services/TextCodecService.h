#pragma once

#include <QByteArray>
#include <QObject>
#include <QString>
#include <QVariantMap>

namespace FFChan {

// Text encoding workbench backend.
//
// Every format is either a text notation (plain text, \u escapes, HTML
// entities, code points ...) or a byte notation (hex, C escapes, URL, Base-N,
// raw file bytes). Parsing the input yields text or bytes; rendering the output
// needs text or bytes. A charset is only involved where the two kinds meet,
// and the "bridge" spells out that step:
//   text  -> bytes : encode with writeCharset          (one step)
//   bytes -> text  : decode with readCharset           (one step)
//   same kind      : nothing, unless viaBytes asks for an explicit round trip
//                    (text: write then read = mojibake; bytes: read then write
//                    = transcoding).
// Save encodes the textual output with the caller-selected saveCharset
// (defaulting to UTF-8), replacing unrepresentable characters with '?', except
// the "raw" target, whose output is the bytes themselves.
class TextCodecService : public QObject {
  Q_OBJECT

public:
  explicit TextCodecService(QObject *parent = nullptr);

  // |sourceFormat| may be "raw" (loaded binary file) or any format id.
  // |options| carries the output switches plus readCharset / writeCharset /
  // viaBytes. The returned map carries ok / errorCode / errorArg, inputKind,
  // inputBytes, readCharset (resolved when "auto"), output, binary, preview,
  // truncated, outputChars / outputBytes, saveBytes and warningCode.
  Q_INVOKABLE QVariantMap convert(const QString &input, const QString &sourceFormat, const QString &targetFormat,
                                  const QVariantMap &options);
  Q_INVOKABLE QVariantMap hashes(const QString &input, const QString &sourceFormat, const QVariantMap &options,
                                 const QString &key);
  // Reads a file. Text files come back with kind "text" (content in "text",
  // resolved charset in "charset"); binary files and oversized text files come
  // back with kind "raw" and a hex preview, and become the source bytes for
  // later conversions. |charset| accepts the ids from TextCodecCharset.h; the
  // default "auto" uses BOM / UTF-8 / legacy-encoding detection.
  Q_INVOKABLE QVariantMap loadFile(const QString &path, const QString &charset = QStringLiteral("auto"));
  Q_INVOKABLE QVariantMap saveResult(const QString &path, const QString &charset = QStringLiteral("utf-8"));
  Q_INVOKABLE qlonglong estimateSaveBytes(const QString &charset = QStringLiteral("utf-8")) const;
  Q_INVOKABLE QString suggestedPath(const QString &targetFormat) const;
  Q_INVOKABLE void clearLoadedFile();
  // Copies the complete (untruncated) textual result to the clipboard.
  Q_INVOKABLE bool copyResult() const;

private:
  struct InputData {
    bool isText = false;
    QString text;
    QByteArray bytes;
  };

  bool decodeInput(const QString &input, const QString &sourceFormat, const QVariantMap &options,
                   bool applyReadCharsetToLiterals, InputData *data, QString *warningCode, QString *errorCode,
                   QVariant *errorArg) const;

  QByteArray m_loadedBytes;
  QString m_loadedPath;
  bool m_hasLoadedFile = false;

  QString m_lastOutputText;
  QByteArray m_lastSaveBytes;
  QString m_lastTargetFormat;
  bool m_hasResult = false;
};

} // namespace FFChan
