// Linux desktop context-menu integration: the single "Open with FFChan" entry
// generated for KDE/Nemo/Thunar/Nautilus/Caja, its merge/cleanup behaviour and
// the ShellIntegration facade. Every test runs against disposable XDG
// directories.
#include "app/Settings.h"
#include "core/ShellIntegration.h"
#include "core/shell/LinuxContextMenu.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QTemporaryDir>
#include <QtTest>

#include <memory>

using namespace FFChan;

namespace {

class ScopedEnv {
public:
  ScopedEnv(const char *name, const QByteArray &value) : m_name(name), m_old(qgetenv(name)) {
    qputenv(m_name, value);
  }
  ~ScopedEnv() {
    if (m_old.isNull())
      qunsetenv(m_name);
    else
      qputenv(m_name, m_old);
  }
  ScopedEnv(const ScopedEnv &) = delete;
  ScopedEnv &operator=(const ScopedEnv &) = delete;

private:
  const char *m_name;
  QByteArray m_old;
};

ShellMenuLabels labels() {
  ShellMenuLabels out;
  out.root = QStringLiteral("FFChan");
  out.open = QStringLiteral("Open with FFChan");
  return out;
}

QString dataHome() { return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation); }
QString configHome() { return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation); }

QString readText(const QString &path) {
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly))
    return QString();
  return QString::fromUtf8(file.readAll());
}

void writeText(const QString &path, const QString &text) {
  QDir().mkpath(QFileInfo(path).absolutePath());
  QFile file(path);
  QVERIFY(file.open(QIODevice::WriteOnly));
  file.write(text.toUtf8());
  file.close();
}

QString kdeMenuPath() { return QDir(dataHome()).filePath(QStringLiteral("kio/servicemenus/ffchan.desktop")); }
QString nemoActionsDir() { return QDir(dataHome()).filePath(QStringLiteral("nemo/actions")); }
QString thunarPath() { return QDir(configHome()).filePath(QStringLiteral("Thunar/uca.xml")); }
QString scriptsRoot(bool caja) {
  return caja ? QDir(configHome()).filePath(QStringLiteral("caja/scripts"))
              : QDir(dataHome()).filePath(QStringLiteral("nautilus/scripts"));
}
QString scriptPath(bool caja) { return QDir(scriptsRoot(caja)).filePath(LinuxContextMenu::scriptFileName(labels())); }

const LinuxContextMenu::BackendInfo *findBackend(const QVector<LinuxContextMenu::BackendInfo> &backends,
                                                 const QString &key) {
  for (const LinuxContextMenu::BackendInfo &info : backends) {
    if (info.key == key)
      return &info;
  }
  return nullptr;
}

} // namespace

class TestLinuxContextMenu : public QObject {
  Q_OBJECT

private slots:
  void initTestCase();
  void cleanup();

  void content_kdeMenuIsSingleEntry();
  void content_nemoIsSingleEntry();
  void content_thunarIsSingleEntry();
  void content_scriptIsSingleEntry();
  void script_passesAbsolutePathsFromEnvironment();
  void install_kdeWritesAndRemovesMenu();
  void install_nemoWritesSingleAction();
  void install_thunarMergesWithUserActions();
  void install_thunarRefusesMalformedFile();
  void install_scriptsAreExecutable();
  void install_replacesOldMultiActionLayout();
  void install_unknownDesktopWritesEveryBackend();
  void install_singleDetectedBackendIsIsolated();
  void installedForFollowsExecutableAndLabel();
  void facade_registersAndRemovesLinuxMenu();

private:
  std::unique_ptr<QTemporaryDir> m_root;
  std::unique_ptr<QTemporaryDir> m_settings;
};

void TestLinuxContextMenu::initTestCase() {
  m_root = std::make_unique<QTemporaryDir>();
  QVERIFY(m_root->isValid());
  QVERIFY(QDir().mkpath(m_root->filePath(QStringLiteral("data"))));
  QVERIFY(QDir().mkpath(m_root->filePath(QStringLiteral("config"))));
  qputenv("XDG_DATA_HOME", m_root->filePath(QStringLiteral("data")).toUtf8());
  qputenv("XDG_CONFIG_HOME", m_root->filePath(QStringLiteral("config")).toUtf8());
  qputenv("XDG_CURRENT_DESKTOP", QByteArrayLiteral("KDE"));

  m_settings = std::make_unique<QTemporaryDir>();
  QVERIFY(m_settings->isValid());
  initializeSettings(m_settings->filePath(QStringLiteral("ffchan_config.yaml")));
}

