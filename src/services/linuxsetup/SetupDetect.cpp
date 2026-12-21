// LinuxFFmpegSetup environment probing: binary version checks plus
// supported()/inspectEnvironment()/binarySources().
//
// Split out of services/LinuxFFmpegSetup.cpp (behaviour unchanged); see
// .agents/refactor/plan-core.md §5.2.  Function bodies were moved verbatim;
// only the translation unit (and, where noted, the namespace of a helper that
// is shared through services/linuxsetup/SetupInternal.h) changed.

#include "services/LinuxFFmpegSetup.h"
#include "services/linuxsetup/SetupInternal.h"

#include "core/AppPaths.h"

#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>
#include <QSysInfo>
#include <QVariantList>
#include <QVariantMap>

namespace FFChan {

using namespace setupdetail;

namespace setupdetail {

// --- Cross-platform helpers (Linux + Windows) -------------------------------

QString probeBinaryVersion(const QString &binaryPath, const QString &expectedToken) {
  if (binaryPath.isEmpty())
    return {};
  const QFileInfo fi(binaryPath);
  if (!fi.exists() || !fi.isFile())
    return {};
#if !defined(Q_OS_WIN)
  if (!fi.isExecutable())
    return {};
#endif

  QProcess proc;
  proc.start(binaryPath, {QStringLiteral("-version")});
  if (!proc.waitForStarted(600))
    return {};
  if (!proc.waitForFinished(2000)) {
    proc.kill();
    proc.waitForFinished(300);
    return {};
  }
  const QString out = QString::fromUtf8(proc.readAllStandardOutput() + proc.readAllStandardError());
  QString firstLine = out.section('\n', 0, 0).trimmed();
  if (!firstLine.contains(expectedToken, Qt::CaseInsensitive))
    return {};
  return firstLine;
}

} // namespace setupdetail

namespace {

[[maybe_unused]] QString resolveCompanionFFprobe(const QString &ffmpegPath) {
  if (!ffmpegPath.isEmpty()) {
    const QFileInfo fi(ffmpegPath);
#if defined(Q_OS_WIN)
    const QString probeName = QStringLiteral("ffprobe.exe");
#else
    const QString probeName = QStringLiteral("ffprobe");
#endif
    const QString sibling = fi.dir().filePath(probeName);
    const QFileInfo sfi(sibling);
#if defined(Q_OS_WIN)
    // Windows executability is implied by the file existing (.exe).
    if (sfi.exists() && sfi.isFile()) {
      return sfi.absoluteFilePath();
    }
#else
    if (sfi.exists() && sfi.isFile() && sfi.isExecutable()) {
      return sfi.absoluteFilePath();
    }
#endif
  }
  return QStandardPaths::findExecutable(QStringLiteral("ffprobe"));
}

#if defined(Q_OS_WIN)

QStringList scanWindowsFFmpegCandidates() {
  QStringList candidates;
  auto addIfFile = [&candidates](const QString &raw) {
    if (raw.isEmpty())
      return;
    const QFileInfo fi(raw);
    if (!fi.exists() || !fi.isFile())
      return;
    const QString abs = fi.absoluteFilePath();
    if (!candidates.contains(abs))
      candidates.append(abs);
  };

  addIfFile(QStandardPaths::findExecutable(QStringLiteral("ffmpeg")));
  const QStringList pathDirs = QString::fromLocal8Bit(qgetenv("PATH")).split(';', Qt::SkipEmptyParts);
  for (const QString &dir : pathDirs) {
    addIfFile(QDir(dir).filePath(QStringLiteral("ffmpeg.exe")));
  }
  const QString appDir = QCoreApplication::applicationDirPath();
  addIfFile(QDir(appDir).filePath(QStringLiteral("ffmpeg/ffmpeg.exe")));
  addIfFile(QDir(appDir).filePath(QStringLiteral("ffmpeg.exe")));
  addIfFile(QDir(AppPaths::dataDirectory()).filePath(QStringLiteral("ffmpeg/ffmpeg.exe")));
  const QStringList wingetRoots = LinuxFFmpegSetup::wingetFfmpegSearchRoots(qEnvironmentVariable("LOCALAPPDATA"));
  addIfFile(QDir(wingetRoots.first()).filePath(QStringLiteral("ffmpeg.exe")));
  const QDir pkgRoot(wingetRoots.at(1));
  if (pkgRoot.exists()) {
    const QStringList pkgDirs =
        pkgRoot.entryList(QStringList{QStringLiteral("*ffmpeg*")}, QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &pkgName : pkgDirs) {
      QDirIterator it(pkgRoot.filePath(pkgName), QStringList{QStringLiteral("ffmpeg.exe")}, QDir::Files,
                      QDirIterator::Subdirectories);
      while (it.hasNext())
        addIfFile(it.next());
    }
  }
  return candidates;
}

#endif // defined(Q_OS_WIN)

} // namespace

bool LinuxFFmpegSetup::supported() const {
#if defined(Q_OS_LINUX) || defined(Q_OS_WIN)
  return true;
#else
  return false;
#endif
}

QVariantMap LinuxFFmpegSetup::inspectEnvironment(const QString &currentFFmpegPath) const {
  QVariantMap out;
#if defined(Q_OS_LINUX)
  const DistroInfo distro = detectDistroAndPackageManager();
  const QStringList scanned = scanLinuxFFmpegCandidates();
  QString activePath = currentFFmpegPath.trimmed();
  if (activePath.isEmpty() && !scanned.isEmpty()) {
    activePath = scanned.first();
  }

  const QString ffmpegVer = probeBinaryVersion(activePath, QStringLiteral("ffmpeg"));
  const bool ffmpegValid = !ffmpegVer.isEmpty();

  const QString ffprobePath = resolveCompanionFFprobe(activePath);
  const QString ffprobeVer = probeBinaryVersion(ffprobePath, QStringLiteral("ffprobe"));
  const bool ffprobeValid = !ffprobeVer.isEmpty();

  bool hasInaccessibleDrm = false;
  const QVariantList drmDevices = detectDrmRenderNodes(&hasInaccessibleDrm);

  const bool hasPkexec = !QStandardPaths::findExecutable(QStringLiteral("pkexec")).isEmpty();
  const QString terminalName = detectTerminalEmulator();

  QString prog;
  QStringList args;
  const bool canDirectInstall =
      buildPkexecInstallCommand(distro.packageManager, prog, args) && (prog != QLatin1String("pkexec") || hasPkexec);

  const QString rawArch = QSysInfo::currentCpuArchitecture().toLower();
  const bool isArm64 = rawArch.contains(QStringLiteral("arm64")) || rawArch.contains(QStringLiteral("aarch64"));

  out.insert(QStringLiteral("supported"), true);
  out.insert(QStringLiteral("arch"), isArm64 ? QStringLiteral("arm64") : QStringLiteral("x64"));
  out.insert(QStringLiteral("diskEst"), QStringLiteral("~80–120 MB"));
  out.insert(QStringLiteral("portableDir"), AppPaths::dataDirectory());
  out.insert(QStringLiteral("canBinaryInstall"), true);
  out.insert(QStringLiteral("binarySources"), binarySources());
  out.insert(QStringLiteral("distroName"), distro.prettyName);
  out.insert(QStringLiteral("distroId"), distro.id);
  out.insert(QStringLiteral("packageManager"), distro.packageManager);
  out.insert(QStringLiteral("installCommand"), distro.installCommand);
  out.insert(QStringLiteral("hwDriverCommand"), distro.hwDriverCommand);
  out.insert(QStringLiteral("extraNote"), distro.extraNote);
  out.insert(QStringLiteral("hasPkexec"), hasPkexec);
  out.insert(QStringLiteral("canDirectInstall"), canDirectInstall);
  out.insert(QStringLiteral("terminalName"), terminalName);
  out.insert(QStringLiteral("ffmpegPath"), activePath);
  out.insert(QStringLiteral("ffmpegValid"), ffmpegValid);
  out.insert(QStringLiteral("ffmpegVersion"), ffmpegVer);
  out.insert(QStringLiteral("ffprobePath"), ffprobePath);
  out.insert(QStringLiteral("ffprobeValid"), ffprobeValid);
  out.insert(QStringLiteral("scannedPaths"), scanned);
  out.insert(QStringLiteral("drmDevices"), drmDevices);
  out.insert(QStringLiteral("hasInaccessibleDrm"), hasInaccessibleDrm);
  out.insert(QStringLiteral("drmFixCommand"), QStringLiteral("sudo usermod -aG render,video $USER"));
#elif defined(Q_OS_WIN)
  const QStringList scanned = scanWindowsFFmpegCandidates();
  QString activePath = currentFFmpegPath.trimmed();
  if (activePath.isEmpty() && !scanned.isEmpty())
    activePath = scanned.first();

  const QString ffmpegVer = probeBinaryVersion(activePath, QStringLiteral("ffmpeg"));
  const QString ffprobePath = resolveCompanionFFprobe(activePath);
  const QString ffprobeVer = probeBinaryVersion(ffprobePath, QStringLiteral("ffprobe"));

  out.insert(QStringLiteral("supported"), true);
  out.insert(QStringLiteral("arch"), binaryArchPart(QSysInfo::currentCpuArchitecture(), true));
  out.insert(QStringLiteral("diskEst"), QStringLiteral("~80–120 MB"));
  out.insert(QStringLiteral("portableDir"), AppPaths::dataDirectory());
  out.insert(QStringLiteral("canBinaryInstall"), true);
  out.insert(QStringLiteral("binarySources"), binarySources());
  out.insert(QStringLiteral("wingetAvailable"), wingetAvailable());
  out.insert(QStringLiteral("distroName"), QStringLiteral("Windows"));
  out.insert(QStringLiteral("distroId"), QStringLiteral("windows"));
  out.insert(QStringLiteral("packageManager"), QString());
  out.insert(QStringLiteral("installCommand"), QString());
  out.insert(QStringLiteral("hwDriverCommand"), QString());
  out.insert(QStringLiteral("extraNote"), QString());
  out.insert(QStringLiteral("hasPkexec"), false);
  out.insert(QStringLiteral("canDirectInstall"), false);
  out.insert(QStringLiteral("terminalName"), QString());
  out.insert(QStringLiteral("ffmpegPath"), activePath);
  out.insert(QStringLiteral("ffmpegValid"), !ffmpegVer.isEmpty());
  out.insert(QStringLiteral("ffmpegVersion"), ffmpegVer);
  out.insert(QStringLiteral("ffprobePath"), ffprobePath);
  out.insert(QStringLiteral("ffprobeValid"), !ffprobeVer.isEmpty());
  out.insert(QStringLiteral("scannedPaths"), scanned);
  out.insert(QStringLiteral("drmDevices"), QVariantList());
  out.insert(QStringLiteral("hasInaccessibleDrm"), false);
  out.insert(QStringLiteral("drmFixCommand"), QString());
#else
  Q_UNUSED(currentFFmpegPath);
  out.insert(QStringLiteral("supported"), false);
#endif
  return out;
}

QStringList LinuxFFmpegSetup::binarySources() const {
#if defined(Q_OS_WIN)
  return binarySourceIds(true);
#elif defined(Q_OS_LINUX)
  return binarySourceIds(false);
#else
  return {};
#endif
}

} // namespace FFChan
