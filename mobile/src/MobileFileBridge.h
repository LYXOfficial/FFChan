// FFChan Mobile — GPL-3.0-or-later
#pragma once

#include <QObject>
#include <QString>
#include <QUrl>

// Platform edge for selecting/importing files and sharing results.
//
// The mobile services keep working on ordinary local paths. UI-side pickers
// (Qt Quick Dialogs) can return content:// URIs on Android; this bridge copies
// those into the app cache and hands the service a normal path. The same API is
// intended to be implemented for iOS/OHOS without changing the service layer.
class MobileFileBridge : public QObject {
  Q_OBJECT
  Q_PROPERTY(QString lastError READ lastError NOTIFY errorChanged)

public:
  explicit MobileFileBridge(QObject *parent = nullptr);

  QString lastError() const { return m_lastError; }

  // Imports |url| (local or content URI) and returns a local path. |kind| is
  // "image" or "video" and only influences extension/sniffing when the picker
  // does not expose a useful filename.
  Q_INVOKABLE QString importFile(const QUrl &url, const QString &kind);
  // Returns a fresh cache path for an export. The extension may be "jpg",
  // "png", "webp", "mp4", "m4a", or "jpg".
  Q_INVOKABLE QString outputPath(const QString &inputPath, const QString &extension);
  Q_INVOKABLE QString fileName(const QString &path) const;
  Q_INVOKABLE QString mimeTypeFor(const QString &path) const;
  // Hands an exported file to the platform share sheet (Android) or opens it
  // with the default handler on non-Android development hosts.
  Q_INVOKABLE bool shareFile(const QString &path, const QString &mimeType = QString());

signals:
  void errorChanged();

private:
  void setError(const QString &message);
  static QString sanitizeBaseName(const QString &name);
  static QString extensionForImageFormat(const QByteArray &format);

  QString m_lastError;
};
