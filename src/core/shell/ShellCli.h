#pragma once

#include <QString>
#include <QStringList>

namespace FFChan {
namespace ShellCli {

// A parsed FFChan command line: files to open, an optional quick action (a
// Convert-page preset id such as "mp4_h264") and whether the main window must
// start hidden (background residency / autostart launches).
struct Request {
  QStringList files;
  QString action;
  bool hidden = false;
};

// Parses QCoreApplication::arguments() (argv[0] included). Unknown options are
// ignored instead of being mistaken for file names, because Qt keeps its own
// switches (-platform, -style, ...) in that list; "--" ends option parsing.
Request parseCommandLine(const QStringList &arguments);

// Expands directories one level deep (Explorer hands a folder to the "open"
// verb) and drops paths that do not exist. Order is preserved and the result
// is capped at |limit| entries so a huge folder cannot flood the queue.
QStringList expandRequestPaths(const QStringList &paths, int limit = 500);

// Quotes one argument for a Windows command line (MSVCRT rules: backslashes
// before a quote are doubled, a trailing backslash run is doubled as well).
QString quoteWindowsArgument(const QString &argument);

// Full command line for a registry verb / autostart entry.
QString buildShellCommand(const QString &program, const QStringList &arguments);

// Quotes one argument for a POSIX shell / desktop-file Exec line.
QString quotePosixArgument(const QString &argument);

} // namespace ShellCli
} // namespace FFChan
