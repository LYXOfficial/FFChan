#include "core/shell/LinuxMenuFiles.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QStandardPaths>

namespace FFChan {
namespace LinuxContextMenu {
namespace LinuxMenuFiles {

namespace {

void setError(QString *error, const QString &message) {
  if (error)
    *error = message;
}

QString dataHome() { return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation); }
QString configHome() { return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation); }

QString filePath(const QString &directory, const QString &name) { return QDir(directory).filePath(name); }

QString kdeMenuPath() { return filePath(dataHome(), QStringLiteral("kio/servicemenus/ffchan.desktop")); }
QString kdeLegacyMenuPath() { return filePath(dataHome(), QStringLiteral("kservices5/ServiceMenus/ffchan.desktop")); }

QString nemoActionsDirectory() { return filePath(dataHome(), QStringLiteral("nemo/actions")); }
QString nemoActionPath() { return filePath(nemoActionsDirectory(), QStringLiteral("ffchan-open.nemo_action")); }

QString thunarActionsPath() { return filePath(configHome(), QStringLiteral("Thunar/uca.xml")); }

QString pcmanfmActionPath() { return filePath(dataHome(), QStringLiteral("file-manager/actions/ffchan-open.desktop")); }

QString scriptsRoot(Backend backend) {
  return backend == Backend::Caja ? filePath(configHome(), QStringLiteral("caja/scripts"))
                                  : filePath(dataHome(), QStringLiteral("nautilus/scripts"));
}
// Old releases nested the scripts in a FFChan/ submenu; keep the name so a
// refresh can remove that leftover directory.
QString legacyScriptsDirectory(Backend backend) { return filePath(scriptsRoot(backend), QStringLiteral("FFChan")); }
QString scriptPath(Backend backend, const ShellMenuLabels &labels) {
  return filePath(scriptsRoot(backend), scriptFileName(labels));
}

bool readTextFile(const QString &path, QString *contents) {
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly))
    return false;
  *contents = QString::fromUtf8(file.readAll());
  return true;
}

bool writeTextFile(const QString &path, const QString &contents, bool executable, QString *error) {
  const QFileInfo info(path);
  if (!QDir().mkpath(info.absolutePath())) {
    setError(error, info.absolutePath() + QStringLiteral(": cannot create directory"));
    return false;
  }
  QSaveFile file(path);
  if (!file.open(QIODevice::WriteOnly)) {
    setError(error, path + QStringLiteral(": ") + file.errorString());
    return false;
  }
  file.write(contents.toUtf8());
  if (!file.commit()) {
    setError(error, path + QStringLiteral(": ") + file.errorString());
    return false;
  }
  if (executable) {
    const QFileDevice::Permissions current = QFile::permissions(path);
    QFile::setPermissions(path, current | QFileDevice::ExeOwner | QFileDevice::ExeGroup | QFileDevice::ExeOther);
  }
  return true;
}

bool removeFile(const QString &path, QString *error) {
  if (!QFileInfo::exists(path))
    return true;
  if (!QFile::remove(path)) {
    setError(error, path + QStringLiteral(": cannot remove"));
    return false;
  }
  return true;
}

// --- KDE -------------------------------------------------------------------

bool installKde(const QString &exePath, const ShellMenuLabels &labels, const QString &icon, QString *error) {
  // Plasma 6 refuses to run a service menu whose .desktop file is not
  // executable ("You are not authorized to execute this file."), so the bit
  // has to be set on install.
  if (!writeTextFile(kdeMenuPath(), kdeServiceMenuContent(exePath, labels, icon), true, error))
    return false;
  // Older FFChan releases only knew the legacy Plasma directory. Remove that
  // copy so a manual cleanup never leaves a second, stale file behind; KIO
  // deduplicates same-named files anyway.
  QString ignored;
  removeFile(kdeLegacyMenuPath(), &ignored);
  return true;
}

bool removeKde(QString *error) {
  bool ok = removeFile(kdeMenuPath(), error);
  return removeFile(kdeLegacyMenuPath(), error) && ok;
}

bool kdeInstalled(const QString &exePath, const ShellMenuLabels &labels, const QString &icon) {
  QString contents;
  return readTextFile(kdeMenuPath(), &contents) && contents == kdeServiceMenuContent(exePath, labels, icon);
}

// --- Nemo ------------------------------------------------------------------

bool installNemo(const QString &exePath, const ShellMenuLabels &labels, const QString &icon, QString *error) {
  const QDir directory(nemoActionsDirectory());
  QDir().mkpath(directory.absolutePath());
  // Drop actions from an older executable path or UI language before writing
  // the current set, otherwise Nemo would list both copies.
  const QStringList stale = directory.entryList({QStringLiteral("ffchan-*.nemo_action")}, QDir::Files);
  for (const QString &name : stale) {
    if (!QFile::remove(directory.filePath(name))) {
      setError(error, directory.filePath(name) + QStringLiteral(": cannot remove"));
      return false;
    }
  }
  return writeTextFile(nemoActionPath(), nemoActionContent(exePath, labels, icon), false, error);
}

