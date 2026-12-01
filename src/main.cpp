#include "app/Loader.h"
#include <QApplication>
#include <QFont>
#include <QIcon>
#include <QQuickStyle>

int main(int argc, char *argv[]) {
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
