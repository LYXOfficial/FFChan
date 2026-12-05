// Linux distro / package-manager / terminal / DRM probes used by
// inspectEnvironment(), startPackageInstall() and openInstallInTerminal().
//
// Split out of services/LinuxFFmpegSetup.cpp (behaviour unchanged); see
// .agents/refactor/plan-core.md §5.2.  Function bodies were moved verbatim;
// only the translation unit (and, where noted, the namespace of a helper that
// is shared through services/linuxsetup/SetupInternal.h) changed.

#include "services/linuxsetup/SetupInternal.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QTextStream>
#include <QVariantList>
#include <QVariantMap>

#if defined(Q_OS_LINUX)
#include <unistd.h>
#endif

namespace FFChan {
namespace setupdetail {

#if defined(Q_OS_LINUX)

namespace {

QString stripQuotes(QString value) {
  value = value.trimmed();
  if (value.size() >= 2 &&
      ((value.startsWith('"') && value.endsWith('"')) || (value.startsWith('\'') && value.endsWith('\'')))) {
    return value.mid(1, value.size() - 2);
  }
  return value;
}

} // namespace

DistroInfo detectDistroAndPackageManager() {
  DistroInfo info;
  QFile osRelease(QStringLiteral("/etc/os-release"));
  if (osRelease.open(QIODevice::ReadOnly | QIODevice::Text)) {
    QTextStream in(&osRelease);
    while (!in.atEnd()) {
      const QString line = in.readLine().trimmed();
      if (line.isEmpty() || line.startsWith('#'))
        continue;
      const qsizetype eq = line.indexOf('=');
      if (eq <= 0)
        continue;
      const QString key = line.left(eq).trimmed();
      const QString val = stripQuotes(line.mid(eq + 1));
      if (key == QLatin1String("PRETTY_NAME") || (key == QLatin1String("NAME") && info.prettyName.isEmpty())) {
        info.prettyName = val;
      } else if (key == QLatin1String("ID")) {
        info.id = val.toLower();
      } else if (key == QLatin1String("ID_LIKE")) {
        info.idLike = val.toLower();
      }
    }
  }
  if (info.prettyName.isEmpty()) {
    info.prettyName = QStringLiteral("Linux");
  }

  auto hasBin = [](const char *name) { return !QStandardPaths::findExecutable(QString::fromLatin1(name)).isEmpty(); };

  if (hasBin("pacman")) {
    info.packageManager = QStringLiteral("pacman");
    info.installCommand = QStringLiteral("sudo pacman -S --needed ffmpeg");
    info.hwDriverCommand = QStringLiteral("sudo pacman -S --needed libva-mesa-driver intel-media-driver libva-utils");
  } else if (hasBin("apt-get") || hasBin("apt")) {
    info.packageManager = QStringLiteral("apt");
    info.installCommand = QStringLiteral("sudo apt update && sudo apt install -y ffmpeg");
    info.hwDriverCommand = QStringLiteral("sudo apt install -y va-driver-all vainfo");
  } else if (hasBin("dnf")) {
    info.packageManager = QStringLiteral("dnf");
    info.installCommand = QStringLiteral("sudo dnf install -y ffmpeg");
    info.hwDriverCommand = QStringLiteral("sudo dnf install -y libva-utils mesa-va-drivers");
    if (info.id == QLatin1String("fedora") || info.idLike.contains(QLatin1String("fedora"))) {
      info.extraNote = QStringLiteral("rpmfusion");
    }
  } else if (hasBin("zypper")) {
    info.packageManager = QStringLiteral("zypper");
    info.installCommand = QStringLiteral("sudo zypper install -y ffmpeg");
    info.hwDriverCommand = QStringLiteral("sudo zypper install -y libva-utils Mesa-libva");
  } else if (hasBin("apk")) {
    info.packageManager = QStringLiteral("apk");
    info.installCommand = QStringLiteral("sudo apk add ffmpeg");
    info.hwDriverCommand = QStringLiteral("sudo apk add mesa-va-gallium libva-utils");
  } else if (hasBin("xbps-install")) {
    info.packageManager = QStringLiteral("xbps-install");
    info.installCommand = QStringLiteral("sudo xbps-install -Sy ffmpeg");
    info.hwDriverCommand = QStringLiteral("sudo xbps-install -Sy mesa-vaapi intel-media-driver libva-utils");
  } else if (hasBin("emerge")) {
    info.packageManager = QStringLiteral("emerge");
    info.installCommand = QStringLiteral("sudo emerge -av media-video/ffmpeg");
    info.hwDriverCommand = QStringLiteral("sudo emerge -av media-libs/libva media-video/libva-utils");
  } else if (hasBin("nix-env")) {
    info.packageManager = QStringLiteral("nix-env");
    info.installCommand = QStringLiteral("nix-env -iA nixpkgs.ffmpeg-full");
  }

  return info;
}

QString detectTerminalEmulator() {
  static const char *const kTerminals[] = {
      "konsole", "gnome-terminal", "kitty",      "alacritty",     "xfce4-terminal",
      "wezterm", "foot",           "lxterminal", "mate-terminal", "xterm",
  };
  for (const char *term : kTerminals) {
    if (!QStandardPaths::findExecutable(QString::fromLatin1(term)).isEmpty()) {
      return QString::fromLatin1(term);
    }
  }
  return {};
}

QStringList scanLinuxFFmpegCandidates() {
  QStringList candidates;
  auto addIfExec = [&candidates](const QString &raw) {
    if (raw.isEmpty())
      return;
    const QFileInfo fi(raw);
    if (!fi.exists() || !fi.isFile() || !fi.isExecutable())
      return;
    const QString abs = fi.absoluteFilePath();
    if (!candidates.contains(abs))
      candidates.append(abs);
  };

  addIfExec(QStandardPaths::findExecutable(QStringLiteral("ffmpeg")));

  const QString home = QDir::homePath();
  const QStringList common = {
      QStringLiteral("/usr/bin/ffmpeg"),           QStringLiteral("/usr/local/bin/ffmpeg"),
      home + QStringLiteral("/.local/bin/ffmpeg"), QStringLiteral("/opt/ffmpeg/bin/ffmpeg"),
      QStringLiteral("/snap/bin/ffmpeg"),          QStringLiteral("/home/linuxbrew/.linuxbrew/bin/ffmpeg"),
  };
  for (const QString &p : common) {
    addIfExec(p);
  }

  const QStringList pathDirs = QString::fromUtf8(qgetenv("PATH")).split(':', Qt::SkipEmptyParts);
  for (const QString &dir : pathDirs) {
    addIfExec(QDir(dir).filePath(QStringLiteral("ffmpeg")));
  }

  return candidates;
}

QVariantList detectDrmRenderNodes(bool *hasInaccessibleOut) {
  QVariantList list;
  bool anyInaccessible = false;
  const QDir driDir(QStringLiteral("/dev/dri"));
  if (driDir.exists()) {
    const QStringList entries =
        driDir.entryList({QStringLiteral("renderD*")}, QDir::System | QDir::Readable | QDir::Files, QDir::Name);
    for (const QString &entry : entries) {
      const QString fullPath = driDir.filePath(entry);
      const bool accessible = (::access(fullPath.toLocal8Bit().constData(), R_OK | W_OK) == 0);
      if (!accessible)
        anyInaccessible = true;
      QVariantMap item;
      item.insert(QStringLiteral("path"), fullPath);
      item.insert(QStringLiteral("accessible"), accessible);
      list.append(item);
    }
  }
  if (hasInaccessibleOut)
    *hasInaccessibleOut = anyInaccessible;
  return list;
}

bool buildPkexecInstallCommand(const QString &pkgMgr, QString &programOut, QStringList &argsOut) {
  if (pkgMgr == QLatin1String("pacman")) {
    programOut = QStringLiteral("pkexec");
    argsOut = {QStringLiteral("pacman"), QStringLiteral("-S"), QStringLiteral("--noconfirm"),
               QStringLiteral("--needed"), QStringLiteral("ffmpeg")};
    return true;
  }
  if (pkgMgr == QLatin1String("apt")) {
    programOut = QStringLiteral("pkexec");
    argsOut = {QStringLiteral("sh"), QStringLiteral("-c"),
               QStringLiteral("apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y ffmpeg")};
    return true;
  }
  if (pkgMgr == QLatin1String("dnf")) {
    programOut = QStringLiteral("pkexec");
    argsOut = {QStringLiteral("dnf"), QStringLiteral("install"), QStringLiteral("-y"), QStringLiteral("ffmpeg")};
    return true;
  }
  if (pkgMgr == QLatin1String("zypper")) {
    programOut = QStringLiteral("pkexec");
    argsOut = {QStringLiteral("zypper"), QStringLiteral("--non-interactive"), QStringLiteral("install"),
               QStringLiteral("ffmpeg")};
    return true;
  }
  if (pkgMgr == QLatin1String("apk")) {
    programOut = QStringLiteral("pkexec");
    argsOut = {QStringLiteral("apk"), QStringLiteral("add"), QStringLiteral("ffmpeg")};
    return true;
  }
  if (pkgMgr == QLatin1String("xbps-install")) {
    programOut = QStringLiteral("pkexec");
    argsOut = {QStringLiteral("xbps-install"), QStringLiteral("-Sy"), QStringLiteral("ffmpeg")};
    return true;
  }
  if (pkgMgr == QLatin1String("nix-env")) {
    programOut = QStringLiteral("nix-env");
    argsOut = {QStringLiteral("-iA"), QStringLiteral("nixpkgs.ffmpeg-full")};
    return true;
  }
  return false;
}

#endif // defined(Q_OS_LINUX)

} // namespace setupdetail
} // namespace FFChan
