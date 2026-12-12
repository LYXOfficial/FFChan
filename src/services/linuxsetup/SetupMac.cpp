// macOS setup track: Homebrew detection / one-click install, static FFmpeg and
// Pandoc bundles unpacked into the data directory, and the LibreOffice install
// options (Homebrew cask, DMG page, paid App Store build).
//
// Everything here is macOS-only; the other platforms keep their own
// package-manager tracks in SetupDistro/SetupInstall/SetupWinget. The class is
// shared because the wizard and the FFmpeg dialog already bind to
// `linuxFFmpegSetup` and its installing/status/log properties.

#include "services/LinuxFFmpegSetup.h"

#include "app/Settings.h"
#include "core/AppPaths.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>

namespace FFChan {

namespace {

QString firstExisting(const QStringList &paths) {
  for (const QString &path : paths) {
    const QFileInfo info(path);
    if (info.exists() && info.isFile())
      return info.absoluteFilePath();
  }
  return QString();
}

QString macBrewPath() {
  return firstExisting({QStringLiteral("/opt/homebrew/bin/brew"), QStringLiteral("/usr/local/bin/brew"),
                        QStandardPaths::findExecutable(QStringLiteral("brew"))});
}

QString macSofficePath() {
  const QString home = QDir::homePath();
  return firstExisting({QStringLiteral("/Applications/LibreOffice.app/Contents/MacOS/soffice"),
                        QDir(home).filePath(QStringLiteral("Applications/LibreOffice.app/Contents/MacOS/soffice")),
                        QStringLiteral("/opt/homebrew/bin/soffice"),
                        QStringLiteral("/usr/local/bin/soffice"),
                        QStandardPaths::findExecutable(QStringLiteral("soffice"))});
}

// First output line of `<binary> <args>`, or empty when it does not run.
QString versionLine(const QString &binary, const QStringList &args) {
  if (binary.isEmpty())
    return QString();
  QProcess proc;
  proc.start(binary, args);
  if (!proc.waitForFinished(4000))
    return QString();
  return QString::fromUtf8(proc.readAllStandardOutput()).section(QLatin1Char('\n'), 0, 0).trimmed();
}

// Runs a shell command inside Terminal: a GUI process cannot answer the admin
// password prompt Homebrew needs, and the user gets to watch the progress.
bool runInTerminal(const QString &command, QString *error) {
  QString escaped = command;
  escaped.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
  escaped.replace(QLatin1Char('"'), QStringLiteral("\\\""));
  const QString script = QStringLiteral("tell application \"Terminal\" to do script \"%1\"\n"
                                        "tell application \"Terminal\" to activate").arg(escaped);
  QProcess proc;
  proc.start(QStringLiteral("/usr/bin/osascript"), {QStringLiteral("-e"), script});
  if (!proc.waitForFinished(8000) || proc.exitCode() != 0) {
    if (error)
      *error = QString::fromUtf8(proc.readAllStandardError()).trimmed();
    return false;
  }
  return true;
}

// Static FFmpeg + ffprobe pair, unpacked into the target directory. The last
// line ("OK <path>") is what the callback records in the settings.
const char *kFfmpegScript = R"BASH(
set -e
dest="$1"
tmp=$(mktemp -d)
curl -fsSL --retry 2 -o "$tmp/ffmpeg.gz" https://github.com/eugeneware/ffmpeg-static/releases/latest/download/ffmpeg-darwin-x64.gz
curl -fsSL --retry 2 -o "$tmp/ffprobe.gz" https://github.com/eugeneware/ffmpeg-static/releases/latest/download/ffprobe-darwin-x64.gz
gunzip -f "$tmp/ffmpeg.gz" "$tmp/ffprobe.gz"
mkdir -p "$dest"
mv "$tmp/ffmpeg" "$tmp/ffprobe" "$dest"/
chmod +x "$dest/ffmpeg" "$dest/ffprobe"
xattr -cr "$dest/ffmpeg" "$dest/ffprobe" 2>/dev/null || true
rm -rf "$tmp"
echo "OK $dest/ffmpeg"
)BASH";

// Pandoc release asset for the host architecture, via the GitHub API because
// the asset name carries the version.
const char *kPandocScript = R"BASH(
set -e
dest="$1"
tmp=$(mktemp -d)
api=https://api.github.com/repos/jgm/pandoc/releases/latest
json=$(curl -fsSL "$api")
url=$(printf '%s' "$json" | grep -o 'https://[^"]*x86_64-macOS.zip' | head -1)
if [ -z "$url" ]; then
  url=$(printf '%s' "$json" | grep -o 'https://[^"]*arm64-macOS.zip' | head -1)
fi
if [ -z "$url" ]; then
  echo "no macOS archive in the latest pandoc release" >&2
  exit 1
fi
curl -fsSL --retry 2 -o "$tmp/pandoc.zip" "$url"
ditto -x -k "$tmp/pandoc.zip" "$tmp/x"
bin=$(find "$tmp/x" -name pandoc -type f -perm +111 | head -1)
mkdir -p "$dest"
mv "$bin" "$dest/pandoc"
chmod +x "$dest/pandoc"
xattr -cr "$dest/pandoc" 2>/dev/null || true
rm -rf "$tmp"
echo "OK $dest/pandoc"
)BASH";

