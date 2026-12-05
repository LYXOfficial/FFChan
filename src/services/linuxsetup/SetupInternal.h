// Internal declarations shared by the LinuxFFmpegSetup translation units.
//
// The public API lives in services/LinuxFFmpegSetup.h; this header only
// promotes the helpers that are needed by more than one of the focused units
// under services/linuxsetup/.  Their bodies were moved verbatim out of the
// single 1348-line implementation, so only the linkage changed (anonymous
// namespace -> FFChan::setupdetail) and exactly one definition of each helper
// exists in the library.  Everything else stays file-local in its own unit.
#pragma once

#include <QString>
#include <QStringList>
#include <QVariantList>

namespace FFChan {
namespace setupdetail {

// Source-id aliasing (official/btbn -> github, gh-proxy -> ghproxy, ...) shared
// by the source catalogue and the download/install tracks, which compare
// normalised ids before dispatching.
QString normalizedSourceId(const QString &source);

// Ordered download URL candidates for a source id: mirror tracks include
// working GitHub-proxy / upstream fallbacks when a public proxy fails.
QStringList binaryDownloadFallbackUrls(const QString &source, const QString &cpuArch, bool windows);

// Runs "<binary> -version" and returns its first output line when that line
// contains `expectedToken`; empty on any failure.  Shared by the environment
// probe, the Windows portable installer and the winget track.
QString probeBinaryVersion(const QString &binaryPath, const QString &expectedToken);

#if defined(Q_OS_LINUX)

// Linux distro/package-manager description built by
// detectDistroAndPackageManager() from /etc/os-release plus PATH probing.
struct DistroInfo {
  QString prettyName;
  QString id;
  QString idLike;
  QString packageManager;
  QString installCommand;
  QString hwDriverCommand;
  QString extraNote;
};

// Environment probes shared by inspectEnvironment(), startPackageInstall() and
// openInstallInTerminal().
DistroInfo detectDistroAndPackageManager();
QString detectTerminalEmulator();
QStringList scanLinuxFFmpegCandidates();
QVariantList detectDrmRenderNodes(bool *hasInaccessibleOut);
bool buildPkexecInstallCommand(const QString &pkgMgr, QString &programOut, QStringList &argsOut);

#endif // defined(Q_OS_LINUX)

} // namespace setupdetail
} // namespace FFChan
