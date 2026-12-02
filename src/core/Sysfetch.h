#pragma once

#include <QColor>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QUrl>

namespace FFChan {

class Sysfetch : public QObject {
  Q_OBJECT
public:
  explicit Sysfetch(QObject *parent = nullptr) : QObject(parent) {}

  Q_INVOKABLE QColor getSystemThemeColor() const;
  Q_INVOKABLE QString getSystemLanguage() const;
  Q_INVOKABLE QStringList getFFmpegPath() const;
  Q_INVOKABLE QString getSystemThemeMode() const;
  Q_INVOKABLE bool verifyFFmpeg(const QString &path) const;

  // File & folder dialogs
  Q_INVOKABLE QString openFile(const QString &filter) const;
  Q_INVOKABLE QString openFile(const QString &filter, const QString &title) const;
  Q_INVOKABLE QString openFile(const QString &filter, const QString &title, const QString &defaultPath) const;
  Q_INVOKABLE QString openFolder(const QString &filter) const;
  Q_INVOKABLE QString openFolder(const QString &filter, const QString &title) const;
  Q_INVOKABLE QString openFolder(const QString &filter, const QString &title, const QString &defaultPath) const;
  Q_INVOKABLE QString saveFile(const QString &filter, const QString &title, const QString &defaultPath = QString()) const;

  // Cross-platform (Linux / Windows / macOS) path & shell integration helpers
  Q_INVOKABLE QString urlToLocalPath(const QUrl &url) const;
  Q_INVOKABLE QUrl localPathToUrl(const QString &path) const;
  Q_INVOKABLE QString fileName(const QString &path) const;
  Q_INVOKABLE QString baseName(const QString &path) const;
  Q_INVOKABLE QString dirPath(const QString &path) const;
  Q_INVOKABLE QString fileExtension(const QString &path) const;
  Q_INVOKABLE QString joinPath(const QString &dir, const QString &file) const;
  Q_INVOKABLE bool pathExists(const QString &path) const;
  Q_INVOKABLE bool deleteFile(const QString &path) const;

  // Open exported file or highlight it in native OS file manager
  Q_INVOKABLE bool openInDefaultApp(const QString &path) const;
  Q_INVOKABLE bool revealInFileManager(const QString &path) const;
};

} // namespace FFChan
