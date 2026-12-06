#include "core/shell/ShellCli.h"

#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>
#include <QUrl>

namespace FFChan {
namespace ShellCli {

namespace {

// Preset ids come from the command line (Explorer verb, second instance), so
// only the ids FFChan itself writes are accepted.
bool isSafeAction(const QString &action) {
  static const QRegularExpression pattern(QStringLiteral("^[A-Za-z0-9_]{1,32}$"));
  return pattern.match(action).hasMatch();
}

// Converts file:// URIs (e.g. %U in .desktop files or desktop-icon drops) to
// local paths and resolves existing relative paths against the caller's cwd so
// second-instance forwarding stays valid regardless of the running instance's cwd.
QString normalizeInputPath(const QString &raw) {
  QString resolved = raw;
  if (raw.startsWith(QLatin1String("file:"), Qt::CaseInsensitive)) {
    const QUrl url(raw);
    if (url.isValid() && url.isLocalFile())
      resolved = url.toLocalFile();
  }
  const QFileInfo info(resolved);
  return info.exists() ? info.absoluteFilePath() : resolved;
}

} // namespace

Request parseCommandLine(const QStringList &arguments) {
  Request request;
  bool optionsEnded = false;
  for (int i = 1; i < arguments.size(); ++i) { // index 0 is the program name
    const QString &arg = arguments.at(i);
    if (!optionsEnded && arg == QLatin1String("--")) {
      optionsEnded = true;
      continue;
    }
    if (!optionsEnded && arg.startsWith(QLatin1Char('-')) && arg.length() > 1) {
      if (arg == QLatin1String("--action")) {
        if (i + 1 < arguments.size())
          request.action = arguments.at(++i);
      } else if (arg.startsWith(QLatin1String("--action="))) {
        request.action = arg.mid(9);
      } else if (arg == QLatin1String("--tray") || arg == QLatin1String("--hidden") ||
                 arg == QLatin1String("--minimized")) {
        request.hidden = true;
      }
      continue; // every other switch belongs to Qt / the window manager
    }
    if (!arg.isEmpty())
      request.files.append(normalizeInputPath(arg));
  }
  request.action = request.action.trimmed();
  if (!isSafeAction(request.action))
    request.action.clear();
  return request;
}

QStringList expandRequestPaths(const QStringList &paths, int limit) {
  QStringList out;
  QSet<QString> seen;
  if (limit <= 0)
    return out;
  const auto append = [&out, &seen, limit](const QString &path) {
    if (out.size() >= limit || seen.contains(path))
      return;
    seen.insert(path);
    out.append(path);
  };
  for (const QString &raw : paths) {
    if (out.size() >= limit)
      break;
    const QFileInfo info(normalizeInputPath(raw));
    if (!info.exists())
      continue;
    if (!info.isDir()) {
      append(info.absoluteFilePath());
      continue;
    }
    const QDir dir(info.absoluteFilePath());
    const QFileInfoList entries = dir.entryInfoList(QDir::Files | QDir::NoDotAndDotDot | QDir::Readable, QDir::Name);
    for (const QFileInfo &entry : entries) {
      if (out.size() >= limit)
        break;
      if (entry.isHidden())
        continue;
      append(entry.absoluteFilePath());
    }
  }
  return out;
}

QString quoteWindowsArgument(const QString &argument) {
  const bool needsQuotes = argument.isEmpty() || argument.contains(QLatin1Char(' ')) ||
                           argument.contains(QLatin1Char('\t')) || argument.contains(QLatin1Char('"'));
  if (!needsQuotes)
    return argument;

  QString out = QStringLiteral("\"");
  int backslashes = 0;
  for (const QChar ch : argument) {
    if (ch == QLatin1Char('\\')) {
      ++backslashes;
      continue;
    }
    if (ch == QLatin1Char('"')) {
      out += QString(backslashes * 2 + 1, QLatin1Char('\\'));
    } else {
      out += QString(backslashes, QLatin1Char('\\'));
    }
    out += ch;
    backslashes = 0;
  }
  out += QString(backslashes * 2, QLatin1Char('\\'));
  out += QLatin1Char('"');
  return out;
}

QString buildShellCommand(const QString &program, const QStringList &arguments) {
  QStringList parts{quoteWindowsArgument(program)};
  for (const QString &argument : arguments)
    parts.append(quoteWindowsArgument(argument));
  return parts.join(QLatin1Char(' '));
}

QString quotePosixArgument(const QString &argument) {
  if (!argument.isEmpty() && !argument.contains(QRegularExpression(QStringLiteral(R"([\s"'$`\\])"))))
    return argument;
  QString escaped = argument;
  escaped.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
  escaped.replace(QLatin1Char('"'), QStringLiteral("\\\""));
  return QLatin1Char('"') + escaped + QLatin1Char('"');
}

} // namespace ShellCli
} // namespace FFChan
