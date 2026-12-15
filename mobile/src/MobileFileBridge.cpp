// FFChan Mobile — GPL-3.0-or-later
#include "MobileFileBridge.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>

#ifdef Q_OS_ANDROID
#include <QJniObject>
#else
#include <QDesktopServices>
#endif

MobileFileBridge::MobileFileBridge(QObject *parent) : QObject(parent) {}

void MobileFileBridge::setError(const QString &message) {
  if (m_lastError == message)
    return;
  m_lastError = message;
  emit errorChanged();
}

QString MobileFileBridge::sanitizeBaseName(const QString &name) {
  QString cleaned = name.trimmed();
  static const QRegularExpression unsafe(QStringLiteral("[\\\\/:*?\"<>|\\x00-\\x1f]"));
  cleaned.replace(unsafe, QStringLiteral("_"));
  cleaned = cleaned.simplified();
  if (cleaned.size() > 80)
    cleaned = cleaned.left(80);
  if (cleaned.isEmpty())
    cleaned = QStringLiteral("file");
  return cleaned;
}

QString MobileFileBridge::extensionForImageFormat(const QByteArray &format) {
  QString ext = QString::fromLatin1(format).trimmed().toLower();
  if (ext == QLatin1String("jpeg"))
    ext = QStringLiteral("jpg");
  if (ext == QLatin1String("svg"))
    return QString();
  return ext;
}

QString MobileFileBridge::importFile(const QUrl &url, const QString &kind) {
  setError(QString());
  if (!url.isValid()) {
    setError(QStringLiteral("无效的文件地址"));
    return {};
  }

  const QString localPath = url.isLocalFile() ? url.toLocalFile() : QString();
  if (!localPath.isEmpty() && QFileInfo::exists(localPath)) {
    QFile probe(localPath);
    if (probe.open(QIODevice::ReadOnly))
      return localPath;
  }

  const QString source = url.isLocalFile() ? url.toLocalFile() : url.toString();
  QFile in(source);
  if (!in.open(QIODevice::ReadOnly)) {
    setError(tr("Cannot read the selected file: %1").arg(in.errorString()));
    return {};
  }

  QFileInfo sourceInfo(source);
  QString displayName = sourceInfo.fileName();
  QString extension = sourceInfo.suffix().toLower();

  if (kind == QLatin1String("image")) {
    QImageReader reader(&in);
    const QByteArray format = reader.format();
    const QString sniffed = extensionForImageFormat(format);
    if (!sniffed.isEmpty())
      extension = sniffed;
    in.seek(0);
    if (extension.isEmpty()) {
      setError(QStringLiteral("无法识别图片格式"));
      return {};
    }
  } else if (kind == QLatin1String("video") && extension.isEmpty()) {
    // Android's DocumentsProvider often returns an opaque "msf:21" URI whose
    // display name has no suffix. Sniff the common containers so the UI and
    // suggested output names still look like the original media.
    const QByteArray head = in.read(24);
    in.seek(0);
    if (head.size() >= 12 && head.mid(4, 4) == "ftyp")
      extension = head.mid(8, 4) == "qt  " ? QStringLiteral("mov") : QStringLiteral("mp4");
    else if (head.startsWith("\x1A\x45\xDF\xA3"))
      extension = QStringLiteral("mkv");
    else if (head.startsWith("RIFF") && head.mid(8, 4) == "AVI ")
      extension = QStringLiteral("avi");
    else if (head.startsWith("FLV"))
      extension = QStringLiteral("flv");
    else if (!head.isEmpty() && head.at(0) == 0x47)
      extension = QStringLiteral("ts");
    else
      extension = QStringLiteral("video");
  } else if (extension.isEmpty()) {
    extension = QStringLiteral("video");
  }

  QString base = sourceInfo.completeBaseName();
  if (base.isEmpty())
    base = displayName;
  if (base.isEmpty())
    base = kind;
  base = sanitizeBaseName(base);

  const QString dirPath = QDir(QStandardPaths::writableLocation(QStandardPaths::CacheLocation))
                              .filePath(QStringLiteral("imports"));
  QDir dir(dirPath);
  if (!dir.exists() && !dir.mkpath(QStringLiteral("."))) {
    setError(tr("Cannot create the import directory"));
    return {};
  }

  const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss-zzz"));
  const QString importDir = dir.filePath(stamp);
  if (!QDir().mkpath(importDir)) {
    setError(tr("Cannot create the import directory"));
    return {};
  }
  const QString target = QDir(importDir).filePath(QStringLiteral("%1.%2").arg(base, extension));
  QSaveFile out(target);
  if (!out.open(QIODevice::WriteOnly)) {
    setError(tr("Cannot write the import file: %1").arg(out.errorString()));
    return {};
  }
  while (!in.atEnd()) {
    const QByteArray chunk = in.read(1024 * 1024);
    if (chunk.isEmpty() && in.error() != QFileDevice::NoError) {
      out.cancelWriting();
      setError(tr("Cannot read the selected file: %1").arg(in.errorString()));
      return {};
    }
    if (out.write(chunk) != chunk.size()) {
      out.cancelWriting();
      setError(tr("Cannot write the import file: %1").arg(out.errorString()));
      return {};
    }
  }
  if (!out.commit()) {
    setError(tr("Cannot write the import file: %1").arg(out.errorString()));
    return {};
  }
  return target;
}

