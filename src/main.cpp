#include "app/Loader.h"
#include <QApplication>
#include <QFont>
#include <QIcon>
#include <QQuickStyle>
#include <QByteArray>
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

  QFont defaultFont({"PingFang SC", "Noto Sans", "Noto Sans SC", "Microsoft YaHei", "Segoe UI", "Arial", "Helvetica", "sans-serif"});
  app.setFont(defaultFont);

  return FFChan::initializeAndRunEngine();
}
