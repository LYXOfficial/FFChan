#pragma once

#include <QRegularExpression>
#include <QString>
#include <QStringList>

namespace FFChan {

/**
 * @brief Normalize raw stderr/stdout captured from an external converter.
 *
 * PowerShell (the Windows Office-COM bridge) writes a CLIXML document to stderr whenever
 * the stream is redirected:
 *
 *   #< CLIXML
 *   <Objs Version="1.1.0.1" xmlns="..."><Obj S="progress" RefId="0">...</Obj>
 *   <Obj S="error" RefId="0"><S S="Error">Exception calling "Open" ...</S></Objs>
 *
 * Pasting that wall of XML into the task details pane is useless for users, so this helper
 * extracts the human-readable error strings, decodes the _xHHHH_ escapes and returns a short
 * plain-text message. Anything else (LibreOffice/Pandoc/WPS stderr) is only trimmed and capped.
 */
inline QString decodePowerShellClixml(const QString &raw) {
  QStringList messages;
  static const QRegularExpression streamRe(QString::fromLatin1(R"rx(<S\s+S="(?:Error|Warning)">(.*?)</S>)rx"),
                                           QRegularExpression::DotMatchesEverythingOption);
  auto it = streamRe.globalMatch(raw);
  while (it.hasNext()) {
    const QRegularExpressionMatch match = it.next();
    QString text = match.captured(1);
    // CLIXML escapes CR/LF/TAB as _x000D_/_x000A_/_x0009_; some versions use the
    // lowercase hex form, so decode any 4-digit code unit.
    static const QRegularExpression escapeRe(QString::fromLatin1(R"(_x([0-9A-Fa-f]{4})_)"));
    QString decoded;
    int last = 0;
    auto esc = escapeRe.globalMatch(text);
    while (esc.hasNext()) {
      const QRegularExpressionMatch em = esc.next();
      decoded += text.mid(last, em.capturedStart() - last);
      bool ok = false;
      const ushort code = em.captured(1).toUShort(&ok, 16);
      if (ok)
        decoded += QChar(code);
      last = em.capturedEnd();
    }
    decoded += text.mid(last);
    text = decoded;

    // Decode the XML entities PowerShell leaves behind.
    static const QRegularExpression entityRe(
        QString::fromLatin1(R"(&(?:#x([0-9A-Fa-f]+)|#([0-9]+)|(lt)|(gt)|(amp)|(quot)|(apos));)"));
    QString unescaped;
    last = 0;
    auto ent = entityRe.globalMatch(text);
    while (ent.hasNext()) {
      const QRegularExpressionMatch em = ent.next();
      unescaped += text.mid(last, em.capturedStart() - last);
      if (!em.captured(1).isEmpty())
        unescaped += QChar(static_cast<ushort>(em.captured(1).toUShort(nullptr, 16)));
      else if (!em.captured(2).isEmpty())
        unescaped += QChar(static_cast<ushort>(em.captured(2).toUShort(nullptr, 10)));
      else if (!em.captured(3).isEmpty())
        unescaped += QLatin1Char('<');
      else if (!em.captured(4).isEmpty())
        unescaped += QLatin1Char('>');
      else if (!em.captured(5).isEmpty())
        unescaped += QLatin1Char('&');
      else if (!em.captured(6).isEmpty())
        unescaped += QLatin1Char('"');
      else if (!em.captured(7).isEmpty())
        unescaped += QLatin1Char('\'');
      last = em.capturedEnd();
    }
    unescaped += text.mid(last);

    for (QString &line : unescaped.split(QLatin1Char('\n'))) {
      const QString trimmed = line.trimmed();
      if (!trimmed.isEmpty())
        messages << trimmed;
    }
  }
  return messages.join(QLatin1Char('\n'));
}

inline QString cleanEngineOutput(const QString &raw, int maxChars = 4000) {
  QString text = raw;
  if (text.contains(QStringLiteral("CLIXML")) || text.contains(QStringLiteral("<Objs"))) {
    const QString decoded = decodePowerShellClixml(text);
    // No <S S="Error"> stream (only progress records): drop the whole payload so the caller
    // can fall back to a generic "conversion failed (exit=N)" message.
    text = decoded;
  }

  // Strip Mesa/Rusticl OpenCL driver banners (single-line or wrapped across lines)
  // emitted on some Linux LibreOffice builds so the actual failure stays visible.
  static const QRegularExpression rusticlBannerRe(QStringLiteral(R"(===\s*Rusticl(?:\s+perf)?\s+warning:.*?===)"),
                                                  QRegularExpression::DotMatchesEverythingOption);
  text.remove(rusticlBannerRe);

  QStringList lines;
  for (const QString &line : text.split(QLatin1Char('\n'))) {
    const QString trimmed = line.trimmed();
    if (trimmed.isEmpty() || trimmed.startsWith(QStringLiteral("=== Rusticl")))
      continue;
    lines << trimmed;
  }
  text = lines.join(QLatin1Char('\n')).trimmed();
  if (maxChars > 0 && text.size() > maxChars) {
    text = text.left(maxChars);
    text += QStringLiteral("…");
  }
  return text;
}

} // namespace FFChan
