// Command-line parsing, shell command building and the resident/tray/widget
// settings round-trip used by the Windows context menu and autostart entries.
#include "app/Settings.h"
#include "core/ShellIntegration.h"
#include "core/shell/ShellCli.h"
#include "core/shell/ShellRegistry.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

#include <memory>

using namespace FFChan;

namespace {

void writeFile(const QString &path, const QByteArray &data = QByteArray()) {
  QFile file(path);
  QVERIFY(file.open(QIODevice::WriteOnly));
  file.write(data);
}

// Restores an environment variable when the test leaves its scope, so a failed
// assertion never leaks a temporary XDG directory into later tests.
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

} // namespace

class TestShellIntegration : public QObject {
  Q_OBJECT

private slots:
  void initTestCase();
  void cleanup();

  void cli_parsesFilesAndOptions();
  void cli_rejectsUnsafeAction();
  void cli_unknownOptionsAreNotFiles();
  void cli_expandsDirectoriesAndDropsMissingPaths();
  void cli_quotesWindowsArguments();
  void cli_buildsShellCommand();
  void cli_quotesPosixArguments();
  void settings_roundTripResidentKeys();
  void settings_widgetPositionIsClamped();
  void registry_contextMenuIsWindowsOnly();
  void registry_autostartRoundTripsOnLinux();
  void integration_contextMenuPlatformBehaviour();

private:
  std::unique_ptr<QTemporaryDir> m_settingsDir;
};

void TestShellIntegration::initTestCase() {
  m_settingsDir = std::make_unique<QTemporaryDir>();
  QVERIFY(m_settingsDir->isValid());
  initializeSettings(m_settingsDir->filePath(QStringLiteral("ffchan_config.yaml")));
}

void TestShellIntegration::cleanup() {
  setSetting(QStringLiteral("tray/enabled"), true);
  setSetting(QStringLiteral("tray/close-to-tray"), false);
  setSetting(QStringLiteral("tray/close-prompted"), false);
  setSetting(QStringLiteral("tray/start-minimized"), false);
  setSetting(QStringLiteral("tray/autostart"), false);
  setSetting(QStringLiteral("widget/enabled"), false);
  setSetting(QStringLiteral("widget/x"), -1);
  setSetting(QStringLiteral("widget/y"), -1);
  setSetting(QStringLiteral("shell/context-menu"), false);
}

void TestShellIntegration::cli_parsesFilesAndOptions() {
  const ShellCli::Request request = ShellCli::parseCommandLine(
      {QStringLiteral("FFChan.exe"), QStringLiteral("--action"), QStringLiteral("mp4_h264"),
       QStringLiteral("C:/videos/a b.mp4"), QStringLiteral("--tray"), QStringLiteral("C:/videos/c.mkv")});
  QCOMPARE(request.action, QStringLiteral("mp4_h264"));
  QCOMPARE(request.files, QStringList({QStringLiteral("C:/videos/a b.mp4"), QStringLiteral("C:/videos/c.mkv")}));
  QVERIFY(request.hidden);

  const ShellCli::Request inlineAction =
      ShellCli::parseCommandLine({QStringLiteral("FFChan"), QStringLiteral("--action=audio_mp3"), QStringLiteral("a.mp3")});
  QCOMPARE(inlineAction.action, QStringLiteral("audio_mp3"));
  QVERIFY(!inlineAction.hidden);
  QCOMPARE(inlineAction.files, QStringList({QStringLiteral("a.mp3")}));

  // "--" ends option parsing, so a file really named "-clip.mp4" still opens.
  const ShellCli::Request dashFile =
      ShellCli::parseCommandLine({QStringLiteral("FFChan"), QStringLiteral("--tray"), QStringLiteral("--"),
                                  QStringLiteral("-clip.mp4")});
  QVERIFY(dashFile.hidden);
  QCOMPARE(dashFile.files, QStringList({QStringLiteral("-clip.mp4")}));

  const ShellCli::Request empty = ShellCli::parseCommandLine({QStringLiteral("FFChan")});
  QVERIFY(empty.files.isEmpty());
  QVERIFY(empty.action.isEmpty());
  QVERIFY(!empty.hidden);
}

