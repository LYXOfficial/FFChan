#include "Sysfetch.h"
#include "app/Settings.h"
#include "core/AppPaths.h"
#include <QCoreApplication>
#include <QDateTime>
#include <QGuiApplication>
#include <QMutex>
#include <QPalette>
#include <QProcessEnvironment>
#include <QProcess>
#include <QFileInfo>
#include <QDir>
#include <QStandardPaths>
#include <QLocale>
#include <QDirIterator>
#include <QDebug>
#include <QFile>
#include <QHash>
#include <QRegularExpression>
#include <QSet>
#include <QStyleHints>
#include <QFileDialog>
#include <QClipboard>
#include <QDesktopServices>
#include <QUrl>

#ifdef Q_OS_WIN
#include <windows.h>
#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>
#endif

namespace FFChan {

QString Sysfetch::openFile(const QString &filter) const {
  QString start = QStandardPaths::writableLocation(QStandardPaths::HomeLocation);
  return QFileDialog::getOpenFileName(nullptr, QString(), start, filter);
}

QString Sysfetch::openFile(const QString &filter, const QString &title) const {
  QString start = QStandardPaths::writableLocation(QStandardPaths::HomeLocation);
  return QFileDialog::getOpenFileName(nullptr, title, start, filter);
}

QString Sysfetch::openFile(const QString &filter, const QString &title, const QString &defaultPath) const {
  QString start = defaultPath.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::HomeLocation) : defaultPath;
  return QFileDialog::getOpenFileName(nullptr, title, start, filter);
}

QStringList Sysfetch::openFiles(const QString &filter, const QString &title, const QString &defaultPath) const {
  QString start = defaultPath.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::HomeLocation) : defaultPath;
  return QFileDialog::getOpenFileNames(nullptr, title, start, filter);
}

QString Sysfetch::openFolder(const QString &filter) const {
  Q_UNUSED(filter);
  QString start = QStandardPaths::writableLocation(QStandardPaths::HomeLocation);
  return QFileDialog::getExistingDirectory(nullptr, QString(), start);
}

QString Sysfetch::openFolder(const QString &filter, const QString &title) const {
  Q_UNUSED(filter);
  QString start = QStandardPaths::writableLocation(QStandardPaths::HomeLocation);
  return QFileDialog::getExistingDirectory(nullptr, title, start);
}

QString Sysfetch::openFolder(const QString &filter, const QString &title, const QString &defaultPath) const {
  Q_UNUSED(filter);
  QString start = defaultPath.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::HomeLocation) : defaultPath;
  return QFileDialog::getExistingDirectory(nullptr, title, start);
}

QString Sysfetch::saveFile(const QString &filter, const QString &title, const QString &defaultPath) const {
  QString start = defaultPath.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::HomeLocation) : defaultPath;
  return QFileDialog::getSaveFileName(nullptr, title, start, filter);
}

QString Sysfetch::picturesDir() const {
  QString dir = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
  if (dir.isEmpty())
    dir = QStandardPaths::writableLocation(QStandardPaths::HomeLocation);
  return dir;
}

QString Sysfetch::urlToLocalPath(const QUrl &url) const {
  if (url.isLocalFile()) {
    return QDir::fromNativeSeparators(url.toLocalFile());
  }
  const QString s = url.toString();
  if (s.startsWith(QStringLiteral("file://"))) {
    return QDir::fromNativeSeparators(QUrl(s).toLocalFile());
  }
  return QDir::fromNativeSeparators(s);
}

