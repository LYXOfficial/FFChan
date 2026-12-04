#include "app/Loader.h"
#include "core/AppPaths.h"
#include <QApplication>
#include <QByteArray>
#include <QDir>
#include <QFileInfo>
#include <QFont>
#include <QIcon>
#include <QLockFile>
#include <QQuickStyle>
#include <QQuickWindow>
#include <cstdlib>

int main(int argc, char *argv[]) {
#ifdef Q_OS_LINUX
  // Hook up the desktop platform theme so system accent color / dark mode are readable.
  if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORMTHEME")) {
    const QByteArray de = qgetenv("XDG_CURRENT_DESKTOP").toLower();
    qputenv("QT_QPA_PLATFORMTHEME", de.contains("kde") ? "kde" : "xdgdesktopportal");
  }
#endif
  QQuickStyle::setStyle(QStringLiteral("Basic"));

  QApplication app(argc, argv);
  QCoreApplication::setApplicationName("FFChan");
  QCoreApplication::setOrganizationName("FFChan");
  QGuiApplication::setDesktopFileName(QStringLiteral("ffchan"));

  // Note: QIcon uses Qt resource path ":/icon.png" (not "qrc:/icon.png")
  app.setWindowIcon(QIcon(QStringLiteral(":/icon.png")));

#ifdef Q_OS_WIN
  // Qt Quick defaults to SDF (QtTextRendering), which renders blurry/uneven CJK
  // and small Latin glyphs on Windows displays. Use DirectWrite native rendering.
  QQuickWindow::setTextRenderType(QQuickWindow::NativeTextRendering);
  QFont defaultFont(
      {"Segoe UI", "Microsoft YaHei UI", "Microsoft YaHei", "Arial", "sans-serif"});
  QFont::insertSubstitutions(QStringLiteral("monospace"),
                             {QStringLiteral("Cascadia Mono"), QStringLiteral("Consolas"),
                              QStringLiteral("Courier New")});
#else
  QFont defaultFont(
      {"PingFang SC", "Noto Sans", "Noto Sans SC", "Microsoft YaHei", "Segoe UI", "Arial", "Helvetica", "sans-serif"});
#endif
  app.setFont(defaultFont);

  // Single-instance guard (skip in offscreen smoke tests or when explicitly overridden).
  // The lock is scoped per data directory so portable copies with different
  // FFCHAN_CONFIG_DIR may run side by side.
  const bool enforceSingleInstance = qEnvironmentVariable("QT_QPA_PLATFORM") != QLatin1String("offscreen") &&
                                     !qEnvironmentVariableIsSet("FFCHAN_ALLOW_MULTI_INSTANCE");
  const QString dataDir = FFChan::AppPaths::dataDirectory();
  // Keep the lock out of QDir::temp(): two launchers with different TMPDIR
  // values (shell vs. systemd PrivateTmp) would otherwise take different locks
  // and open two windows. The data directory is already the per-copy namespace;
  // fall back to the system temp dir only when it is not writable.
  QString lockDir = dataDir;
  if (!QFileInfo(lockDir).isWritable())
    lockDir = QDir::tempPath();
  QLockFile instanceLock(
      QDir(lockDir).filePath(QStringLiteral("ffchan_instance_%1.lock").arg(static_cast<qulonglong>(qHash(dataDir)))));
  // 30s is long enough that a live instance is never considered stale, but a
  // crashed process cannot leave a lock that blocks every future launch.
  instanceLock.setStaleLockTime(30000);
  if (enforceSingleInstance && !instanceLock.tryLock(100)) {
    // Second launch: raise the window of the running instance AND still show the
    // informational dialog, so a duplicate launch never vanishes silently - the
    // user gets an explicit "already running" reminder and the old window in front.
    FFChan::activateRunningInstance();
    return FFChan::runSingleInstanceDialog();
  }

  return FFChan::initializeAndRunEngine();
}