const QString kTerminalLogHint = QStringLiteral("已在终端中开始安装，完成后回到 FFChan 点「重新扫描」。");

} // namespace

QVariantMap LinuxFFmpegSetup::macEnvironment() const {
  QVariantMap info;
  const QString brew = macBrewPath();
  const QString pandoc = firstExisting({getSetting(QStringLiteral("doc/pandoc-path")),
                                        QDir(AppPaths::dataDirectory()).filePath(QStringLiteral("pandoc/pandoc")),
                                        QStringLiteral("/opt/homebrew/bin/pandoc"),
                                        QStringLiteral("/usr/local/bin/pandoc"),
                                        QStandardPaths::findExecutable(QStringLiteral("pandoc"))});

  info[QStringLiteral("platform")] = QStringLiteral("macos");
  info[QStringLiteral("hasBrew")] = !brew.isEmpty();
  info[QStringLiteral("brewPath")] = brew;
  info[QStringLiteral("brewVersion")] = versionLine(brew, {QStringLiteral("--version")});
  const QString ffmpeg = firstExisting(
      {getSetting(QStringLiteral("ffmpeg-path")),
       QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("../Resources/ffmpeg/ffmpeg")),
       QStringLiteral("/opt/homebrew/bin/ffmpeg"), QStringLiteral("/usr/local/bin/ffmpeg"),
       QStandardPaths::findExecutable(QStringLiteral("ffmpeg"))});
  info[QStringLiteral("hasFfmpeg")] = !ffmpeg.isEmpty();
  info[QStringLiteral("ffmpegPath")] = ffmpeg;
  info[QStringLiteral("ffmpegVersion")] = versionLine(ffmpeg, {QStringLiteral("-version")});
  info[QStringLiteral("hasPandoc")] = !pandoc.isEmpty();
  info[QStringLiteral("pandocPath")] = pandoc;
  info[QStringLiteral("pandocVersion")] = versionLine(pandoc, {QStringLiteral("--version")});
  const QString soffice = macSofficePath();
  info[QStringLiteral("hasLibreOffice")] = !soffice.isEmpty();
  info[QStringLiteral("libreOfficePath")] = soffice;
  info[QStringLiteral("dataDir")] = AppPaths::dataDirectory();

  // Same information the Linux / Windows dialogs show: the exact command the
  // package manager would run and where the unpacked bundle lands, so the macOS
  // card is not a blank "install" button by comparison.
  const QString dataDir = AppPaths::dataDirectory();
  info[QStringLiteral("ffmpegCommand")] =
      brew.isEmpty() ? QStringLiteral("brew install ffmpeg") : QStringLiteral("brew install ffmpeg");
  info[QStringLiteral("pandocCommand")] = QStringLiteral("brew install pandoc");
  info[QStringLiteral("libreOfficeCommand")] = QStringLiteral("brew install --cask libreoffice");
  info[QStringLiteral("ffmpegBundlePath")] = QDir(dataDir).filePath(QStringLiteral("ffmpeg/ffmpeg"));
  info[QStringLiteral("pandocBundlePath")] = QDir(dataDir).filePath(QStringLiteral("pandoc/pandoc"));
  info[QStringLiteral("downloadPath")] = QDir(QDir::homePath()).filePath(QStringLiteral("Downloads"));
  return info;
}

bool LinuxFFmpegSetup::macInstallHomebrew() {
  if (!macBrewPath().isEmpty()) {
    setInstallStatus(QStringLiteral("Homebrew 已安装"));
    return false;
  }
  const QString command =
      QStringLiteral("/bin/bash -c \"$(curl -fsSL https://raw.githubusercontent.com/Homebrew/install/HEAD/install.sh)\"");
  QString error;
  if (!runInTerminal(command, &error)) {
    appendLog(error);
    setInstallStatus(QStringLiteral("无法启动终端"));
    emit installFinished(false, error);
    return false;
  }
  appendLog(kTerminalLogHint);
  setInstallStatus(QStringLiteral("终端安装中"));
  emit installFinished(true, QStringLiteral("terminal"));
  return true;
}