void TestLinuxContextMenu::cleanup() {
  LinuxContextMenu::uninstall(nullptr);
  QFile::remove(thunarPath());
}

void TestLinuxContextMenu::content_kdeMenuIsSingleEntry() {
  const QString content =
      LinuxContextMenu::kdeServiceMenuContent(QStringLiteral("/opt/FF Chan/FFChan"), labels(),
                                              QStringLiteral("ffchan"));
  QVERIFY(content.startsWith(QStringLiteral("[Desktop Entry]\n")));
  QVERIFY(content.contains(QStringLiteral("ServiceTypes=KonqPopupMenu/Plugin")));
  QVERIFY(content.contains(QStringLiteral("X-KDE-ServiceTypes=KonqPopupMenu/Plugin")));
  QVERIFY(content.contains(QStringLiteral("MimeType=all/allfiles;all/all;application/octet-stream;inode/directory;")));
  QVERIFY(content.contains(QStringLiteral("X-KDE-Priority=TopLevel")));
  QVERIFY(content.contains(QStringLiteral("Actions=ffchan-open;")));
  QVERIFY(content.contains(QStringLiteral("[Desktop Action ffchan-open]")));
  QVERIFY(content.contains(QStringLiteral("Name=Open with FFChan")));
  QVERIFY(content.contains(QStringLiteral("Exec='/opt/FF Chan/FFChan' %F")));
  // No submenu: the single action sits at the top level.
  QVERIFY(!content.contains(QStringLiteral("X-KDE-Submenu")));
  QVERIFY(!content.contains(QStringLiteral("--action")));

  const QString percentPath = LinuxContextMenu::kdeServiceMenuContent(
      QStringLiteral("/opt/100%/FFChan"), labels(), QStringLiteral("ffchan"));
  QVERIFY(percentPath.contains(QStringLiteral("'/opt/100%%/FFChan'")));
}

void TestLinuxContextMenu::content_nemoIsSingleEntry() {
  const QString content =
      LinuxContextMenu::nemoActionContent(QStringLiteral("/opt/FFChan"), labels(), QStringLiteral("/tmp/ffchan.png"));
  QVERIFY(content.contains(QStringLiteral("[Nemo Action]")));
  QVERIFY(content.contains(QStringLiteral("Name=Open with FFChan")));
  QVERIFY(content.contains(QStringLiteral("Exec='/opt/FFChan' %F")));
  QVERIFY(content.contains(QStringLiteral("Icon-Name=/tmp/ffchan.png")));
  QVERIFY(content.contains(QStringLiteral("Selection=notnone")));
  QVERIFY(content.contains(QStringLiteral("Extensions=any;")));
  QVERIFY(content.contains(QStringLiteral("Quote=double")));
  QVERIFY(!content.contains(QStringLiteral("--action")));
}

void TestLinuxContextMenu::content_thunarIsSingleEntry() {
  ShellMenuLabels custom = labels();
  custom.open = QStringLiteral("Open & <FFChan>");
  const QString block = LinuxContextMenu::thunarActionBlock(QStringLiteral("/opt/A&B/FFChan"), custom,
                                                            QStringLiteral("ffchan"));
  QVERIFY(block.contains(QStringLiteral("<name>Open &amp; &lt;FFChan&gt;</name>")));
  QVERIFY(block.contains(QStringLiteral("<unique-id>ffchan-open</unique-id>")));
  QVERIFY(block.contains(QStringLiteral("<command>'/opt/A&amp;B/FFChan' %F</command>")));
  QVERIFY(!block.contains(QStringLiteral("<submenu>")));
  QVERIFY(!block.contains(QStringLiteral("--action")));
  QVERIFY(block.contains(QStringLiteral("<directories/>")));
  QVERIFY(block.contains(QStringLiteral("<video-files/>")));
}

void TestLinuxContextMenu::content_scriptIsSingleEntry() {
  QCOMPARE(LinuxContextMenu::scriptFileName(labels()), QStringLiteral("Open with FFChan"));
  const QString content = LinuxContextMenu::scriptContent(QStringLiteral("/opt/FF Chan/FFChan"));
  QVERIFY(content.startsWith(QStringLiteral("#!/bin/sh\n")));
  QVERIFY(content.contains(QStringLiteral("# Generated by FFChan")));
  QVERIFY(content.contains(QStringLiteral("NAUTILUS_SCRIPT_SELECTED_FILE_PATHS")));
  QVERIFY(content.contains(QStringLiteral("exec '/opt/FF Chan/FFChan' \"$@\"")));
  QVERIFY(!content.contains(QStringLiteral("--action")));
}