QStringList Sysfetch::localPathsFromUrls(const QVariantList &urls) const {
  QStringList out;
  QSet<QString> seen;
  for (const QVariant &entry : urls) {
    // Qt 6.8 QML's sequence-to-QVariantList conversion can wrap each element of
    // DropArea.urls (QList<QUrl>) in an outer QVariant whose metaType is
    // QMetaType::QVariant. Unwrap nested QVariants before inspecting the value.
    QVariant unwrapped = entry;
    for (int depth = 0; depth < 4 && unwrapped.metaType().id() == QMetaType::QVariant; ++depth) {
      const auto *inner = static_cast<const QVariant *>(unwrapped.constData());
      if (!inner)
        break;
      unwrapped = *inner;
    }

    QString path;
    if (unwrapped.metaType().id() == QMetaType::QUrl) {
      const QUrl url = unwrapped.toUrl();
      if (url.isEmpty())
        continue;
      path = urlToLocalPath(url);
    } else if (unwrapped.metaType().id() == QMetaType::QString) {
      const QString s = unwrapped.toString();
      if (s.startsWith(QLatin1String("file://"), Qt::CaseInsensitive))
        path = urlToLocalPath(QUrl(s));
      else
        path = QDir::fromNativeSeparators(s);
    } else if (unwrapped.canConvert<QUrl>()) {
      const QUrl url = unwrapped.toUrl();
      if (url.isEmpty() && !unwrapped.canConvert<QString>())
        continue;
      path = urlToLocalPath(url);
    } else if (unwrapped.canConvert<QString>()) {
      const QString s = unwrapped.toString();
      if (s.startsWith(QLatin1String("file://"), Qt::CaseInsensitive))
        path = urlToLocalPath(QUrl(s));
      else
        path = QDir::fromNativeSeparators(s);
    }
    path = path.trimmed();
    if (path.isEmpty() || seen.contains(path))
      continue;
    seen.insert(path);
    out << path;
  }
  return out;
}

QUrl Sysfetch::localPathToUrl(const QString &path) const {
  if (path.isEmpty())
    return QUrl();
  return QUrl::fromLocalFile(QDir::fromNativeSeparators(path));
}

QString Sysfetch::fileName(const QString &path) const { return QFileInfo(path).fileName(); }

QString Sysfetch::baseName(const QString &path) const { return QFileInfo(path).completeBaseName(); }

QString Sysfetch::dirPath(const QString &path) const {
  return QDir::fromNativeSeparators(QFileInfo(path).absolutePath());
}

QString Sysfetch::fileExtension(const QString &path) const { return QFileInfo(path).suffix().toLower(); }

QString Sysfetch::joinPath(const QString &dir, const QString &file) const {
  if (dir.isEmpty())
    return file;
  return QDir::fromNativeSeparators(QDir(dir).filePath(file));
}

bool Sysfetch::isValidRegex(const QString &pattern) const {
  if (pattern.isEmpty())
    return true;
  return QRegularExpression(pattern).isValid();
}

bool Sysfetch::deleteFile(const QString &path) const {
  if (path.isEmpty())
    return false;
  // Never move a whole directory (batch frame output, arbitrary user folder)
  // to the recycle bin: only individual files may be deleted here.
  const QFileInfo info(path);
  if (info.exists() && info.isDir()) {
    qWarning() << "Sysfetch: refusing to delete directory" << path;
    return false;
  }
  QFile f(path);
  if (f.exists()) {
    // Prefer the recycle bin so deletions are recoverable.
    if (QFile::moveToTrash(path))
      return true;
    return f.remove();
  }

  // Multi-page image export (<base>_p01.<ext>, <base>_p02.<ext>, ...): delete all pages together
  const QString ext = info.suffix();
  if (!ext.isEmpty() && info.dir().exists()) {
    const QString base = info.completeBaseName();
    const QString pattern = QStringLiteral("%1_p*.%2").arg(base, ext);
    const QStringList matches = info.dir().entryList(QStringList() << pattern, QDir::Files);
    static const QRegularExpression pageSuffixRe(QStringLiteral("_p\\d+$"));
    QStringList targets;
    for (const QString &name : matches) {
      const QFileInfo mi(info.dir().filePath(name));
      const QString stem = mi.completeBaseName();
      if (!stem.startsWith(base) || !pageSuffixRe.match(stem.mid(base.size())).hasMatch()) {
        continue;
      }
      targets << mi.absoluteFilePath();
    }
    // New shared sequence naming (<indexed stem>.<ext>, e.g. name_1.png, name_2.png).
    for (int n = 1; n <= 999; ++n) {
      const QString indexed = info.dir().filePath(QStringLiteral("%1.%2").arg(formatIndexedStem(base, n), ext));
      if (!QFileInfo::exists(indexed) || targets.contains(indexed))
        continue;
      targets << indexed;
    }
    if (targets.isEmpty())
      return true;
    bool allOk = true;
    for (const QString &fp : targets) {
      if (!QFile::moveToTrash(fp) && !QFile::remove(fp)) {
        allOk = false;
      }
    }
    return allOk;
  }
  return true;
}

