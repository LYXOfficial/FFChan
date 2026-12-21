#pragma once

#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <QVariantMap>

class QTimer;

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
  Q_PROPERTY(bool wingetAvailable READ wingetAvailable NOTIFY wingetProbeChanged)
  Q_PROPERTY(bool wingetProbed READ wingetProbed NOTIFY wingetProbeChanged)

public:
  explicit LinuxFFmpegSetup(QObject *parent = nullptr);
  ~LinuxFFmpegSetup() override;

  bool supported() const;
  bool installing() const { return m_installing; }
  QString installStatus() const { return m_installStatus; }
  QString installLog() const { return m_installLog; }

  Q_INVOKABLE QVariantMap inspectEnvironment(const QString &currentFFmpegPath = QString()) const;

  // --- Portable-binary sources & winget track ------------------------------
  //  Source ids: "github" (BtbN official), "ghproxy" (gh-proxy.org mirror),
  //  "ghfast" (ghfast.top mirror), "gyan" (www.gyan.dev, Windows x64 only),
  //  "winget" (Windows package-manager track).  "system" is the distro
  //  package-manager track (Linux startPackageInstall).
  //  startBinaryInstall(bool) maps to github/ghproxy for compatibility.
  Q_INVOKABLE QStringList binarySources() const;
  Q_INVOKABLE bool wingetAvailable() const;
  bool wingetProbed() const { return m_wingetProbed; }
  Q_INVOKABLE void probeWingetAsync();
  Q_INVOKABLE bool startBinaryInstallFrom(const QString &source, bool useChinaMirror = false);
  Q_INVOKABLE bool startWingetInstall();

  // --- Pure helpers (unit-tested on any host, no process or OS call) --------
  //  * binaryArchPart(): BtbN archive architecture token for a CPU arch string.
  //  * binaryDownloadUrl(): full BtbN "latest" asset URL (Linux tar.xz or
  //    Windows zip), optionally behind the gh-proxy.org mirror prefix.
  //  * binaryDownloadUrlForSource(): same for a source id, including the
  //    gyan.dev x64 URL and the gyan->github fallback for arm64/other OSes.
  //  * binarySourceIds()/sourceAvailable()/sourceTrack(): source catalogue.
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
  static QStringList binarySourceIds(bool windows);
  static bool sourceAvailable(const QString &source, bool windows, const QString &cpuArch);
  static QString sourceTrack(const QString &source);
  static QString binaryDownloadUrlForSource(const QString &source, const QString &cpuArch, bool windows);
  // winget command/response construction (pure; no process started).
  static QStringList wingetInstallArgs(const QString &packageId = QStringLiteral("Gyan.FFmpeg"));
  static QString wingetExecutableLookupProgram();
  static QStringList wingetExecutableLookupArgs(const QString &executableName);
  static bool parseWingetAvailability(const QString &lookupOutput);
  static bool wingetPackageMissing(const QString &wingetOutput);
  static QString parseWhereExecutable(const QString &lookupOutput, const QString &executableName);
  static QStringList wingetFfmpegSearchRoots(const QString &localAppData);
  static bool isPathUnderDirectory(const QString &path, const QString &directory);
  Q_INVOKABLE bool startPackageInstall();
  Q_INVOKABLE bool startBinaryInstall(bool useChinaMirror = false);
  Q_INVOKABLE void cancelInstall();
  Q_INVOKABLE bool openInstallInTerminal();
  Q_INVOKABLE void copyToClipboard(const QString &text) const;
  Q_INVOKABLE void clearLog();

  // --- macOS environment track (see services/linuxsetup/SetupMac.cpp) ------
  //  macEnvironment(): brew / ffmpeg / pandoc / LibreOffice status for the
  //  first-run step. macInstallBinary("ffmpeg"|"pandoc") unpacks a static
  //  bundle into the data directory and records the path in the settings.
  //  Homebrew and the LibreOffice cask run inside Terminal (a GUI process
  //  cannot answer sudo), the App Store build is a paid alternative.
  Q_INVOKABLE QVariantMap macEnvironment() const;
  Q_INVOKABLE bool macInstallHomebrew();
  Q_INVOKABLE bool macInstallBinary(const QString &kind);
  Q_INVOKABLE bool macInstallLibreOffice();
  Q_INVOKABLE void macOpenLibreOfficeDownloadPage();
  Q_INVOKABLE bool macRunCommand(const QString &command);
  Q_INVOKABLE void macOpenLibreOfficeStore();
  Q_INVOKABLE QString macDataDirectory() const;

signals:
  void installingChanged();
  void installStatusChanged();
  void installLogChanged();
  void installFinished(bool success, const QString &message);
  void wingetProbeChanged();

private:
  bool startWindowsBinaryInstallFrom(const QString &source);
  bool startWingetInstallForPackage(const QString &packageId, bool retried);
  void stopInstallProcess(bool wait);
  void flushLog();
  QString locateWingetFfmpeg() const;
  void removeInstallTempDir();
  void setInstalling(bool installing);
  void setInstallStatus(const QString &status);
  void appendLog(const QString &chunk);

  QProcess *m_installProc = nullptr;
  QTimer *m_logEmitTimer = nullptr;
  bool m_logDirty = false;
  mutable bool m_wingetAvailable = false;
  mutable bool m_wingetProbed = false;
  mutable bool m_wingetProbeRunning = false;
  mutable QString m_wingetExePath;
  QString m_installSource;
  QString m_installTempDir;
  QString m_installTargetDir;
  bool m_installPortableTarget = false;
  bool m_installing = false;
  bool m_cancelRequested = false;
  QString m_installStatus = QStringLiteral("idle");
  QString m_installLog;
};

} // namespace FFChan
