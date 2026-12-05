#include "services/codeshot/CodeShotInternal.h"

namespace FFChan {
namespace codeshot {

bool startsWith(const QString &text, int pos, const QString &token) {
  if (token.isEmpty() || pos < 0 || pos + token.size() > text.size())
    return false;
  return text.mid(pos, token.size()) == token;
}

bool isIdentStart(QChar c) { return c.isLetter() || c == QLatin1Char('_') || c == QLatin1Char('$'); }

bool isIdentPart(QChar c) { return c.isLetterOrNumber() || c == QLatin1Char('_') || c == QLatin1Char('$'); }

bool isHexDigit(QChar c) {
  return c.isDigit() || (c >= QLatin1Char('a') && c <= QLatin1Char('f')) ||
         (c >= QLatin1Char('A') && c <= QLatin1Char('F'));
}

bool listContains(const QStringList &list, const QString &word, bool caseInsensitive) {
  return list.contains(word, caseInsensitive ? Qt::CaseInsensitive : Qt::CaseSensitive);
}

void appendSpan(QVector<Span> &spans, int start, int length, Role role) {
  if (length <= 0)
    return;
  if (!spans.isEmpty() && spans.last().role == role && spans.last().start + spans.last().length == start) {
    spans.last().length += length;
    return;
  }
  spans.append(Span{start, length, role});
}

namespace {

void lexMarkupLine(const QString &line, LexState &state, QVector<Span> &spans) {
  const int n = line.size();
  int i = 0;
  int textStart = 0;
  auto flushText = [&](int end) {
    if (end > textStart)
      appendSpan(spans, textStart, end - textStart, Role::Text);
  };

  while (i < n) {
    if (state.inBlockComment) {
      flushText(i);
      const int end = line.indexOf(QStringLiteral("-->"), i);
      if (end < 0) {
        appendSpan(spans, i, n - i, Role::Comment);
        i = n;
      } else {
        appendSpan(spans, i, end + 3 - i, Role::Comment);
        i = end + 3;
        state.inBlockComment = false;
      }
      textStart = i;
      continue;
    }

    if (startsWith(line, i, QStringLiteral("<!--"))) {
      flushText(i);
      const int end = line.indexOf(QStringLiteral("-->"), i + 4);
      if (end < 0) {
        appendSpan(spans, i, n - i, Role::Comment);
        state.inBlockComment = true;
        i = n;
      } else {
        appendSpan(spans, i, end + 3 - i, Role::Comment);
        i = end + 3;
      }
      textStart = i;
      continue;
    }

    if (line.at(i) == QLatin1Char('<')) {
      flushText(i);
      int j = i + 1;
      if (j < n && line.at(j) == QLatin1Char('/'))
        ++j;

      if (j < n && (line.at(j) == QLatin1Char('!') || line.at(j) == QLatin1Char('?'))) {
        int end = line.indexOf(QLatin1Char('>'), j);
        if (end < 0)
          end = n - 1;
        appendSpan(spans, i, end + 1 - i, Role::Comment);
        i = end + 1;
        textStart = i;
        continue;
      }

      const int nameStart = j;
      while (j < n) {
        const QChar c = line.at(j);
        if (c.isLetterOrNumber() || c == QLatin1Char('_') || c == QLatin1Char('-') || c == QLatin1Char(':') ||
            c == QLatin1Char('.')) {
          ++j;
        } else {
          break;
        }
      }
      appendSpan(spans, i, nameStart - i, Role::Text);
      if (j > nameStart)
        appendSpan(spans, nameStart, j - nameStart, Role::Keyword);

      while (j < n) {
        const QChar c = line.at(j);
        if (c == QLatin1Char('>')) {
          appendSpan(spans, j, 1, Role::Text);
          ++j;
          break;
        }
        if (c.isSpace() || c == QLatin1Char('/') || c == QLatin1Char('=')) {
          appendSpan(spans, j, 1, Role::Text);
          ++j;
          continue;
        }
        if (c == QLatin1Char('"') || c == QLatin1Char('\'')) {
          int end = j + 1;
          while (end < n) {
            if (line.at(end) == QLatin1Char('\\')) {
              end += 2;
              continue;
            }
            if (line.at(end) == c) {
              ++end;
              break;
            }
            ++end;
          }
          end = qMin(end, n);
          appendSpan(spans, j, end - j, Role::String);
          j = end;
          continue;
        }
        if (c.isLetter() || c == QLatin1Char('_') || c == QLatin1Char(':') || c == QLatin1Char('@') ||
            c == QLatin1Char('-')) {
          int end = j + 1;
          while (end < n) {
            const QChar part = line.at(end);
            if (part.isLetterOrNumber() || part == QLatin1Char('_') || part == QLatin1Char(':') ||
                part == QLatin1Char('@') || part == QLatin1Char('-')) {
              ++end;
            } else {
              break;
            }
          }
          appendSpan(spans, j, end - j, Role::Function);
          j = end;
          continue;
        }
        appendSpan(spans, j, 1, Role::Text);
        ++j;
      }

      i = j;
      textStart = i;
      continue;
    }

    if (line.at(i) == QLatin1Char('&')) {
      const int end = line.indexOf(QLatin1Char(';'), i + 1);
      if (end > 0 && end - i <= 12) {
        flushText(i);
        appendSpan(spans, i, end + 1 - i, Role::Number);
        i = end + 1;
        textStart = i;
        continue;
      }
    }

    ++i;
  }

  flushText(n);
}

void lexMarkdownLine(const QString &line, LexState &state, QVector<Span> &spans) {
  const int n = line.size();
  int first = 0;
  while (first < n && line.at(first).isSpace())
    ++first;
  const QString trimmed = line.mid(first);

  if (state.inMarkdownFence) {
    appendSpan(spans, 0, n, Role::String);
    if (trimmed.startsWith(QStringLiteral("```")))
      state.inMarkdownFence = false;
    return;
  }
  if (trimmed.startsWith(QStringLiteral("```")) || trimmed.startsWith(QStringLiteral("~~~"))) {
    appendSpan(spans, 0, n, Role::String);
    state.inMarkdownFence = true;
    return;
  }
  if (trimmed.startsWith(QLatin1Char('#'))) {
    appendSpan(spans, 0, n, Role::Keyword);
    return;
  }
  // Setext headings (=== / --- underline) and horizontal rules.
  if (!trimmed.isEmpty()) {
    int eq = 0;
    int dash = 0;
    for (const QChar c : trimmed) {
      if (c == QLatin1Char('='))
        ++eq;
      else if (c == QLatin1Char('-'))
        ++dash;
      else
        break;
    }
    if (eq >= 3 && eq == trimmed.size()) {
      appendSpan(spans, 0, n, Role::Keyword);
      return;
    }
    if (dash >= 3 && dash == trimmed.size()) {
      appendSpan(spans, 0, n, Role::Comment);
      return;
    }
  }
  if (trimmed.startsWith(QLatin1Char('>'))) {
    appendSpan(spans, 0, n, Role::Comment);
    return;
  }

  int marker = 0;
  if (trimmed.startsWith(QStringLiteral("- ")) || trimmed.startsWith(QStringLiteral("* ")) ||
      trimmed.startsWith(QStringLiteral("+ "))) {
    marker = 2;
  } else {
    int digits = 0;
    while (digits < trimmed.size() && trimmed.at(digits).isDigit())
      ++digits;
    if (digits > 0 && digits + 1 < trimmed.size() && trimmed.at(digits) == QLatin1Char('.') &&
        trimmed.at(digits + 1) == QLatin1Char(' ')) {
      marker = digits + 2;
    }
  }
  if (marker > 0)
    appendSpan(spans, first, marker, Role::Keyword);

  int i = first + marker;
  if (i > 0)
    appendSpan(spans, 0, i, Role::Text);
  while (i < n) {
    const QChar c = line.at(i);
    if (c == QLatin1Char('`')) {
      int end = line.indexOf(QLatin1Char('`'), i + 1);
      if (end < 0)
        end = n - 1;
      appendSpan(spans, i, end + 1 - i, Role::String);
      i = end + 1;
      continue;
    }
    if (c == QLatin1Char('[')) {
      const int close = line.indexOf(QLatin1Char(']'), i + 1);
      if (close > 0 && close + 1 < n && line.at(close + 1) == QLatin1Char('(')) {
        const int end = line.indexOf(QLatin1Char(')'), close + 2);
        if (end > 0) {
          appendSpan(spans, i, end + 1 - i, Role::Function);
          i = end + 1;
          continue;
        }
      }
    }
    if (c == QLatin1Char('*') || c == QLatin1Char('_')) {
      const QString mark = line.mid(i, 2);
      if (mark == QStringLiteral("**") || mark == QStringLiteral("__")) {
        const int end = line.indexOf(mark, i + 2);
        if (end > 0) {
          appendSpan(spans, i, end + 2 - i, Role::Keyword);
          i = end + 2;
          continue;
        }
      }
      // Single *emphasis* / _emphasis_ gets its own colour instead of blending
      // into the body text.
      const int end = line.indexOf(c, i + 1);
      if (end > i + 1) {
        appendSpan(spans, i, end + 1 - i, Role::Type);
        i = end + 1;
        continue;
      }
    }
    appendSpan(spans, i, 1, Role::Text);
    ++i;
  }
}

QString expandTabs(const QString &line, int tabSize) {
  if (!line.contains(QLatin1Char('\t')))
    return line;
  QString out;
  out.reserve(line.size() + tabSize);
  int column = 0;
  for (const QChar c : line) {
    if (c == QLatin1Char('\t')) {
      const int count = tabSize - (column % tabSize);
      out.append(QString(count, QLatin1Char(' ')));
      column += count;
    } else {
      out.append(c);
      ++column;
    }
  }
  return out;
}

} // namespace

QString escapeHtml(const QString &text) {
  QString out;
  out.reserve(text.size() + text.size() / 8);
  for (const QChar c : text) {
    switch (c.unicode()) {
    case u'&':
      out += QStringLiteral("&amp;");
      break;
    case u'<':
      out += QStringLiteral("&lt;");
      break;
    case u'>':
      out += QStringLiteral("&gt;");
      break;
    case u' ':
      out += QStringLiteral("&nbsp;");
      break;
    default:
      out += c;
      break;
    }
  }
  return out;
}

PreparedText prepareText(const QString &code, const LangDef &lang, int tabSize) {
  PreparedText prepared;
  QString normalized = code;
  normalized.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
  normalized.replace(QLatin1Char('\r'), QLatin1Char('\n'));

  QStringList raw = normalized.split(QLatin1Char('\n'));
  if (raw.size() > 1 && raw.last().isEmpty())
    raw.removeLast();
  if (raw.isEmpty())
    raw.append(QString());

  LexState state;
  prepared.lines.reserve(raw.size());
  prepared.spans.reserve(raw.size());
  for (QString line : raw) {
    line = expandTabs(line, tabSize);
    QVector<Span> lineSpans;
    if (lang.markup) {
      lexMarkupLine(line, state, lineSpans);
    } else if (lang.markdown) {
      lexMarkdownLine(line, state, lineSpans);
    } else if (lang.css) {
      lexCssLine(line, lang, state, lineSpans);
    } else {
      lexGenericLine(line, lang, state, lineSpans);
    }
    prepared.lines.append(line);
    prepared.spans.append(lineSpans);
  }

  mergeLibraryTokens(lang.id, prepared);
  return prepared;
}

} // namespace codeshot
} // namespace FFChan
