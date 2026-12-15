// FFChan Mobile — GPL-3.0-or-later
#include "MobileFileBridge.h"
#include "core/ThemeManager.h"
#include "core/Translator.h"
#include "services/FFmpegService.h"
#include "services/ImageService.h"
#include "services/TextCodecService.h"

#include <QColor>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QMetaObject>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQmlPropertyMap>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSettings>
#include <QVariant>

#ifdef Q_OS_ANDROID
#include <QJniObject>

namespace {
void applyAndroidSystemBars(const QColor &color, bool dark) {
  QJniObject activity = QJniObject::callStaticObjectMethod(
      "org/qtproject/qt/android/QtNative", "activity", "()Landroid/app/Activity;");
  if (!activity.isValid())
    return;
  QJniObject::callStaticMethod<void>(
      "com/ffchan/mobile/SystemBars", "apply", "(Landroid/app/Activity;IZ)V",
      activity.object<jobject>(), static_cast<jint>(color.rgb()), static_cast<jboolean>(dark));
}

// Qt's Android entry point extracts native libraries next to the APK's libs;
// the bundled FFmpeg/FFprobe executables live there under lib*.so names so the
// OS marks them executable. Android 10+ forbids executing writable app data.
QString androidNativeLibraryDir() {
  QJniObject activity = QJniObject::callStaticObjectMethod(
      "org/qtproject/qt/android/QtNative", "activity", "()Landroid/app/Activity;");
  if (!activity.isValid())
    return {};
  QJniObject appInfo = activity.callObjectMethod(
      "getApplicationInfo", "()Landroid/content/pm/ApplicationInfo;");
  if (!appInfo.isValid())
    return {};
  const QJniObject dir = appInfo.getObjectField("nativeLibraryDir", "Ljava/lang/String;");
  return dir.isValid() ? dir.toString() : QString();
}

void publishAndroidMediaTools() {
  const QString nativeDir = androidNativeLibraryDir();
  const auto publish = [nativeDir](const char *variable, const QString &library) {
    if (nativeDir.isEmpty())
      return;
    const QString path = QDir(nativeDir).filePath(library);
    if (QFileInfo::exists(path))
      qputenv(variable, path.toUtf8());
  };
  publish("FFCHAN_MOBILE_FFMPEG", QStringLiteral("libffmpeg.so"));
  publish("FFCHAN_MOBILE_FFPROBE", QStringLiteral("libffprobe.so"));
}
} // namespace
#endif

class BackFilter final : public QObject {
public:
  BackFilter(QQuickItem *target, QObject *parent) : QObject(parent), m_target(target) {}

protected:
  bool eventFilter(QObject *watched, QEvent *event) override {
    if (event->type() == QEvent::KeyPress && m_target) {
      auto *key = static_cast<QKeyEvent *>(event);
      if (key->key() == Qt::Key_Back) {
        QVariant handled;
        if (QMetaObject::invokeMethod(m_target, "handleBack", Q_RETURN_ARG(QVariant, handled)) && handled.toBool())
          return true;
      }
    }
    return QObject::eventFilter(watched, event);
  }

private:
  QQuickItem *m_target = nullptr;
};

int main(int argc, char *argv[]) {
  QQuickStyle::setStyle(QStringLiteral("Basic"));
  QGuiApplication app(argc, argv);
  QCoreApplication::setApplicationName(QStringLiteral("FFChan Mobile"));
  QCoreApplication::setOrganizationName(QStringLiteral("FFChan"));
  QGuiApplication::setApplicationDisplayName(QStringLiteral("FFChan Mobile"));

#ifdef Q_OS_ANDROID
  publishAndroidMediaTools();
#endif

  QSettings settings(QSettings::IniFormat, QSettings::UserScope, QStringLiteral("FFChan"),
                     QStringLiteral("FFChan Mobile"));
  const QString requestedLocale = settings.value(QStringLiteral("ui/locale")).toString();
  const QString locale = requestedLocale == QLatin1String("en") ? requestedLocale : QStringLiteral("zh_CN");
  QString requestedTheme = settings.value(QStringLiteral("ui/theme"), QStringLiteral("auto")).toString();
  if (requestedTheme != QLatin1String("auto") && requestedTheme != QLatin1String("light") &&
      requestedTheme != QLatin1String("dark"))
    requestedTheme = QStringLiteral("auto");

  FFChan::Translator translator;
  translator.setLocale(locale);
  FFChan::ThemeManager theme;
  theme.setMode(requestedTheme);
  theme.applyTheme();
  FFChan::TextCodecService textCodec;
  FFChan::ImageService imageService;
  FFChan::FFmpegService mediaService;
  MobileFileBridge fileBridge;

  QObject::connect(&translator, &FFChan::Translator::localeChanged, &app, [&settings, &translator]() {
    settings.setValue(QStringLiteral("ui/locale"), translator.locale());
  });
  QObject::connect(&theme, &FFChan::ThemeManager::modeChanged, &app, [&settings](const QString &mode) {
    settings.setValue(QStringLiteral("ui/theme"), mode);
  });

  QQmlPropertyMap mobileUi;
  mobileUi.insert(QStringLiteral("activePopup"), QVariant());
  QQmlApplicationEngine engine;
  engine.addImageProvider(QStringLiteral("imgpreview"), new FFChan::ImagePreviewProvider(&imageService));
  engine.rootContext()->setContextProperty(QStringLiteral("i18n"), &translator);
  engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
  engine.rootContext()->setContextProperty(QStringLiteral("textCodec"), &textCodec);
  engine.rootContext()->setContextProperty(QStringLiteral("imageService"), &imageService);
  engine.rootContext()->setContextProperty(QStringLiteral("mediaService"), &mediaService);
  engine.rootContext()->setContextProperty(QStringLiteral("fileBridge"), &fileBridge);
  engine.rootContext()->setContextProperty(QStringLiteral("mobileUi"), &mobileUi);
  engine.rootContext()->setContextProperty(QStringLiteral("appVersion"),
                                           QStringLiteral(FFCHAN_MOBILE_VERSION));

  engine.loadFromModule("FFChan.Mobile", "Main");
  if (engine.rootObjects().isEmpty())
    return 1;

#ifdef Q_OS_ANDROID
  const auto applySystemBars = [&theme]() {
    applyAndroidSystemBars(theme.canvasColor(), theme.isDark());
  };
  applySystemBars();
  QObject::connect(&theme, &FFChan::ThemeManager::themeChanged, &app, applySystemBars);
#endif

  if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst())) {
    if (auto *root = window->findChild<QQuickItem *>(QStringLiteral("appRoot")))
      window->installEventFilter(new BackFilter(root, window));
  }

  return app.exec();
}