bool removeNemo(QString *error) {
  const QDir directory(nemoActionsDirectory());
  const QStringList stale = directory.entryList({QStringLiteral("ffchan-*.nemo_action")}, QDir::Files);
  bool ok = true;
  for (const QString &name : stale) {
    if (!QFile::remove(directory.filePath(name))) {
      setError(error, directory.filePath(name) + QStringLiteral(": cannot remove"));
      ok = false;
    }
  }
  return ok;
}

bool nemoInstalled(const QString &exePath, const ShellMenuLabels &labels, const QString &icon) {
  QString contents;
  return readTextFile(nemoActionPath(), &contents) && contents == nemoActionContent(exePath, labels, icon);
}

// --- Thunar ----------------------------------------------------------------

constexpr auto kThunarMarker = "<unique-id>ffchan-";
constexpr auto kThunarOpenTag = "<action>";
constexpr auto kThunarCloseTag = "</action>";

// Removes complete <action> blocks whose <unique-id> starts with "ffchan-",
// leaving every user-authored action (and its formatting) untouched.
QString stripThunarActions(const QString &xml) {
  QString out;
  int position = 0;
  while (true) {
    const int start = xml.indexOf(QLatin1String(kThunarOpenTag), position);
    if (start < 0) {
      out += xml.mid(position);
      break;
    }
    const int close = xml.indexOf(QLatin1String(kThunarCloseTag), start);
    if (close < 0) {
      out += xml.mid(position);
      break;
    }
    const int end = close + int(QLatin1String(kThunarCloseTag).size());
    out += xml.mid(position, start - position);
    const QString block = xml.mid(start, end - start);
    if (!block.contains(QLatin1String(kThunarMarker)))
      out += block;
    position = end;
  }
  return out;
}

QString normalizeThunarXml(const QString &xml) {
  QString out = xml;
  out.replace(QLatin1String("<actions/>"), QLatin1String("<actions>\n</actions>"));
  out.replace(QLatin1String("<actions />"), QLatin1String("<actions>\n</actions>"));
  return out;
}

bool validThunarDocument(const QString &xml) {
  if (!xml.contains(QLatin1String("<actions")) || !xml.contains(QLatin1String("</actions>")))
    return false;
  return xml.count(QLatin1String(kThunarOpenTag)) == xml.count(QLatin1String(kThunarCloseTag));
}

QString freshThunarDocument() {
  return QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<actions>\n</actions>\n");
}

QString mergedThunarDocument(const QString &existing, const ShellMenuLabels &labels, const QString &exePath,
                             const QString &icon) {
  QString xml = existing.trimmed().isEmpty() ? freshThunarDocument() : normalizeThunarXml(existing);
  xml = stripThunarActions(xml);
  const int close = xml.lastIndexOf(QLatin1String("</actions>"));
  if (close < 0)
    return QString();
  QString blocks = thunarActionBlock(exePath, labels, icon) + QLatin1Char('\n');
  QString out = xml.left(close);
  if (!out.endsWith(QLatin1Char('\n')))
    out += QLatin1Char('\n');
  out += blocks;
  out += xml.mid(close);
  return out;
}

bool installThunar(const QString &exePath, const ShellMenuLabels &labels, const QString &icon, QString *error) {
  QString existing;
  if (QFileInfo::exists(thunarActionsPath()) && !readTextFile(thunarActionsPath(), &existing)) {
    setError(error, thunarActionsPath() + QStringLiteral(": cannot read"));
    return false;
  }
  if (!existing.trimmed().isEmpty() && !validThunarDocument(normalizeThunarXml(existing))) {
    setError(error, thunarActionsPath() + QStringLiteral(": unexpected custom-action file"));
    return false;
  }
  const QString merged = mergedThunarDocument(existing, labels, exePath, icon);
  if (merged.isEmpty()) {
    setError(error, thunarActionsPath() + QStringLiteral(": unexpected custom-action file"));
    return false;
  }
  return writeTextFile(thunarActionsPath(), merged, false, error);
}

bool removeThunar(QString *error) {
  if (!QFileInfo::exists(thunarActionsPath()))
    return true;
  QString existing;
  if (!readTextFile(thunarActionsPath(), &existing)) {
    setError(error, thunarActionsPath() + QStringLiteral(": cannot read"));
    return false;
  }
  if (!validThunarDocument(existing))
    return true; // never touch a file we cannot understand
  const QString stripped = stripThunarActions(existing);
  if (stripped == existing)
    return true;
  return writeTextFile(thunarActionsPath(), stripped, false, error);
}

bool thunarInstalled(const QString &exePath, const ShellMenuLabels &labels, const QString &icon) {
  QString contents;
  return readTextFile(thunarActionsPath(), &contents) && contents.contains(thunarActionBlock(exePath, labels, icon));
}

