// Linux portable-binary install track (sh + tar.xz) of LinuxFFmpegSetup.
//
// Split out of services/LinuxFFmpegSetup.cpp (behaviour unchanged); see
// .agents/refactor/plan-core.md §5.2.  Function bodies were moved verbatim;
// only the translation unit (and, where noted, the namespace of a helper that
// is shared through services/linuxsetup/SetupInternal.h) changed.

#include "services/LinuxFFmpegSetup.h"
#include "services/linuxsetup/SetupInternal.h"

#include "core/AppPaths.h"

#include <QDir>
#include <QProcess>
#include <QStringList>
#include <QSysInfo>

namespace FFChan {

using setupdetail::normalizedSourceId;

bool LinuxFFmpegSetup::startBinaryInstall(bool useChinaMirror) {
  // Backwards-compatible mapping: `true` used to mean "gh-proxy.com mirror".
  return startBinaryInstallFrom(useChinaMirror ? QStringLiteral("ghproxy") : QStringLiteral("github"), useChinaMirror);
}

bool LinuxFFmpegSetup::startBinaryInstallFrom(const QString &source, bool useChinaMirror) {
  const QString requested = normalizedSourceId(source);
  // The legacy boolean only upgrades the official GitHub source to a mirror.
  const QString effective =
      (requested == QLatin1String("github") && useChinaMirror) ? QStringLiteral("ghproxy") : requested;

  if (effective == QLatin1String("winget")) {
#if defined(Q_OS_WIN)
    return startWingetInstall();
#else
    clearLog();
    appendLog(QStringLiteral("# track: winget\n"));
    appendLog(QStringLiteral("winget 仅在 Windows 上可用。\n"));
    setInstallStatus(QStringLiteral("failed"));
    emit installFinished(false, QStringLiteral("winget 仅在 Windows 上可用"));
    return false;
#endif
  }

#if defined(Q_OS_WIN)
  return startWindowsBinaryInstallFrom(effective);
#elif !defined(Q_OS_LINUX)
  Q_UNUSED(useChinaMirror);
  return false;
#else
  if (m_installing)
    return false;
  const bool gyanFallback = effective == QLatin1String("gyan");
  const bool jellyfin = effective == QLatin1String("jellyfin");
  const QString urlSource = gyanFallback ? QStringLiteral("github") : effective;
  const QString cpuArch = QSysInfo::currentCpuArchitecture();
  const QString archPart = binaryArchPart(cpuArch, false);
  const QStringList urls = setupdetail::binaryDownloadFallbackUrls(urlSource, cpuArch, false);
  const QString targetDir = QDir(AppPaths::dataDirectory()).filePath(QStringLiteral("ffmpeg"));
  auto sourceNote = [](const QString &src) -> QString {
    if (src == QLatin1String("ghproxy"))
      return QStringLiteral(", CN mirror");
    if (src == QLatin1String("jellyfin"))
      return QStringLiteral(", LZU mirror");
    if (src != QLatin1String("github"))
      return QStringLiteral(", ") + src;
    return {};
  };

  auto shQuote = [](QString s) -> QString {
    s.replace(QLatin1Char('\''), QStringLiteral("'\"'\"'"));
    return QLatin1Char('\'') + s + QLatin1Char('\'');
  };

  // BtbN archives are <top>/bin/ffmpeg; Jellyfin portable tarballs put ffmpeg
  // and ffprobe at the archive root.
  const QString extractLine =
      jellyfin ? QStringLiteral("tar -xJf \"$TMP_ARC\" -C %1 ffmpeg ffprobe\n").arg(shQuote(targetDir))
               : QStringLiteral("tar -xJf \"$TMP_ARC\" -C %1 --strip-components=2 --wildcards '*/bin/ffmpeg' "
                                "'*/bin/ffprobe'\n")
                     .arg(shQuote(targetDir));

  QString downloadChain;
  for (const QString &candidate : urls) {
    const QString quoted = shQuote(candidate);
    downloadChain += QStringLiteral(
                         "if [ \"$DOWNLOADED\" -eq 0 ]; then\n"
                         "  echo 'Downloading '%1' ...'\n"
                         "  if command -v curl >/dev/null 2>&1; then\n"
                         "    if curl -fL --connect-timeout 15 --retry 1 --progress-bar %1 -o \"$TMP_ARC\"; then\n"
                         "      DOWNLOADED=1\n"
                         "    fi\n"
                         "  else\n"
                         "    if wget --timeout=15 -O \"$TMP_ARC\" %1; then\n"
                         "      DOWNLOADED=1\n"
                         "    fi\n"
                         "  fi\n"
                         "fi\n")
                         .arg(quoted);
  }

  const QString script =
      QStringLiteral("set -e\n"
                     "TARGET_DIR=%1\n"
                     "mkdir -p \"$TARGET_DIR\"\n"
                     "TMP_ARC=\"$TARGET_DIR/ffmpeg.tar.xz\"\n"
                     "rm -f \"$TMP_ARC\"\n"
                     "DOWNLOADED=0\n"
                     "%2"
                     "if [ \"$DOWNLOADED\" -ne 1 ]; then echo 'All download mirrors failed.' >&2; rm -f \"$TMP_ARC\"; exit 1; fi\n"
                     "echo 'Extracting ffmpeg & ffprobe to' \"$TARGET_DIR\" '...'\n"
                     "%3"
                     "rm -f \"$TMP_ARC\"\n"
                     "chmod +x \"$TARGET_DIR/ffmpeg\" \"$TARGET_DIR/ffprobe\"\n"
                     "echo 'Done.'\n")
          .arg(shQuote(targetDir), downloadChain, extractLine);

  clearLog();
  m_cancelRequested = false;
  m_installSource = urlSource;
  setInstalling(true);
  setInstallStatus(QStringLiteral("running"));
  if (gyanFallback)
    appendLog(QStringLiteral("# gyan 仅提供 Windows x64 构建，已回退到 github\n"));
  appendLog(QStringLiteral("# track: binary (%1)\n").arg(urlSource));
  appendLog(QStringLiteral("$ Portable FFmpeg binary (%1%2) -> %3\n")
                .arg(archPart.contains(QStringLiteral("arm64")) ? QStringLiteral("arm64") : QStringLiteral("x64"),
                     sourceNote(urlSource), targetDir));

  m_installProc = new QProcess(this);
  m_installProc->setProcessChannelMode(QProcess::MergedChannels);
  connect(m_installProc, &QProcess::readyReadStandardOutput, this, [this]() {
    if (m_installProc)
      appendLog(QString::fromUtf8(m_installProc->readAllStandardOutput()));
  });
  connect(m_installProc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
          [this](int exitCode, QProcess::ExitStatus exitStatus) {
            if (m_installProc) {
              appendLog(QString::fromUtf8(m_installProc->readAllStandardOutput()));
              m_installProc->deleteLater();
              m_installProc = nullptr;
            }
            setInstalling(false);
            if (m_cancelRequested) {
              setInstallStatus(QStringLiteral("cancelled"));
              emit installFinished(false, QStringLiteral("已取消安装"));
            } else if (exitStatus == QProcess::NormalExit && exitCode == 0) {
              setInstallStatus(QStringLiteral("success"));
              emit installFinished(true, QStringLiteral("便携 FFmpeg 解压安装完成"));
            } else {
              setInstallStatus(QStringLiteral("failed"));
              emit installFinished(false, QStringLiteral("便携包下载或解压失败"));
            }
          });
  m_installProc->start(QStringLiteral("/bin/sh"), QStringList() << QStringLiteral("-c") << script);
  return true;
#endif
}

} // namespace FFChan
