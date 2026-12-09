#include "app/Loader.h"
#include "core/AppPaths.h"
#include "core/shell/ShellCli.h"
#include <QApplication>
#include <QByteArray>
#include <QFileOpenEvent>
#include <QFont>
#include <QIcon>
#include <QLockFile>
#include <QQuickStyle>
#include <QQuickWindow>
#include <cstdlib>

namespace {

// macOS has no argv hand-off for files: Finder double-click, Dock drops and
// "Open With" arrive as QFileOpenEvent on the running process (Qt's Cocoa
// integration posts them to QApplication::event). Forward them to the shell;
// on every other platform Qt never sends this event, so the override stays
// inert there.
class FFChanApplication final : public QApplication {
public:
  FFChanApplication(int &argc, char **argv) : QApplication(argc, argv) {}

  bool event(QEvent *event) override {
    if (event->type() == QEvent::FileOpen) {
      const auto *open = static_cast<QFileOpenEvent *>(event);
      const QString file = open->file();
      if (!file.isEmpty()) {
        FFChan::dispatchFileOpen({file});
        return true;
      }
    }
    return QApplication::event(event);
  }
};

} // namespace

int main(int argc, char *argv[]) {
#ifdef Q_OS_LINUX
  // Hook up the desktop platform theme so system accent color / dark mode are readable.
  if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORMTHEME")) {
    const QByteArray de = qgetenv("XDG_CURRENT_DESKTOP").toLower();
    qputenv("QT_QPA_PLATFORMTHEME", de.contains("kde") ? "kde" : "xdgdesktopportal");
  }
#endif
  QQuickStyle::setStyle(QStringLiteral("Basic"));

  FFChanApplication app(argc, argv);
  QCoreApplication::setApplicationName("FFChan");
  QCoreApplication::setOrganizationName("FFChan");
  QGuiApplication::setDesktopFileName(QStringLiteral("ffchan"));

  // Note: QIcon uses Qt resource path ":/icon.png" (not "qrc:/icon.png")
  app.setWindowIcon(QIcon(QStringLiteral(":/icon.png")));

#ifdef Q_OS_WIN
  // Qt Quick defaults to SDF (QtTextRendering), which renders blurry/uneven CJK
  // and small Latin glyphs on Windows displays. Use DirectWrite native rendering.
  QQuickWindow::setTextRenderType(QQuickWindow::NativeTextRendering);
  QFont defaultFont({"Segoe UI", "Microsoft YaHei UI", "Microsoft YaHei", "Arial", "sans-serif"});
  QFont::insertSubstitutions(QStringLiteral("monospace"), {QStringLiteral("Cascadia Mono"), QStringLiteral("Consolas"),
                                                           QStringLiteral("Courier New")});
#else
  QFont defaultFont(
      {"PingFang SC", "Noto Sans", "Noto Sans SC", "Microsoft YaHei", "Segoe UI", "Arial", "Helvetica", "sans-serif"});
#endif
  app.setFont(defaultFont);

  // Single-instance guard (skip in offscreen smoke tests or when explicitly overridden).
  // The lock lives in a fixed per-user runtime directory (system temp), never in
  // the portable data directory: launch folders and read-only installs stay
  // clean. Its file name still encodes the data directory, so portable copies
  // with different FFCHAN_CONFIG_DIR may run side by side.
  const bool enforceSingleInstance = qEnvironmentVariable("QT_QPA_PLATFORM") != QLatin1String("offscreen") &&
                                     !qEnvironmentVariableIsSet("FFCHAN_ALLOW_MULTI_INSTANCE");
  QLockFile instanceLock(FFChan::AppPaths::instanceLockPath());
  // 30s is long enough that a live instance is never considered stale, but a
  // crashed process cannot leave a lock that blocks every future launch.
  instanceLock.setStaleLockTime(30000);

  // Files / quick action from the command line (Explorer context menu,
  // "open with", autostart's --tray).
  const FFChan::ShellCli::Request request = FFChan::ShellCli::parseCommandLine(QCoreApplication::arguments());

  if (enforceSingleInstance && !instanceLock.tryLock(100)) {
    // Second launch: hand the request to the running instance. A plain launch
    // additionally shows the "already running" dialog so a duplicate launch
    // never vanishes silently; a launch with files is answered by the running
    // instance opening them in front of the user, so the dialog is skipped.
    const bool delivered = FFChan::requestRunningInstance(request);
    if (request.files.isEmpty() || !delivered)
      return FFChan::runSingleInstanceDialog();
    return 0;
  }

  return FFChan::initializeAndRunEngine(request);
}