void TestLinuxContextMenu::script_passesAbsolutePathsFromEnvironment() {
#ifdef Q_OS_UNIX
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString capture = dir.filePath(QStringLiteral("args.txt"));
  const QString fakeExe = dir.filePath(QStringLiteral("fake ffchan"));
  writeText(fakeExe, QStringLiteral("#!/bin/sh\nprintf '%s\\n' \"$@\" > '%1'\n").arg(capture));
  QVERIFY(QFile::setPermissions(fakeExe, QFileDevice::ReadOwner | QFileDevice::WriteOwner |
                                             QFileDevice::ExeOwner));

  const QString scriptPath = dir.filePath(QStringLiteral("run.sh"));
  writeText(scriptPath, LinuxContextMenu::scriptContent(fakeExe));

  QProcess process;
  QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
  environment.insert(QStringLiteral("NAUTILUS_SCRIPT_SELECTED_FILE_PATHS"),
                     QStringLiteral("/tmp/a b.mp4\n/tmp/c.mkv"));
  process.setProcessEnvironment(environment);
  process.start(QStringLiteral("/bin/sh"), {scriptPath});
  QVERIFY(process.waitForFinished(10000));
  QCOMPARE(process.exitCode(), 0);

  QFile captured(capture);
  QVERIFY(captured.open(QIODevice::ReadOnly));
  const QStringList arguments =
      QString::fromUtf8(captured.readAll()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
  QCOMPARE(arguments, QStringList({QStringLiteral("/tmp/a b.mp4"), QStringLiteral("/tmp/c.mkv")}));
#else
  QSKIP("POSIX shell scripts only");
#endif
}

void TestLinuxContextMenu::install_kdeWritesAndRemovesMenu() {
  const QString exe = QStringLiteral("/opt/FFChan");
  QString error;
  QVERIFY2(LinuxContextMenu::installBackend(LinuxContextMenu::Backend::Kde, exe, labels(), &error), qPrintable(error));
  QVERIFY(QFileInfo::exists(kdeMenuPath()));
  QCOMPARE(readText(kdeMenuPath()),
           LinuxContextMenu::kdeServiceMenuContent(exe, labels(), LinuxContextMenu::menuIcon()));

  const auto infos = LinuxContextMenu::backends(exe, labels());
  QVERIFY(findBackend(infos, QStringLiteral("kde")));
  QVERIFY(findBackend(infos, QStringLiteral("kde"))->installed);
  QVERIFY(LinuxContextMenu::anyInstalled(exe, labels()));

  QVERIFY2(LinuxContextMenu::uninstall(&error), qPrintable(error));
  QVERIFY(!QFileInfo::exists(kdeMenuPath()));
  QVERIFY(!LinuxContextMenu::anyInstalled(exe, labels()));
}

void TestLinuxContextMenu::install_nemoWritesSingleAction() {
  const QString exe = QStringLiteral("/opt/FFChan");
  QString error;
  QVERIFY2(LinuxContextMenu::installBackend(LinuxContextMenu::Backend::Nemo, exe, labels(), &error), qPrintable(error));
  const QStringList files = QDir(nemoActionsDir()).entryList({QStringLiteral("ffchan-*.nemo_action")}, QDir::Files);
  QCOMPARE(files, QStringList({QStringLiteral("ffchan-open.nemo_action")}));

  QVERIFY2(LinuxContextMenu::installBackend(LinuxContextMenu::Backend::Nemo, QStringLiteral("/moved/FFChan"), labels(),
                                            &error),
           qPrintable(error));
  QCOMPARE(QDir(nemoActionsDir()).entryList({QStringLiteral("ffchan-*.nemo_action")}, QDir::Files),
           QStringList({QStringLiteral("ffchan-open.nemo_action")}));
  QVERIFY(readText(QDir(nemoActionsDir()).filePath(QStringLiteral("ffchan-open.nemo_action")))
              .contains(QStringLiteral("'/moved/FFChan'")));
}

void TestLinuxContextMenu::install_thunarMergesWithUserActions() {
  const QString exe = QStringLiteral("/opt/FFChan");
  const QString userAction = QStringLiteral(
      "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
      "<actions>\n"
      "<action>\n"
      "  <icon>utilities-terminal</icon>\n"
      "  <name>Open Terminal</name>\n"
      "  <unique-id>user-open-terminal</unique-id>\n"
      "  <command>exo-open --working-directory %f --launch TerminalEmulator</command>\n"
      "  <patterns>*</patterns>\n"
      "  <directories/>\n"
      "</action>\n"
      "</actions>\n");
  writeText(thunarPath(), userAction);

  QString error;
  QVERIFY2(LinuxContextMenu::installBackend(LinuxContextMenu::Backend::Thunar, exe, labels(), &error), qPrintable(error));
  const QString installed = readText(thunarPath());
  QVERIFY(installed.contains(QStringLiteral("user-open-terminal")));
  QCOMPARE(installed.count(QStringLiteral("<unique-id>ffchan-")), 1);
  QVERIFY(installed.contains(QStringLiteral("<unique-id>ffchan-open</unique-id>")));
  QVERIFY(installed.contains(QStringLiteral("<command>'/opt/FFChan' %F</command>")));
  QVERIFY(!installed.contains(QStringLiteral("<submenu>FFChan</submenu>")));

  QVERIFY2(LinuxContextMenu::uninstall(&error), qPrintable(error));
  const QString after = readText(thunarPath());
  QVERIFY(after.contains(QStringLiteral("user-open-terminal")));
  QVERIFY(!after.contains(QStringLiteral("<unique-id>ffchan-")));
}

void TestLinuxContextMenu::install_thunarRefusesMalformedFile() {
  const QString malformed = QStringLiteral("<actions>\n<action>\n  <name>Broken</name>\n");
  writeText(thunarPath(), malformed);
  QString error;
  QVERIFY(!LinuxContextMenu::installBackend(LinuxContextMenu::Backend::Thunar, QStringLiteral("/opt/FFChan"),
                                            labels(), &error));
  QVERIFY(!error.isEmpty());
  QCOMPARE(readText(thunarPath()), malformed);
}

void TestLinuxContextMenu::install_scriptsAreExecutable() {
  const QString exe = QStringLiteral("/opt/FFChan");
  QString error;
  for (const bool caja : {false, true}) {
    const LinuxContextMenu::Backend backend = caja ? LinuxContextMenu::Backend::Caja : LinuxContextMenu::Backend::Gnome;
    QVERIFY2(LinuxContextMenu::installBackend(backend, exe, labels(), &error), qPrintable(error));
    const QString path = scriptPath(caja);
    QVERIFY(QFileInfo::exists(path));
    QVERIFY(QFileInfo(path).permissions() & QFileDevice::ExeOwner);
    QCOMPARE(readText(path), LinuxContextMenu::scriptContent(exe));
    QCOMPARE(QDir(scriptsRoot(caja)).entryList(QDir::Files), QStringList({LinuxContextMenu::scriptFileName(labels())}));
  }
  QVERIFY2(LinuxContextMenu::uninstall(&error), qPrintable(error));
  QVERIFY(!QFileInfo::exists(scriptPath(false)));
  QVERIFY(!QFileInfo::exists(scriptPath(true)));
}

void TestLinuxContextMenu::install_replacesOldMultiActionLayout() {
  // A previous build wrote five actions and nested the scripts under FFChan/.
  // Re-enabling must replace that layout instead of showing duplicates.
  ScopedEnv desktop(QByteArrayLiteral("XDG_CURRENT_DESKTOP"), QByteArrayLiteral("Unknown"));
  ScopedEnv path(QByteArrayLiteral("PATH"), QByteArray());
  writeText(QDir(nemoActionsDir()).filePath(QStringLiteral("ffchan-mp4.nemo_action")),
            LinuxContextMenu::nemoActionContent(QStringLiteral("/old/FFChan"), labels(), QStringLiteral("ffchan")));
  writeText(QDir(scriptsRoot(false)).filePath(QStringLiteral("FFChan/Convert to MP4")),
            LinuxContextMenu::scriptContent(QStringLiteral("/old/FFChan")));
  writeText(QDir(configHome()).filePath(QStringLiteral("caja/scripts/FFChan/Convert to MP4")),
            LinuxContextMenu::scriptContent(QStringLiteral("/old/FFChan")));

  const QString exe = QStringLiteral("/opt/FFChan");
  QString error;
  QVERIFY2(LinuxContextMenu::install(exe, labels(), &error), qPrintable(error));
  QCOMPARE(QDir(nemoActionsDir()).entryList({QStringLiteral("ffchan-*.nemo_action")}, QDir::Files),
           QStringList({QStringLiteral("ffchan-open.nemo_action")}));
  QVERIFY(!QFileInfo::exists(QDir(scriptsRoot(false)).filePath(QStringLiteral("FFChan"))));
  QVERIFY(!QFileInfo::exists(QDir(scriptsRoot(true)).filePath(QStringLiteral("FFChan"))));
  QVERIFY(LinuxContextMenu::installedFor(exe, labels()));
}

void TestLinuxContextMenu::install_unknownDesktopWritesEveryBackend() {
  ScopedEnv desktop(QByteArrayLiteral("XDG_CURRENT_DESKTOP"), QByteArrayLiteral("Unknown"));
  ScopedEnv path(QByteArrayLiteral("PATH"), QByteArray());
  QCOMPARE(LinuxContextMenu::detectedBackends().size(), 0);
  QCOMPARE(LinuxContextMenu::targets().size(), 5);

  const QString exe = QStringLiteral("/opt/FFChan");
  QString error;
  QVERIFY2(LinuxContextMenu::install(exe, labels(), &error), qPrintable(error));
  QVERIFY(LinuxContextMenu::installedFor(exe, labels()));
  const auto infos = LinuxContextMenu::backends(exe, labels());
  QCOMPARE(infos.size(), 5);
  for (const LinuxContextMenu::BackendInfo &info : infos)
    QVERIFY2(info.installed, qPrintable(info.key));
}

void TestLinuxContextMenu::install_singleDetectedBackendIsIsolated() {
  ScopedEnv desktop(QByteArrayLiteral("XDG_CURRENT_DESKTOP"), QByteArrayLiteral("XFCE"));
  ScopedEnv path(QByteArrayLiteral("PATH"), QByteArray());
  const QVector<LinuxContextMenu::Backend> detected = LinuxContextMenu::targets();
  QCOMPARE(detected.size(), 1);
  QVERIFY(detected.first() == LinuxContextMenu::Backend::Thunar);

  const QString exe = QStringLiteral("/opt/FFChan");
  QString error;
  QVERIFY2(LinuxContextMenu::install(exe, labels(), &error), qPrintable(error));
  QVERIFY(LinuxContextMenu::installedFor(exe, labels()));
  const auto infos = LinuxContextMenu::backends(exe, labels());
  QVERIFY(findBackend(infos, QStringLiteral("thunar"))->installed);
  QVERIFY(!findBackend(infos, QStringLiteral("kde"))->installed);
  QVERIFY(!findBackend(infos, QStringLiteral("gnome"))->installed);
}

void TestLinuxContextMenu::installedForFollowsExecutableAndLabel() {
  ScopedEnv path(QByteArrayLiteral("PATH"), QByteArray());
  ScopedEnv desktop(QByteArrayLiteral("XDG_CURRENT_DESKTOP"), QByteArrayLiteral("KDE"));
  const QString exe = QStringLiteral("/opt/FFChan");
  QString error;
  QVERIFY2(LinuxContextMenu::install(exe, labels(), &error), qPrintable(error));
  QVERIFY(LinuxContextMenu::installedFor(exe, labels()));
  QVERIFY(!LinuxContextMenu::installedFor(QStringLiteral("/moved/FFChan"), labels()));

  ShellMenuLabels renamed = labels();
  renamed.open = QStringLiteral("Open with FFChan (new)");
  QVERIFY(!LinuxContextMenu::installedFor(exe, renamed));
}

void TestLinuxContextMenu::facade_registersAndRemovesLinuxMenu() {
#ifdef Q_OS_LINUX
  ScopedEnv path(QByteArrayLiteral("PATH"), QByteArray());
  ScopedEnv desktop(QByteArrayLiteral("XDG_CURRENT_DESKTOP"), QByteArrayLiteral("KDE"));
  ShellIntegration shell(nullptr);
  QVERIFY(shell.contextMenuSupported());
  QVERIFY(!shell.contextMenuRegistered());
  QVERIFY(shell.setContextMenuEnabled(true));
  QVERIFY(shell.contextMenuRegistered());
  QVERIFY(!shell.contextMenuBackends().isEmpty());
  QVERIFY2(shell.contextMenuError().isEmpty(), qPrintable(shell.contextMenuError()));
  QVERIFY(shell.setContextMenuEnabled(false));
  QVERIFY(!shell.contextMenuRegistered());
#else
  QSKIP("Linux only");
#endif
}

QTEST_MAIN(TestLinuxContextMenu)
#include "tst_linux_context_menu.moc"
