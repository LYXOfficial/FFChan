#include "core/Localization.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutex>
#include <QMutexLocker>

namespace FFChan {

namespace {

QMutex g_mutex;
QString g_locale;
QString g_catalogueLocale;
QHash<QString, QString> g_catalogue;

QString catalogueLanguage(const QString &locale) {
  const QString normalized = locale.trimmed().toLower();
  if (normalized.isEmpty())
    return QString();
  QString language = normalized.section(QLatin1Char('_'), 0, 0);
  if (language == QLatin1String("zh"))
    return QString(); // Chinese is the source language
  return language;
}

QStringList catalogueCandidates(const QString &language) {
  const QString fileName = QStringLiteral("services_%1.json").arg(language);
  QStringList candidates;
  candidates << QStringLiteral(":/translations/%1").arg(fileName);
  const QString overrideDir = qEnvironmentVariable("FFCHAN_TRANSLATION_DIR").trimmed();
  if (!overrideDir.isEmpty())
    candidates << QDir(overrideDir).filePath(fileName);
  if (QCoreApplication::instance()) {
    const QString appDir = QCoreApplication::applicationDirPath();
    candidates << QDir(appDir).filePath(QStringLiteral("translations/%1").arg(fileName));
    candidates << QDir(appDir).filePath(fileName);
  }
  candidates << QDir(QDir::currentPath()).filePath(QStringLiteral("translations/%1").arg(fileName));
  candidates << QDir(QDir::currentPath()).filePath(fileName);
  return candidates;
}

QHash<QString, QString> loadCatalogue(const QString &language) {
  QHash<QString, QString> catalogue;
  if (language.isEmpty())
    return catalogue;
  for (const QString &path : catalogueCandidates(language)) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
      continue;
    const QByteArray raw = file.readAll();
    file.close();
    QJsonParseError error{};
    const QJsonDocument doc = QJsonDocument::fromJson(raw, &error);
    if (error.error != QJsonParseError::NoError || !doc.isObject())
      continue;
    const QJsonObject object = doc.object();
    catalogue.reserve(object.size());
    for (auto it = object.constBegin(); it != object.constEnd(); ++it) {
      if (it.value().isString())
        catalogue.insert(it.key(), it.value().toString());
    }
    if (!catalogue.isEmpty())
      return catalogue;
  }
  return catalogue;
}

} // namespace

void setInterfaceLanguage(const QString &locale) {
  QMutexLocker locker(&g_mutex);
  g_locale = locale.trimmed();
  // The catalogue is loaded lazily on the first lookup; dropping the cached
  // locale here makes the next lookup reload it for the new language.
  g_catalogueLocale.clear();
}

QString interfaceLanguage() {
  QMutexLocker locker(&g_mutex);
  return g_locale;
}

QString localizeText(const QString &source) {
  if (source.isEmpty())
    return source;
  QMutexLocker locker(&g_mutex);
  const QString language = catalogueLanguage(g_locale);
  if (language.isEmpty())
    return source;
  if (g_catalogueLocale != language) {
    g_catalogue = loadCatalogue(language);
    g_catalogueLocale = language;
  }
  return g_catalogue.value(source, source);
}

} // namespace FFChan