bool Sysfetch::pathExists(const QString &path) const { return !path.isEmpty() && QFileInfo::exists(path); }

bool Sysfetch::openInDefaultApp(const QString &path) const {
  const QString resolved = resolveOutputPath(path);
  if (resolved.isEmpty())
    return false;
  return QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(resolved).absoluteFilePath()));
}

bool Sysfetch::copyToClipboard(const QString &text) const {
  QClipboard *clipboard = QGuiApplication::clipboard();
  if (!clipboard)
    return false;
  clipboard->setText(text);
  return true;
}

void Sysfetch::disableStyleTextContextMenu(QObject *editor) const {
  if (!editor)
    return;
  for (QObject *child : editor->children()) {
    const QByteArray className(child->metaObject()->className());
    if (!className.contains("QQuickContextMenu"))
      continue;
    child->setProperty("menu", QVariant::fromValue<QObject *>(nullptr));
  }
}

bool Sysfetch::revealInFileManager(const QString &path) const {
  if (path.isEmpty())
    return false;
  const QString resolved = resolveOutputPath(path);
  QFileInfo info(resolved.isEmpty() ? path : resolved);
  if (!info.exists()) {
    // Fallback: open parent directory if file doesn't exist yet
    if (info.dir().exists()) {
      return QDesktopServices::openUrl(QUrl::fromLocalFile(info.absolutePath()));
    }
    return false;
  }

  const QString absPath = info.absoluteFilePath();
#if defined(Q_OS_WIN)
  const QString nativePath = QDir::toNativeSeparators(absPath);
  if (info.isDir()) {
    const HINSTANCE res = ShellExecuteW(nullptr, L"open", reinterpret_cast<LPCWSTR>(nativePath.utf16()), nullptr,
                                        nullptr, SW_SHOWNORMAL);
    if (reinterpret_cast<INT_PTR>(res) > 32)
      return true;
    return QDesktopServices::openUrl(QUrl::fromLocalFile(absPath));
  }
  const HRESULT initHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  const bool shouldUninit = (initHr == S_OK || initHr == S_FALSE);
  bool ok = false;
  if (SUCCEEDED(initHr) || initHr == RPC_E_CHANGED_MODE) {
    PIDLIST_ABSOLUTE pidl = nullptr;
    if (SUCCEEDED(SHParseDisplayName(reinterpret_cast<LPCWSTR>(nativePath.utf16()), nullptr, &pidl, 0, nullptr)) &&
        pidl != nullptr) {
      ok = SUCCEEDED(SHOpenFolderAndSelectItems(pidl, 0, nullptr, 0));
      ILFree(pidl);
    }
    if (shouldUninit)
      CoUninitialize();
  }
  if (ok)
    return true;
  return QDesktopServices::openUrl(QUrl::fromLocalFile(info.absolutePath()));
#elif defined(Q_OS_MAC)
  if (info.isDir()) {
    return QProcess::startDetached(QStringLiteral("open"), QStringList() << absPath);
  }
  return QProcess::startDetached(QStringLiteral("open"), QStringList() << QStringLiteral("-R") << absPath);
#else
  if (!info.isDir()) {
    // Try FreeDesktop FileManager1 DBus interface to highlight exact file (Dolphin/Nautilus/Thunar)
    const QString fileUri = QUrl::fromLocalFile(absPath).toString();
    if (QProcess::startDetached(
            QStringLiteral("dbus-send"),
            QStringList() << QStringLiteral("--session") << QStringLiteral("--dest=org.freedesktop.FileManager1")
                          << QStringLiteral("--type=method_call") << QStringLiteral("/org/freedesktop/FileManager1")
                          << QStringLiteral("org.freedesktop.FileManager1.ShowItems")
                          << QStringLiteral("array:string:%1").arg(fileUri) << QStringLiteral("string:"))) {
      return true;
    }
  }
  return QDesktopServices::openUrl(QUrl::fromLocalFile(info.isDir() ? absPath : info.absolutePath()));
#endif
}

} // namespace FFChan
