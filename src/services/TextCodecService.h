#pragma once

#include <QByteArray>
#include <QObject>
#include <QString>
#include <QVariantMap>

namespace FFChan {

// Text encoding workbench backend.
//
// The page works on one pipeline: an input string or loaded file is decoded to
// raw bytes according to the source representation (byte formats) or to
// Unicode text (Unicode/HTML/escape formats), then the result is encoded into
// the target representation. Character sets sit at the text <-> byte boundary:
// the source charset decodes byte sources, the target charset encodes text for
// byte targets and saved text files. Every hex / escape / base-N format is just
// a different view of the same byte sequence, which keeps the hash
// computations on the same path.
class TextCodecService : public QObject {
  Q_OBJECT

public:
  explicit TextCodecService(QObject *parent = nullptr);

  // |sourceFormat| may be "auto", "raw" (loaded binary file) or any format id.
  // The returned map carries ok / errorCode / errorArg, inputBytes, detected
  // (the format auto actually chose), output, binary, preview, truncated,
  // outputChars / outputBytes and warningCode.
  Q_INVOKABLE QVariantMap convert(const QString &input, const QString &sourceFormat, const QString &targetFormat,
                                  const QVariantMap &options);
  Q_INVOKABLE QVariantMap detect(const QString &input);
  Q_INVOKABLE QVariantMap hashes(const QString &input, const QString &sourceFormat, const QVariantMap &options,
                                 const QString &key);
  // Reads a file. Text files come back with kind "text" (content in "text",
  // resolved charset in "charset"); binary files and oversized text files come
  // back with kind "raw" and a hex preview, and become the source bytes for
  // later conversions. |charset| accepts the ids from TextCodecCharset.h; the
  // default "auto" uses BOM / UTF-8 / legacy-encoding detection.
  Q_INVOKABLE QVariantMap loadFile(const QString &path, const QString &charset = QStringLiteral("auto"));
  Q_INVOKABLE QVariantMap saveResult(const QString &path);
  Q_INVOKABLE QString suggestedPath(const QString &targetFormat) const;
  Q_INVOKABLE void clearLoadedFile();
  // Copies the complete (untruncated) textual result to the clipboard.
  Q_INVOKABLE bool copyResult() const;

private:
  struct InputData {
    bool isText = false;
    QString text;
    QByteArray bytes;
    QString resolvedFormat;
    double confidence = 0.0;
  };

  bool decodeInput(const QString &input, const QString &sourceFormat, const QVariantMap &options, InputData *data,
                   QString *errorCode, QVariant *errorArg) const;

  QByteArray m_loadedBytes;
  QString m_loadedPath;
  QString m_loadedCharset;
  bool m_hasLoadedFile = false;

  QString m_lastOutputText;
  QByteArray m_lastSaveBytes;
  QString m_lastTargetFormat;
  QString m_lastTargetCharset;
  bool m_hasResult = false;
};

} // namespace FFChan