bool LinuxFFmpegSetup::macInstallBinary(const QString &kind) {
  if (m_installProc)
    return false;
  const char *script = nullptr;
  if (kind == QStringLiteral("ffmpeg"))
    script = kFfmpegScript;
  else if (kind == QStringLiteral("pandoc"))
    script = kPandocScript;
  else
    return false;

  const QString target = QDir(AppPaths::dataDirectory()).filePath(kind);
  QDir().mkpath(target);

  m_installProc = new QProcess(this);
  m_installProc->setProcessChannelMode(QProcess::MergedChannels);
  connect(m_installProc, &QProcess::readyReadStandardOutput, this,
          [this] { appendLog(QString::fromLocal8Bit(m_installProc->readAllStandardOutput())); });
  connect(m_installProc, &QProcess::finished, this, [this, kind](int code, QProcess::ExitStatus status) {
    QProcess *proc = m_installProc;
    m_installProc = nullptr;
    const QString out = QString::fromLocal8Bit(proc->readAllStandardOutput());
    proc->deleteLater();
    QString finalPath;
    for (const QString &line : out.split(QLatin1Char('\n'))) {
      if (line.startsWith(QLatin1String("OK ")))
        finalPath = line.mid(3).trimmed();
    }
    const bool ok = status == QProcess::NormalExit && code == 0 && !finalPath.isEmpty();
    if (ok && kind == QStringLiteral("ffmpeg")) {
      setSetting(QStringLiteral("ffmpeg-path"), finalPath);
      setSetting(QStringLiteral("ffmpeg/user-choice"), true);
    } else if (ok && kind == QStringLiteral("pandoc")) {
      setSetting(QStringLiteral("doc/pandoc-path"), finalPath);
    }
    const bool visibleFailure = !ok && !m_cancelRequested;
    setInstallStatus(ok ? QStringLiteral("已完成") : QStringLiteral("下载失败"));
    setInstalling(false);
    if (visibleFailure)
      appendLog(QStringLiteral("安装失败，详情见上方输出。"));
    emit installFinished(ok, finalPath);
  });
  setInstalling(true);
  setInstallStatus(QStringLiteral("正在下载并解包"));
  appendLog(QStringLiteral("目标目录: ") + target);
  m_installProc->start(QStringLiteral("/bin/bash"), {QStringLiteral("-c"), QString::fromLatin1(script),
                                                     QStringLiteral("ffchan"), target});
  return true;
}

bool LinuxFFmpegSetup::macRunCommand(const QString &command) {
  const QString trimmed = command.trimmed();
  if (trimmed.isEmpty())
    return false;
  QString error;
  if (!runInTerminal(trimmed, &error)) {
    appendLog(error);
    return false;
  }
  appendLog(kTerminalLogHint);
  return true;
}

void LinuxFFmpegSetup::macOpenLibreOfficeDownloadPage() {
  // The "下载 DMG" button always goes to the browser; only "用 brew 安装" runs
  // the cask in Terminal (both used to call macInstallLibreOffice(), so with
  // Homebrew present the DMG button silently started a brew install instead).
  QProcess::startDetached(QStringLiteral("/usr/bin/open"),
                          {QStringLiteral("https://www.libreoffice.org/download/download-libreoffice/")});
}

bool LinuxFFmpegSetup::macInstallLibreOffice() {
  if (!macBrewPath().isEmpty()) {
    QString error;
    if (!runInTerminal(QStringLiteral("brew install --cask libreoffice"), &error)) {
      appendLog(error);
      return false;
    }
    appendLog(kTerminalLogHint);
    return true;
  }
  // No Homebrew: the browser takes the DMG, the user drags it into
  // /Applications; the wizard also offers the paid App Store build.
  QProcess::startDetached(QStringLiteral("/usr/bin/open"),
                          {QStringLiteral("https://www.libreoffice.org/download/download-libreoffice/")});
  return false;
}

QString LinuxFFmpegSetup::macDataDirectory() const { return AppPaths::dataDirectory(); }

void LinuxFFmpegSetup::macOpenLibreOfficeStore() {
  // LibreOffice Vanilla on the Mac App Store (paid build by Collabora); the
  // free DMG stays the alternative.
  QProcess::startDetached(QStringLiteral("/usr/bin/open"),
                          {QStringLiteral("macappstore://apps.apple.com/app/id921923693")});
}

} // namespace FFChan
