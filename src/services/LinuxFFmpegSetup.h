#pragma once

#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <QVariantMap>

namespace FFChan {

/**
 * @brief FFmpeg environment diagnostics, package-manager installation,
 *        portable binary download, and DRM/VA-API configuration helper.
 *
 * Linux: distro/package-manager detection, pkexec install, tar.xz portable
 * binary, DRM render-node diagnostics.  Windows: BtbN static GPL zip download
 * (curl.exe/PowerShell + tar.exe/Expand-Archive) into <app-dir>/ffmpeg or
 * AppPaths::dataDirectory()/ffmpeg.  Harmless no-op stub on other platforms.
 */
class LinuxFFmpegSetup : public QObject {
  Q_OBJECT
  Q_PROPERTY(bool supported READ supported CONSTANT)
  Q_PROPERTY(bool installing READ installing NOTIFY installingChanged)
  Q_PROPERTY(QString installStatus READ installStatus NOTIFY installStatusChanged)
  Q_PROPERTY(QString installLog READ installLog NOTIFY installLogChanged)

public:
  explicit LinuxFFmpegSetup(QObject *parent = nullptr);
  ~LinuxFFmpegSetup() override;

  bool supported() const;
  bool installing() const { return m_installing; }
  QString installStatus() const { return m_installStatus; }
  QString installLog() const { return m_installLog; }

  Q_INVOKABLE QVariantMap inspectEnvironment(const QString &currentFFmpegPath = QString()) const;

  // --- Pure helpers (unit-tested on any host, no process or OS call) --------
  //  * binaryArchPart(): BtbN archive architecture token for a CPU arch string.
  //  * binaryDownloadUrl(): full BtbN "latest" asset URL (Linux tar.xz or
  //    Windows zip), optionally behind the gh-proxy.com mirror prefix.
  //  * chooseInstallDir(): <app-dir>/ffmpeg when that directory is writable,
  //    otherwise <data-dir>/ffmpeg.
  //  * isPortableTarget(): true when installDir is the app-dir ffmpeg folder
  //    (then the bundled-first lookup finds it without any setting change).
  //  * installedFfmpegPath(): <install>/ffmpeg.exe on Windows, <install>/ffmpeg
  //    elsewhere.
  //  * windowsPowerShellArgs(): non-interactive PowerShell argv that reads the
  //    install script from stdin ("-Command -").
  //  * windowsInstallScript(): the download/extract/copy/cleanup script.
  static QString binaryArchPart(const QString &cpuArch, bool windows);
  static QString binaryDownloadUrl(const QString &cpuArch, bool windows, bool useChinaMirror);
  static QString chooseInstallDir(const QString &appDir, const QString &dataDir, bool appDirWritable);
  static bool isPortableTarget(const QString &installDir, const QString &appDir);
  static QString installedFfmpegPath(const QString &installDir, bool windows);
  static QStringList windowsPowerShellArgs();
  static QString windowsInstallScript(const QString &url, const QString &targetDir, const QString &tempZipPath,
                                      const QString &tempExtractDir);
  Q_INVOKABLE bool startPackageInstall();
  Q_INVOKABLE bool startBinaryInstall(bool useChinaMirror = false);
  Q_INVOKABLE void cancelInstall();
  Q_INVOKABLE bool openInstallInTerminal();
  Q_INVOKABLE void copyToClipboard(const QString &text) const;
  Q_INVOKABLE void clearLog();

signals:
  void installingChanged();
  void installStatusChanged();
  void installLogChanged();
  void installFinished(bool success, const QString &message);

private:
  bool startWindowsBinaryInstall(bool useChinaMirror);
  void removeInstallTempDir();
  void setInstalling(bool installing);
  void setInstallStatus(const QString &status);
  void appendLog(const QString &chunk);

  QProcess *m_installProc = nullptr;
  QString m_installTempDir;
  QString m_installTargetDir;
  bool m_installPortableTarget = false;
  bool m_installing = false;
  bool m_cancelRequested = false;
  QString m_installStatus = QStringLiteral("idle");
  QString m_installLog;
};

} // namespace FFChan