QString MobileFileBridge::outputPath(const QString &inputPath, const QString &extension) {
  setError(QString());
  QString ext = extension.trimmed().toLower();
  if (ext.startsWith(QLatin1Char('.')))
    ext.remove(0, 1);
  static const QRegularExpression safeExt(QStringLiteral("^[a-z0-9]{1,8}$"));
  if (!safeExt.match(ext).hasMatch()) {
    setError(QStringLiteral("无效的输出格式"));
    return {};
  }

  QString base = QFileInfo(inputPath).completeBaseName();
  if (base.isEmpty())
    base = QStringLiteral("output");
  base = sanitizeBaseName(base);

  const QString dirPath = QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))
                              .filePath(QStringLiteral("outputs"));
  QDir dir(dirPath);
  if (!dir.exists() && !dir.mkpath(QStringLiteral("."))) {
    setError(tr("Cannot create the output directory"));
    return {};
  }

  const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss-zzz"));
  const QString outDir = dir.filePath(stamp);
  if (!QDir().mkpath(outDir)) {
    setError(tr("Cannot create the output directory"));
    return {};
  }
  QString target = QDir(outDir).filePath(QStringLiteral("%1-out.%2").arg(base, ext));
  int suffix = 2;
  while (QFileInfo::exists(target) && suffix < 10000) {
    target = QDir(outDir).filePath(QStringLiteral("%1-out-%2.%3").arg(base, QString::number(suffix++), ext));
  }
  return target;
}

QString MobileFileBridge::fileName(const QString &path) const {
  return QFileInfo(path).fileName();
}

QString MobileFileBridge::mimeTypeFor(const QString &path) const {
  const QString ext = QFileInfo(path).suffix().toLower();
  if (ext == QLatin1String("jpg") || ext == QLatin1String("jpeg"))
    return QStringLiteral("image/jpeg");
  if (ext == QLatin1String("png"))
    return QStringLiteral("image/png");
  if (ext == QLatin1String("webp"))
    return QStringLiteral("image/webp");
  if (ext == QLatin1String("gif"))
    return QStringLiteral("image/gif");
  if (ext == QLatin1String("bmp"))
    return QStringLiteral("image/bmp");
  if (ext == QLatin1String("avif"))
    return QStringLiteral("image/avif");
  if (ext == QLatin1String("mp4") || ext == QLatin1String("m4v"))
    return QStringLiteral("video/mp4");
  if (ext == QLatin1String("mkv"))
    return QStringLiteral("video/x-matroska");
  if (ext == QLatin1String("webm"))
    return QStringLiteral("video/webm");
  if (ext == QLatin1String("mov"))
    return QStringLiteral("video/quicktime");
  if (ext == QLatin1String("m4a"))
    return QStringLiteral("audio/mp4");
  if (ext == QLatin1String("mp3"))
    return QStringLiteral("audio/mpeg");
  return QStringLiteral("application/octet-stream");
}

bool MobileFileBridge::shareFile(const QString &path, const QString &mimeType) {
  setError(QString());
  if (!QFileInfo::exists(path)) {
    setError(tr("The output file does not exist"));
    return false;
  }
  const QString mime = mimeType.isEmpty() ? mimeTypeFor(path) : mimeType;

#ifdef Q_OS_ANDROID
  QJniObject activity = QJniObject::callStaticObjectMethod(
      "org/qtproject/qt/android/QtNative", "activity", "()Landroid/app/Activity;");
  if (!activity.isValid()) {
    setError(QStringLiteral("No Android activity"));
    return false;
  }
  QJniObject pathString = QJniObject::fromString(path);
  QJniObject mimeString = QJniObject::fromString(mime);
  QJniObject::callStaticMethod<void>(
      "com/ffchan/mobile/ShareHelper", "share", "(Landroid/app/Activity;Ljava/lang/String;Ljava/lang/String;)V",
      activity.object<jobject>(), pathString.object<jstring>(), mimeString.object<jstring>());
  return true;
#else
  return QDesktopServices::openUrl(QUrl::fromLocalFile(path));
#endif
}
