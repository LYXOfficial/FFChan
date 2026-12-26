#include "app/Loader.h"
#include "core/AppPaths.h"
#include "core/shell/ShellCli.h"
#include <QApplication>
#include <QByteArray>
#include <QDir>
#include <QFileOpenEvent>
#include <QFont>
#include <QIcon>
#include <QLockFile>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSettings>
#include <QtGlobal>
#include <cstdlib>

#ifdef Q_OS_WIN
#include <windows.h>
#include <shobjidl.h>
#endif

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
  if (qEnvironmentVariableIsEmpty("QT_QUICK_FLICKABLE_WHEEL_DECELERATION"))
    qputenv("QT_QUICK_FLICKABLE_WHEEL_DECELERATION", "7500");
#ifdef Q_OS_LINUX
  // Hook up the desktop platform theme so system accent color / dark mode are readable.
  if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORMTHEME")) {
    const QByteArray de = qgetenv("XDG_CURRENT_DESKTOP").toLower();
    qputenv("QT_QPA_PLATFORMTHEME", de.contains("kde") ? "kde" : "xdgdesktopportal");
  }
#endif
  QQuickStyle::setStyle(QStringLiteral("Basic"));

  FFChanApplication app(argc, argv);
  if (QApplication::wheelScrollLines() < 4)
    QApplication::setWheelScrollLines(4);
  QCoreApplication::setApplicationName("FFChan");
  QGuiApplication::setApplicationDisplayName(QStringLiteral("FFChan"));
  QCoreApplication::setOrganizationName("FFChan");
  QGuiApplication::setDesktopFileName(QStringLiteral("ffchan"));

#ifdef Q_OS_WIN
  {
    // Windows Action Center falls back to the executable filename ("FFChan.exe")
    // for tray notifications unless the process carries an explicit AppUserModelID
    // with a DisplayName registered under HKCU.
    constexpr wchar_t kAppUserModelId[] = L"Ariasaka.FFChan";
    QSettings aumidReg(QStringLiteral("HKEY_CURRENT_USER\\Software\\Classes\\AppUserModelId\\Ariasaka.FFChan"),
                       QSettings::NativeFormat);
    aumidReg.setValue(QStringLiteral("DisplayName"), QStringLiteral("FFChan"));
    aumidReg.setValue(QStringLiteral("IconUri"), QDir::toNativeSeparators(QCoreApplication::applicationFilePath()));
    SetCurrentProcessExplicitAppUserModelID(kAppUserModelId);
  }
#endif

  // Note: QIcon uses Qt resource path ":/icon.png" (not "qrc:/icon.png")
  app.setWindowIcon(QIcon(QStringLiteral(":/icon.png")));

#ifdef Q_OS_WIN
  // Qt Quick's default QtTextRendering (SDF) looks blurry on CJK and small
  // Latin text, while NativeTextRendering snaps stems to integer pixels on
  // fractional DPR displays (producing uneven thick/thin strokes).
  // CurveTextRendering (Qt 6.7+) renders glyph outlines cleanly on the GPU.
#if QT_VERSION >= QT_VERSION_CHECK(6, 7, 0)
  QQuickWindow::setTextRenderType(QQuickWindow::CurveTextRendering);
#else
  QQuickWindow::setTextRenderType(QQuickWindow::NativeTextRendering);
#endif
  // Keep Microsoft YaHei UI first so controls reading only Qt.application.font.family
  // (dropping the rest of setFamilies()) never fall back to SimSun for CJK text.
  QFont defaultFont;
  defaultFont.setFamilies({QStringLiteral("Microsoft YaHei UI"), QStringLiteral("Segoe UI"),
                           QStringLiteral("Microsoft YaHei"), QStringLiteral("Arial")});
  defaultFont.setStyleHint(QFont::SansSerif);
  defaultFont.setHintingPreference(QFont::PreferNoHinting);
  QFont::insertSubstitutions(QStringLiteral("Segoe UI"),
                             {QStringLiteral("Microsoft YaHei UI"), QStringLiteral("Microsoft YaHei")});
  QFont::insertSubstitutions(QStringLiteral("sans-serif"),
                             {QStringLiteral("Microsoft YaHei UI"), QStringLiteral("Segoe UI"),
                              QStringLiteral("Microsoft YaHei"), QStringLiteral("Arial")});
  QFont::insertSubstitutions(QStringLiteral("monospace"),
                             {QStringLiteral("Cascadia Mono"), QStringLiteral("Consolas"),
                              QStringLiteral("Microsoft YaHei UI"), QStringLiteral("Microsoft YaHei"),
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