// --- Nautilus / Caja scripts ----------------------------------------------

constexpr auto kScriptMarker = "# Generated by FFChan for the file manager context menu.";

// Removes only files this module generated: the marker line is part of every
// script we write, so a user script in the same directory is never touched.
bool removeGeneratedScripts(Backend backend, QString *error) {
  const QDir dir(scriptsRoot(backend));
  bool ok = true;
  const QStringList entries = dir.entryList(QDir::Files | QDir::NoDotAndDotDot);
  for (const QString &name : entries) {
    const QString path = dir.filePath(name);
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || !QString::fromUtf8(file.readAll()).contains(QLatin1String(kScriptMarker)))
      continue;
    file.close();
    if (!QFile::remove(path)) {
      setError(error, path + QStringLiteral(": cannot remove"));
      ok = false;
    }
  }
  const QString legacy = legacyScriptsDirectory(backend);
  if (QFileInfo::exists(legacy) && !QDir(legacy).removeRecursively()) {
    setError(error, legacy + QStringLiteral(": cannot remove"));
    ok = false;
  }
  return ok;
}

bool installScripts(Backend backend, const QString &exePath, const ShellMenuLabels &labels, QString *error) {
  const QString directory = scriptsRoot(backend);
  if (!QDir().mkpath(directory)) {
    setError(error, directory + QStringLiteral(": cannot create directory"));
    return false;
  }
  if (!removeGeneratedScripts(backend, error))
    return false;
  return writeTextFile(scriptPath(backend, labels), scriptContent(exePath), true, error);
}

bool removeScripts(Backend backend, QString *error) {
  const QString directory = scriptsRoot(backend);
  if (!QFileInfo::exists(directory))
    return true;
  return removeGeneratedScripts(backend, error);
}

bool scriptsInstalled(Backend backend, const QString &exePath, const ShellMenuLabels &labels) {
  const QString path = scriptPath(backend, labels);
  QString contents;
  if (!readTextFile(path, &contents) || contents != scriptContent(exePath))
    return false;
  return (QFileInfo(path).permissions() & QFileDevice::ExeOwner) != 0;
}

// --- PCManFM / PCManFM-Qt (DES-EMA, highly experimental / untested) --------

bool installPcmanfm(const QString &exePath, const ShellMenuLabels &labels, const QString &icon, QString *error) {
  return writeTextFile(pcmanfmActionPath(), pcmanfmActionContent(exePath, labels, icon), false, error);
}

bool removePcmanfm(QString *error) { return removeFile(pcmanfmActionPath(), error); }

bool pcmanfmInstalled(const QString &exePath, const ShellMenuLabels &labels, const QString &icon) {
  QString contents;
  return readTextFile(pcmanfmActionPath(), &contents) && contents == pcmanfmActionContent(exePath, labels, icon);
}

} // namespace

bool install(Backend backend, const QString &exePath, const ShellMenuLabels &labels, const QString &icon,
             QString *error) {
  switch (backend) {
  case Backend::Kde:
    return installKde(exePath, labels, icon, error);
  case Backend::Gnome:
    return installScripts(Backend::Gnome, exePath, labels, error);
  case Backend::Nemo:
    return installNemo(exePath, labels, icon, error);
  case Backend::Thunar:
    return installThunar(exePath, labels, icon, error);
  case Backend::Caja:
    return installScripts(Backend::Caja, exePath, labels, error);
  case Backend::Pcmanfm:
    return installPcmanfm(exePath, labels, icon, error);
  }
  return false;
}

bool remove(Backend backend, QString *error) {
  switch (backend) {
  case Backend::Kde:
    return removeKde(error);
  case Backend::Gnome:
    return removeScripts(Backend::Gnome, error);
  case Backend::Nemo:
    return removeNemo(error);
  case Backend::Thunar:
    return removeThunar(error);
  case Backend::Caja:
    return removeScripts(Backend::Caja, error);
  case Backend::Pcmanfm:
    return removePcmanfm(error);
  }
  return false;
}

bool installed(Backend backend, const QString &exePath, const ShellMenuLabels &labels, const QString &icon) {
  switch (backend) {
  case Backend::Kde:
    return kdeInstalled(exePath, labels, icon);
  case Backend::Gnome:
    return scriptsInstalled(Backend::Gnome, exePath, labels);
  case Backend::Nemo:
    return nemoInstalled(exePath, labels, icon);
  case Backend::Thunar:
    return thunarInstalled(exePath, labels, icon);
  case Backend::Caja:
    return scriptsInstalled(Backend::Caja, exePath, labels);
  case Backend::Pcmanfm:
    return pcmanfmInstalled(exePath, labels, icon);
  }
  return false;
}

} // namespace LinuxMenuFiles
} // namespace LinuxContextMenu
} // namespace FFChan