void TestShellIntegration::cli_rejectsUnsafeAction() {
  // Anything that is not a plain preset id never reaches the QML side.
  const ShellCli::Request injected = ShellCli::parseCommandLine(
      {QStringLiteral("FFChan"), QStringLiteral("--action"), QStringLiteral("mp4\" & del C:\\"), QStringLiteral("a.mp4")});
  QVERIFY(injected.action.isEmpty());
  QCOMPARE(injected.files, QStringList({QStringLiteral("a.mp4")}));

  const ShellCli::Request tooLong =
      ShellCli::parseCommandLine({QStringLiteral("FFChan"), QStringLiteral("--action=") + QString(40, QLatin1Char('a'))});
  QVERIFY(tooLong.action.isEmpty());

  const ShellCli::Request dangling =
      ShellCli::parseCommandLine({QStringLiteral("FFChan"), QStringLiteral("--action")});
  QVERIFY(dangling.action.isEmpty());
}

void TestShellIntegration::cli_unknownOptionsAreNotFiles() {
  // Qt keeps its own switches in arguments(). The parser skips the switch
  // itself; its value is only a candidate path and expandRequestPaths() drops
  // everything that is not a real file, so "-platform offscreen" never opens.
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString clip = dir.filePath(QStringLiteral("clip.mp4"));
  writeFile(clip);
  const ShellCli::Request request = ShellCli::parseCommandLine(
      {QStringLiteral("FFChan"), QStringLiteral("-platform"), QStringLiteral("offscreen"), clip});
  QCOMPARE(ShellCli::expandRequestPaths(request.files), QStringList({clip}));
}

void TestShellIntegration::cli_expandsDirectoriesAndDropsMissingPaths() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  writeFile(dir.filePath(QStringLiteral("b.mp4")));
  writeFile(dir.filePath(QStringLiteral("a.mkv")));
  QVERIFY(QDir(dir.path()).mkpath(QStringLiteral("nested")));
  writeFile(dir.filePath(QStringLiteral("nested/deep.mp4")));

  const QStringList expanded = ShellCli::expandRequestPaths(
      {dir.path(), dir.filePath(QStringLiteral("missing.mp4")), dir.filePath(QStringLiteral("b.mp4"))});
  // One level only, sorted by name, the missing path dropped and b.mp4 not duplicated.
  QCOMPARE(expanded, QStringList({dir.filePath(QStringLiteral("a.mkv")), dir.filePath(QStringLiteral("b.mp4"))}));

  QCOMPARE(ShellCli::expandRequestPaths({dir.path()}, 1).size(), 1);
  QVERIFY(ShellCli::expandRequestPaths({dir.path()}, 0).isEmpty());
}

void TestShellIntegration::cli_quotesWindowsArguments() {
  QCOMPARE(ShellCli::quoteWindowsArgument(QStringLiteral("plain")), QStringLiteral("plain"));
  QCOMPARE(ShellCli::quoteWindowsArgument(QStringLiteral("C:/a b/clip.mp4")), QStringLiteral("\"C:/a b/clip.mp4\""));
  QCOMPARE(ShellCli::quoteWindowsArgument(QString()), QStringLiteral("\"\""));
  // A trailing backslash before the closing quote must be doubled.
  QCOMPARE(ShellCli::quoteWindowsArgument(QStringLiteral("C:\\Program Files\\FFChan\\")),
           QStringLiteral("\"C:\\Program Files\\FFChan\\\\\""));
  // Backslashes are only doubled when they precede a quote.
  QCOMPARE(ShellCli::quoteWindowsArgument(QStringLiteral("C:\\a\\b c")), QStringLiteral("\"C:\\a\\b c\""));
  QCOMPARE(ShellCli::quoteWindowsArgument(QStringLiteral("say \"hi\"")), QStringLiteral("\"say \\\"hi\\\"\""));
}

