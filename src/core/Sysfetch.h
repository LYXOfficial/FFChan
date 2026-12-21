#pragma once

#include <QColor>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariantList>

namespace FFChan {

class Sysfetch : public QObject {
  Q_OBJECT
public:
  explicit Sysfetch(QObject *parent = nullptr) : QObject(parent) {}

  // Snapshots the OS palette accent/highlight before ThemeManager overrides
  // QGuiApplication::palette() with the user's chosen app theme color.
  static void captureInitialSystemAppearance();

  Q_INVOKABLE QColor getSystemThemeColor() const;
  Q_INVOKABLE QString getSystemLanguage() const;
  Q_INVOKABLE QStringList getFFmpegPath() const;
  Q_INVOKABLE void scanFFmpegAsync(bool verify = true);
  Q_INVOKABLE QString getSystemThemeMode() const;
  Q_INVOKABLE bool verifyFFmpeg(const QString &path) const;
  Q_INVOKABLE void verifyFFmpegAsync(const QString &path, int requestId = 0);

  // File & folder dialogs
  Q_INVOKABLE QString openFile(const QString &filter) const;
  Q_INVOKABLE QString openFile(const QString &filter, const QString &title) const;
  Q_INVOKABLE QString openFile(const QString &filter, const QString &title, const QString &defaultPath) const;
  Q_INVOKABLE QStringList openFiles(const QString &filter, const QString &title = QString(),
                                    const QString &defaultPath = QString()) const;
  Q_INVOKABLE QString openFolder(const QString &filter) const;
  Q_INVOKABLE QString openFolder(const QString &filter, const QString &title) const;
  Q_INVOKABLE QString openFolder(const QString &filter, const QString &title, const QString &defaultPath) const;
  Q_INVOKABLE QString saveFile(const QString &filter, const QString &title,
                               const QString &defaultPath = QString()) const;
  Q_INVOKABLE QString picturesDir() const;

  // Cross-platform (Linux / Windows / macOS) path & shell integration helpers
  Q_INVOKABLE QString urlToLocalPath(const QUrl &url) const;
  // Batch form for drag-and-drop: accepts QUrl or QString entries, skips
  // malformed/non-local/duplicate values and never throws (M-11).
  Q_INVOKABLE QStringList localPathsFromUrls(const QVariantList &urls) const;
  Q_INVOKABLE QUrl localPathToUrl(const QString &path) const;
  Q_INVOKABLE QString fileName(const QString &path) const;
  Q_INVOKABLE QString baseName(const QString &path) const;
  Q_INVOKABLE QString dirPath(const QString &path) const;
  Q_INVOKABLE QString fileExtension(const QString &path) const;
  Q_INVOKABLE QString joinPath(const QString &dir, const QString &file) const;
  Q_INVOKABLE bool isValidRegex(const QString &pattern) const;
  Q_INVOKABLE QString formatOutputStem(const QString &baseName, const QString &pattern = QString(),
                                       const QString &replacement = QString()) const;
  // Multi-page / sequence naming rule (`output/index-regex` + `output/index-replace`):
  // the {n} token (optionally zero-padded as {n:03d}) is replaced with the 1-based
  // |index| before the regex substitution. An invalid regex falls back to
  // "<stem>_<n>". Used by document per-page export, code-shot pagination and batch
  // numbering so every multi-file writer shares one rule.
  Q_INVOKABLE QString formatIndexedStem(const QString &stem, int index) const;
  // Same as formatIndexedStem(); explicit helper for settings-page previews.
  Q_INVOKABLE QString previewIndexedStem(const QString &stem, int index = 1) const;
  Q_INVOKABLE QString suggestOutputPath(const QString &inputPath, const QString &extension,
                                        const QString &outputDir = QString()) const;
  // Default export location (setting `output/location`), resolved for
  // |inputPath|: empty = the source file's own folder, an absolute path (or one
  // starting with ~) = that folder, anything else = a sub-folder inside the
  // source folder (".." is rejected so an export cannot escape by accident).
  // The folder is created when missing.
  Q_INVOKABLE QString defaultOutputDir(const QString &inputPath) const;
  // Same resolution without creating the folder (settings-page preview).
  Q_INVOKABLE QString previewOutputDir(const QString &inputPath,
                                       const QString &locationOverride = QString()) const;

private:
  QString resolveOutputLocation(const QString &inputPath, bool create,
                                const QString &locationOverride = QString()) const;

public:
  Q_INVOKABLE bool pathExists(const QString &path) const;
  Q_INVOKABLE QString resolveOutputPath(const QString &path) const;
  Q_INVOKABLE bool deleteFile(const QString &path) const;

  // Copy arbitrary text (commands, previews) to the system clipboard.
  Q_INVOKABLE bool copyToClipboard(const QString &text) const;

  // Qt 6.9+ attaches a style-provided QQuickContextMenu to every TextField /
  // TextArea. FFChan provides its own Fluent menu, so the style one must be
  // switched off (no-op on older Qt without the attached menu).
  Q_INVOKABLE void disableStyleTextContextMenu(QObject *editor) const;

  // Open exported file or highlight it in native OS file manager
  Q_INVOKABLE bool openInDefaultApp(const QString &path) const;
  Q_INVOKABLE bool revealInFileManager(const QString &path) const;

signals:
  void ffmpegScanFinished(const QStringList &paths);
  void ffmpegVerified(const QString &path, bool ok, int requestId);
};

} // namespace FFChan
