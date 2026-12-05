// LinuxFFmpegSetup portable-binary source ids, architecture tokens and
// download URLs.
//
// Split out of services/LinuxFFmpegSetup.cpp (behaviour unchanged); see
// .agents/refactor/plan-core.md §5.2.  Function bodies were moved verbatim;
// only the translation unit (and, where noted, the namespace of a helper that
// is shared through services/linuxsetup/SetupInternal.h) changed.

#include "services/LinuxFFmpegSetup.h"
#include "services/linuxsetup/SetupInternal.h"

#include <QString>
#include <QStringList>

namespace FFChan {

using setupdetail::normalizedSourceId;

namespace setupdetail {

// Normalises the public source ids.  Unknown/empty ids fall back to the
// official BtbN GitHub build so an old caller can never break the wizard.
QString normalizedSourceId(const QString &source) {
  QString id = source.trimmed().toLower();
  if (id.isEmpty() || id == QLatin1String("official") || id == QLatin1String("btbn"))
    return QStringLiteral("github");
  if (id == QLatin1String("gh-proxy") || id == QLatin1String("ghproxy.com") || id == QLatin1String("gh-proxy.com") ||
      id == QLatin1String("gh-proxy.org") || id == QLatin1String("ghproxy.net"))
    return QStringLiteral("ghproxy");
  if (id == QLatin1String("gh-fast") || id == QLatin1String("ghfast.top"))
    return QStringLiteral("ghfast");
  if (id == QLatin1String("gyan.dev") || id == QLatin1String("gyandev"))
    return QStringLiteral("gyan");
  return id;
}

} // namespace setupdetail

namespace {

// Jellyfin publishes portable FFmpeg builds (static for Windows, portable
// tarballs for Linux) and LZU mirrors them inside China. Layout:
// jellyfin/ffmpeg/<os>/8.x/<version>/<arch>/...
QString jellyfinPortableRelativePath(const QString &cpuArch, bool windows) {
  const QString version = QStringLiteral("8.1.3-2");
  const bool arm64 = LinuxFFmpegSetup::binaryArchPart(cpuArch, windows).endsWith(QStringLiteral("arm64"));
  if (windows) {
    const QString archDir = arm64 ? QStringLiteral("winarm64") : QStringLiteral("win64");
    return QStringLiteral("windows/8.x/%1/%2/jellyfin-ffmpeg_%1_portable_%2-clang-gpl.zip").arg(version, archDir);
  }
  const QString archDir = arm64 ? QStringLiteral("arm64") : QStringLiteral("amd64");
  const QString fileArch = arm64 ? QStringLiteral("linuxarm64") : QStringLiteral("linux64");
  return QStringLiteral("linux/8.x/%1/%2/jellyfin-ffmpeg_%1_portable_%3-gpl.tar.xz").arg(version, archDir, fileArch);
}

QString jellyfinPortableUrl(const QString &cpuArch, bool windows) {
  return QStringLiteral("https://mirror.lzu.edu.cn/jellyfin/ffmpeg/") + jellyfinPortableRelativePath(cpuArch, windows);
}

QString btbNOriginUrl(const QString &cpuArch, bool windows) {
  return QStringLiteral("https://github.com/BtbN/FFmpeg-Builds/releases/download/latest/"
                        "ffmpeg-master-latest-%1-gpl.%2")
      .arg(LinuxFFmpegSetup::binaryArchPart(cpuArch, windows),
           windows ? QStringLiteral("zip") : QStringLiteral("tar.xz"));
}

} // namespace

namespace setupdetail {

QStringList binaryDownloadFallbackUrls(const QString &source, const QString &cpuArch, bool windows) {
  const QString id = normalizedSourceId(source);
  if (id == QLatin1String("jellyfin")) {
    const QString rel = jellyfinPortableRelativePath(cpuArch, windows);
    return {
        QStringLiteral("https://mirror.lzu.edu.cn/jellyfin/ffmpeg/") + rel,
        QStringLiteral("https://repo.jellyfin.org/files/ffmpeg/") + rel,
    };
  }
  if (id == QLatin1String("ghproxy")) {
    const QString origin = btbNOriginUrl(cpuArch, windows);
    return {
        QStringLiteral("https://gh-proxy.org/") + origin,
        QStringLiteral("https://ghfast.top/") + origin,
        QStringLiteral("https://ghproxy.net/") + origin,
        QStringLiteral("https://githubproxy.cc/") + origin,
        QStringLiteral("https://gh-proxy.com/") + origin,
    };
  }
  if (id == QLatin1String("ghfast")) {
    const QString origin = btbNOriginUrl(cpuArch, windows);
    return {
        QStringLiteral("https://ghfast.top/") + origin,
        QStringLiteral("https://gh-proxy.org/") + origin,
        QStringLiteral("https://ghproxy.net/") + origin,
        QStringLiteral("https://githubproxy.cc/") + origin,
    };
  }
  return {LinuxFFmpegSetup::binaryDownloadUrlForSource(id, cpuArch, windows)};
}

} // namespace setupdetail

// ---------------------------------------------------------------------------
// Pure helpers (testable on any host; no process or OS side effects)
// ---------------------------------------------------------------------------

QString LinuxFFmpegSetup::binaryArchPart(const QString &cpuArch, bool windows) {
  const QString arch = cpuArch.trimmed().toLower();
  const bool isArm64 = arch.contains(QStringLiteral("arm64")) || arch.contains(QStringLiteral("aarch64"));
  if (windows)
    return isArm64 ? QStringLiteral("winarm64") : QStringLiteral("win64");
  return isArm64 ? QStringLiteral("linuxarm64") : QStringLiteral("linux64");
}

QString LinuxFFmpegSetup::binaryDownloadUrl(const QString &cpuArch, bool windows, bool useChinaMirror) {
  return binaryDownloadUrlForSource(useChinaMirror ? QStringLiteral("ghproxy") : QStringLiteral("github"), cpuArch,
                                    windows);
}

QString LinuxFFmpegSetup::binaryDownloadUrlForSource(const QString &source, const QString &cpuArch, bool windows) {
  QString id = normalizedSourceId(source);
  if (id == QLatin1String("jellyfin"))
    return jellyfinPortableUrl(cpuArch, windows);
  if (id == QLatin1String("gyan")) {
    const bool arm64 = binaryArchPart(cpuArch, windows).endsWith(QStringLiteral("arm64"));
    if (windows && !arm64)
      return QStringLiteral("https://www.gyan.dev/ffmpeg/builds/ffmpeg-release-essentials.zip");
    // gyan ships x64 Windows builds only: arm64 and non-Windows hosts fall
    // back to the official BtbN archive (callers log the downgrade).
    id = QStringLiteral("github");
  }
  QString origin = btbNOriginUrl(cpuArch, windows);
  if (id == QLatin1String("ghproxy"))
    return QStringLiteral("https://gh-proxy.org/") + origin;
  if (id == QLatin1String("ghfast"))
    return QStringLiteral("https://ghfast.top/") + origin;
  return origin;
}

QStringList LinuxFFmpegSetup::binarySourceIds(bool windows) {
  QStringList ids{QStringLiteral("github"), QStringLiteral("jellyfin"), QStringLiteral("ghproxy"),
                  QStringLiteral("ghfast")};
  if (windows)
    ids << QStringLiteral("gyan");
  return ids;
}

bool LinuxFFmpegSetup::sourceAvailable(const QString &source, bool windows, const QString &cpuArch) {
  const QString id = normalizedSourceId(source);
  if (id == QLatin1String("github") || id == QLatin1String("ghproxy") || id == QLatin1String("ghfast"))
    return true;
  if (id == QLatin1String("jellyfin"))
    return true;
  if (id == QLatin1String("gyan"))
    return windows && !binaryArchPart(cpuArch, windows).endsWith(QStringLiteral("arm64"));
  if (id == QLatin1String("winget"))
    return windows;
  if (id == QLatin1String("system") || id == QLatin1String("package") || id == QLatin1String("package-manager"))
    return !windows;
  return false;
}

QString LinuxFFmpegSetup::sourceTrack(const QString &source) {
  const QString id = normalizedSourceId(source);
  if (id == QLatin1String("winget"))
    return QStringLiteral("winget");
  if (id == QLatin1String("system") || id == QLatin1String("package") || id == QLatin1String("package-manager"))
    return QStringLiteral("system");
  return QStringLiteral("binary");
}

} // namespace FFChan