void TestShellIntegration::cli_buildsShellCommand() {
  QCOMPARE(ShellCli::buildShellCommand(QStringLiteral("C:\\Program Files\\FFChan\\FFChan.exe"),
                                       {QStringLiteral("--action"), QStringLiteral("mp4_h264"), QStringLiteral("%1")}),
           QStringLiteral("\"C:\\Program Files\\FFChan\\FFChan.exe\" --action mp4_h264 %1"));
  QCOMPARE(ShellCli::buildShellCommand(QStringLiteral("C:/FFChan.exe"), {QStringLiteral("%V")}),
           QStringLiteral("C:/FFChan.exe %V"));
}

void TestShellIntegration::cli_quotesPosixArguments() {
  QCOMPARE(ShellCli::quotePosixArgument(QStringLiteral("/opt/ffchan/FFChan")), QStringLiteral("/opt/ffchan/FFChan"));
  QCOMPARE(ShellCli::quotePosixArgument(QStringLiteral("/opt/FF Chan/FFChan")),
           QStringLiteral("\"/opt/FF Chan/FFChan\""));
  QCOMPARE(ShellCli::quotePosixArgument(QStringLiteral("/opt/\"odd\"/FFChan")),
           QStringLiteral("\"/opt/\\\"odd\\\"/FFChan\""));
}

void TestShellIntegration::settings_roundTripResidentKeys() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  SettingsStore src;
  src.setValue(QStringLiteral("tray/enabled"), QStringLiteral("false"));
  src.setValue(QStringLiteral("tray/close-to-tray"), QStringLiteral("true"));
  src.setValue(QStringLiteral("tray/close-prompted"), QStringLiteral("true"));
  src.setValue(QStringLiteral("tray/start-minimized"), QStringLiteral("true"));
  src.setValue(QStringLiteral("tray/autostart"), QStringLiteral("true"));
  src.setValue(QStringLiteral("widget/enabled"), QStringLiteral("true"));
  src.setValue(QStringLiteral("widget/x"), QStringLiteral("120"));
  src.setValue(QStringLiteral("widget/y"), QStringLiteral("240"));
  src.setValue(QStringLiteral("shell/context-menu"), QStringLiteral("true"));

  SettingsManager manager;
  const QString yamlPath = dir.filePath(QStringLiteral("ffchan_config.yaml"));
  QVERIFY(manager.saveYaml(yamlPath, src));

  SettingsStore reloaded;
  QVERIFY(manager.loadYaml(yamlPath, reloaded));
  QCOMPARE(reloaded.value(QStringLiteral("tray/enabled")).toString(), QStringLiteral("false"));
  QCOMPARE(reloaded.value(QStringLiteral("tray/close-to-tray")).toString(), QStringLiteral("true"));
  QCOMPARE(reloaded.value(QStringLiteral("tray/close-prompted")).toString(), QStringLiteral("true"));
  QCOMPARE(reloaded.value(QStringLiteral("tray/start-minimized")).toString(), QStringLiteral("true"));
  QCOMPARE(reloaded.value(QStringLiteral("tray/autostart")).toString(), QStringLiteral("true"));
  QCOMPARE(reloaded.value(QStringLiteral("widget/enabled")).toString(), QStringLiteral("true"));
  QCOMPARE(reloaded.value(QStringLiteral("widget/x")).toString(), QStringLiteral("120"));
  QCOMPARE(reloaded.value(QStringLiteral("widget/y")).toString(), QStringLiteral("240"));
  QCOMPARE(reloaded.value(QStringLiteral("shell/context-menu")).toString(), QStringLiteral("true"));
}

void TestShellIntegration::settings_widgetPositionIsClamped() {
  setSetting(QStringLiteral("widget/x"), QStringLiteral("not-a-number"));
  QCOMPARE(getSetting(QStringLiteral("widget/x")), QStringLiteral("-1"));
  setSetting(QStringLiteral("widget/y"), 99999999);
  QCOMPARE(getSetting(QStringLiteral("widget/y")), QStringLiteral("100000"));
  setSetting(QStringLiteral("widget/y"), -42);
  QCOMPARE(getSetting(QStringLiteral("widget/y")), QStringLiteral("-1"));
}

void TestShellIntegration::registry_contextMenuIsWindowsOnly() {
  ShellMenuLabels labels;
  labels.root = QStringLiteral("FFChan");
  labels.open = QStringLiteral("Open");
#ifdef Q_OS_WIN
  QVERIFY(ShellRegistry::contextMenuSupported());
#else
  QVERIFY(!ShellRegistry::contextMenuSupported());
  const ShellRegistry::ContextMenuResult result =
      ShellRegistry::registerContextMenu(QStringLiteral("/opt/FFChan"), labels);
  QVERIFY(!result.classic);
  QVERIFY(!result.win11);
  QVERIFY(!result.error.isEmpty());
  // The Windows 11 handler is a Windows-only COM DLL.
  QVERIFY(!ShellRegistry::win11MenuAvailable(QStringLiteral("/opt/FFChan")));
  QVERIFY(!ShellRegistry::win11MenuRegisteredFor(QStringLiteral("/opt/FFChan")));
#endif
}

void TestShellIntegration::registry_autostartRoundTripsOnLinux() {
#if defined(Q_OS_LINUX)
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QByteArray previous = qgetenv("XDG_CONFIG_HOME");
  qputenv("XDG_CONFIG_HOME", dir.path().toUtf8());

  const QString exe = QStringLiteral("/opt/FF Chan/FFChan");
  QVERIFY(ShellRegistry::autostartSupported());
  QVERIFY(ShellRegistry::autostartCommand().isEmpty());
  QString error;
  QVERIFY2(ShellRegistry::setAutostart(true, exe, &error), qPrintable(error));
  QCOMPARE(ShellRegistry::autostartCommand(), ShellRegistry::autostartCommandFor(exe));
  QVERIFY(QFile::exists(QDir(dir.path()).filePath(QStringLiteral("autostart/ffchan.desktop"))));
  QVERIFY2(ShellRegistry::setAutostart(false, exe, &error), qPrintable(error));
  QVERIFY(ShellRegistry::autostartCommand().isEmpty());

  if (previous.isEmpty())
    qunsetenv("XDG_CONFIG_HOME");
  else
    qputenv("XDG_CONFIG_HOME", previous);
#else
  QSKIP("Linux only: the Windows autostart entry is a real HKCU registry value");
#endif
}

void TestShellIntegration::integration_contextMenuPlatformBehaviour() {
  ShellIntegration shell(nullptr);
  QVERIFY(!ShellIntegration::executablePath().isEmpty());
#ifdef Q_OS_LINUX
  // The facade writes native menu files under XDG_DATA_HOME / XDG_CONFIG_HOME;
  // keep the real home clean and pin detection to a single backend.
  QTemporaryDir dataDir;
  QTemporaryDir configDir;
  QVERIFY(dataDir.isValid());
  QVERIFY(configDir.isValid());
  ScopedEnv dataHome("XDG_DATA_HOME", dataDir.path().toUtf8());
  ScopedEnv configHome("XDG_CONFIG_HOME", configDir.path().toUtf8());
  ScopedEnv desktop("XDG_CURRENT_DESKTOP", QByteArrayLiteral("XFCE"));
  ScopedEnv path("PATH", QByteArray());

  QVERIFY(shell.contextMenuSupported());
  QVERIFY(!shell.contextMenuRegistered());
  QVERIFY(shell.setContextMenuEnabled(true));
  QVERIFY(shell.contextMenuRegistered());
  QVERIFY(!shell.contextMenuBackends().isEmpty());
  QVERIFY(shell.contextMenuError().isEmpty());
  QVERIFY(shell.setContextMenuEnabled(false));
  QVERIFY(!shell.contextMenuRegistered());
  // The persisted flag must follow the real state, not the request.
  QCOMPARE(getSetting(QStringLiteral("shell/context-menu")), QStringLiteral("false"));
#elif defined(Q_OS_WIN)
  QSKIP("Windows registry registration needs a real Explorer; it is covered by the shell handler host");
#endif
}

QTEST_MAIN(TestShellIntegration)
#include "tst_shell_integration.moc"
