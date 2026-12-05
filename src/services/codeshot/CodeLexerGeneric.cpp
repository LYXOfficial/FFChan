#include "services/codeshot/CodeShotInternal.h"

namespace FFChan {
namespace codeshot {

void lexCssLine(const QString &line, const LangDef &lang, LexState &state, QVector<Span> &spans) {
  const int n = line.size();
  int i = 0;

  while (i < n) {
    if (state.inBlockComment) {
      const int end = line.indexOf(state.blockEnd, i);
      if (end < 0) {
        appendSpan(spans, i, n - i, Role::Comment);
        i = n;
      } else {
        appendSpan(spans, i, end + state.blockEnd.size() - i, Role::Comment);
        i = end + state.blockEnd.size();
        state.inBlockComment = false;
      }
      continue;
    }

    if (!lang.blockStart.isEmpty() && startsWith(line, i, lang.blockStart)) {
      const int end = line.indexOf(lang.blockEnd, i + lang.blockStart.size());
      if (end < 0) {
        appendSpan(spans, i, n - i, Role::Comment);
        state.inBlockComment = true;
        state.blockEnd = lang.blockEnd;
        i = n;
      } else {
        appendSpan(spans, i, end + lang.blockEnd.size() - i, Role::Comment);
        i = end + lang.blockEnd.size();
      }
      continue;
    }

    if (!lang.lineComment.isEmpty() && startsWith(line, i, lang.lineComment)) {
      appendSpan(spans, i, n - i, Role::Comment);
      break;
    }

    const QChar c = line.at(i);

    if (c == QLatin1Char('"') || c == QLatin1Char('\'')) {
      const QChar quote = c;
      int j = i + 1;
      while (j < n) {
        if (line.at(j) == QLatin1Char('\\')) {
          j += 2;
          continue;
        }
        if (line.at(j) == quote) {
          ++j;
          break;
        }
        ++j;
      }
      j = qMin(j, n);
      appendSpan(spans, i, j - i, Role::String);
      i = j;
      continue;
    }

    if (c == QLatin1Char('{')) {
      state.cssInBlock = true;
      appendSpan(spans, i, 1, Role::Text);
      ++i;
      continue;
    }
    if (c == QLatin1Char('}')) {
      state.cssInBlock = false;
      appendSpan(spans, i, 1, Role::Text);
      ++i;
      continue;
    }

    if (c == QLatin1Char('@')) {
      int j = i + 1;
      while (j < n && (isIdentPart(line.at(j)) || line.at(j) == QLatin1Char('-')))
        ++j;
      if (j > i + 1) {
        const QString word = line.mid(i + 1, j - i - 1);
        appendSpan(spans, i, j - i,
                   listContains(lang.keywords, word, lang.caseInsensitive) ? Role::Keyword : Role::Function);
        i = j;
        continue;
      }
    }

    if (c == QLatin1Char('$')) {
      int j = i + 1;
      if (j < n && line.at(j) == QLatin1Char('{')) {
        const int end = line.indexOf(QLatin1Char('}'), j + 1);
        j = end > 0 ? end + 1 : n;
      } else {
        while (j < n && isIdentPart(line.at(j)))
          ++j;
      }
      if (j > i + 1) {
        appendSpan(spans, i, j - i, Role::Type);
        i = j;
        continue;
      }
    }

    if (startsWith(line, i, QStringLiteral("--"))) {
      int j = i + 2;
      while (j < n && (isIdentPart(line.at(j)) || line.at(j) == QLatin1Char('-')))
        ++j;
      appendSpan(spans, i, j - i, Role::Type);
      i = j;
      continue;
    }

    if (c == QLatin1Char('#')) {
      int j = i + 1;
      while (j < n && isHexDigit(line.at(j)))
        ++j;
      const int hexLength = j - i - 1;
      if ((hexLength == 3 || hexLength == 4 || hexLength == 6 || hexLength == 8) &&
          (j >= n || !isIdentPart(line.at(j)))) {
        appendSpan(spans, i, j - i, Role::Number);
        i = j;
        continue;
      }
      while (j < n && (isIdentPart(line.at(j)) || line.at(j) == QLatin1Char('-')))
        ++j;
      if (j > i + 1) {
        appendSpan(spans, i, j - i, Role::Function); // #id selector
        i = j;
        continue;
      }
    }

    if (c == QLatin1Char('!')) {
      int j = i + 1;
      while (j < n && line.at(j).isSpace())
        ++j;
      int k = j;
      while (k < n && isIdentPart(line.at(k)))
        ++k;
      if (k > j) {
        appendSpan(spans, i, k - i, Role::Keyword); // !important
        i = k;
        continue;
      }
    }

    if (c.isDigit() || (c == QLatin1Char('.') && i + 1 < n && line.at(i + 1).isDigit())) {
      int j = i;
      while (j < n && (line.at(j).isDigit() || line.at(j) == QLatin1Char('.')))
        ++j;
      while (j < n && (line.at(j).isLetter() || line.at(j) == QLatin1Char('%')))
        ++j;
      appendSpan(spans, i, j - i, Role::Number);
      i = j;
      continue;
    }

    if (c == QLatin1Char('.')) {
      int j = i + 1;
      while (j < n && (isIdentPart(line.at(j)) || line.at(j) == QLatin1Char('-')))
        ++j;
      if (j > i + 1) {
        appendSpan(spans, i, j - i, Role::Function); // .class selector
        i = j;
        continue;
      }
    }

    if (c == QLatin1Char(':')) {
      int j = i + 1;
      if (j < n && line.at(j) == QLatin1Char(':'))
        ++j;
      while (j < n && (isIdentPart(line.at(j)) || line.at(j) == QLatin1Char('-')))
        ++j;
      if (j > i + 1) {
        appendSpan(spans, i, j - i, Role::Keyword); // :hover / ::after
        i = j;
        continue;
      }
    }

    if (c == QLatin1Char('-') && i + 1 < n && line.at(i + 1).isLetter()) {
      int j = i + 1;
      while (j < n && (isIdentPart(line.at(j)) || line.at(j) == QLatin1Char('-')))
        ++j;
      const QString word = line.mid(i, j - i);
      Role role = Role::Text;
      int k = j;
      while (k < n && line.at(k).isSpace())
        ++k;
      if (state.cssInBlock && k < n && line.at(k) == QLatin1Char(':'))
        role = Role::Type; // -webkit-* property
      else if (k < n && line.at(k) == QLatin1Char('('))
        role = Role::Function;
      else if (!word.isEmpty())
        role = state.cssInBlock ? Role::Text : Role::Type;
      appendSpan(spans, i, j - i, role);
      i = j;
      continue;
    }

    if (isIdentStart(c)) {
      int j = i + 1;
      while (j < n && (isIdentPart(line.at(j)) || line.at(j) == QLatin1Char('-')))
        ++j;
      const QString word = line.mid(i, j - i);
      Role role = Role::Text;
      if (listContains(lang.keywords, word, lang.caseInsensitive)) {
        role = Role::Keyword;
      } else if (listContains(lang.constants, word, lang.caseInsensitive)) {
        role = Role::Number;
      } else {
        int k = j;
        while (k < n && line.at(k).isSpace())
          ++k;
        const bool followedByColon = k < n && line.at(k) == QLatin1Char(':');
        const bool followedByParen = k < n && line.at(k) == QLatin1Char('(');
        if (state.cssInBlock) {
          if (followedByColon) {
            role = Role::Type; // property name
          } else if (followedByParen) {
            role = Role::Function;
          }
        } else {
          // Outside a declaration block identifiers are element / attribute
          // selectors (functions such as url(...) still get the function role).
          role = followedByParen ? Role::Function : Role::Type;
        }
      }
      appendSpan(spans, i, j - i, role);
      i = j;
      continue;
    }

    appendSpan(spans, i, 1, Role::Text);
    ++i;
  }
}

void lexGenericLine(const QString &line, const LangDef &lang, LexState &state, QVector<Span> &spans) {
  const int n = line.size();
  int i = 0;

  int first = 0;
  while (first < n && line.at(first).isSpace())
    ++first;

  if (lang.iniSections && first < n && line.at(first) == QLatin1Char('[')) {
    const int close = line.indexOf(QLatin1Char(']'), first + 1);
    if (close > first) {
      appendSpan(spans, 0, first, Role::Text);
      appendSpan(spans, first, close + 1 - first, Role::Keyword);
      appendSpan(spans, close + 1, n - close - 1, Role::Text);
      return;
    }
  }

  if (lang.hashPreproc && first < n && line.at(first) == QLatin1Char('#')) {
    int j = first + 1;
    while (j < n && (line.at(j).isLetterOrNumber() || line.at(j) == QLatin1Char('_')))
      ++j;
    appendSpan(spans, first, j - first, Role::Preprocessor);
    i = j;
    int includeStart = j;
    while (includeStart < n && line.at(includeStart).isSpace())
      ++includeStart;
    if (includeStart < n && line.at(includeStart) == QLatin1Char('<')) {
      const int end = line.indexOf(QLatin1Char('>'), includeStart + 1);
      if (end > 0) {
        appendSpan(spans, j, includeStart - j, Role::Text);
        appendSpan(spans, includeStart, end + 1 - includeStart, Role::String);
        i = end + 1;
      }
    }
  }

  while (i < n) {
    if (state.inTripleString) {
      const QString triple = QString(state.tripleQuote).repeated(3);
      const int end = line.indexOf(triple, i);
      if (end < 0) {
        appendSpan(spans, i, n - i, Role::String);
        i = n;
      } else {
        appendSpan(spans, i, end + 3 - i, Role::String);
        i = end + 3;
        state.inTripleString = false;
      }
      continue;
    }

    if (state.inBlockComment) {
      const int end = line.indexOf(state.blockEnd, i);
      if (end < 0) {
        appendSpan(spans, i, n - i, Role::Comment);
        i = n;
      } else {
        appendSpan(spans, i, end + state.blockEnd.size() - i, Role::Comment);
        i = end + state.blockEnd.size();
        state.inBlockComment = false;
      }
      continue;
    }

    if ((!lang.lineComment.isEmpty() && startsWith(line, i, lang.lineComment)) ||
        (!lang.altLineComment.isEmpty() && startsWith(line, i, lang.altLineComment))) {
      appendSpan(spans, i, n - i, Role::Comment);
      i = n;
      continue;
    }

    if (!lang.blockStart.isEmpty() && startsWith(line, i, lang.blockStart)) {
      const int end = line.indexOf(lang.blockEnd, i + lang.blockStart.size());
      if (end < 0) {
        appendSpan(spans, i, n - i, Role::Comment);
        state.inBlockComment = true;
        state.blockEnd = lang.blockEnd;
        i = n;
      } else {
        appendSpan(spans, i, end + lang.blockEnd.size() - i, Role::Comment);
        i = end + lang.blockEnd.size();
      }
      continue;
    }

    if (lang.tripleQuotes && i + 2 < n) {
      const QString triple = line.mid(i, 3);
      if (triple == QStringLiteral("\"\"\"") || triple == QStringLiteral("'''")) {
        const QChar quote = line.at(i);
        const QString closing = QString(quote).repeated(3);
        const int end = line.indexOf(closing, i + 3);
        if (end < 0) {
          appendSpan(spans, i, n - i, Role::String);
          state.inTripleString = true;
          state.tripleQuote = quote;
          i = n;
        } else {
          appendSpan(spans, i, end + 3 - i, Role::String);
          i = end + 3;
        }
        continue;
      }
    }

    if (!lang.quotes.isEmpty() && lang.quotes.contains(QString(line.at(i)))) {
      const QChar quote = line.at(i);
      const bool rawQuote = quote == QLatin1Char('`');
      int j = i + 1;
      bool closed = false;
      while (j < n) {
        if (!rawQuote && line.at(j) == QLatin1Char('\\')) {
          j += 2;
          continue;
        }
        if (line.at(j) == quote) {
          ++j;
          closed = true;
          break;
        }
        ++j;
      }
      j = qMin(j, n);
      Role role = Role::String;
      if (closed && lang.jsonKeys) {
        int k = j;
        while (k < n && line.at(k).isSpace())
          ++k;
        if (k < n && line.at(k) == QLatin1Char(':'))
          role = Role::Type;
      }
      appendSpan(spans, i, j - i, role);
      i = j;
      continue;
    }

    if (lang.dollarVars && line.at(i) == QLatin1Char('$')) {
      int j = i + 1;
      if (j < n && line.at(j) == QLatin1Char('{')) {
        const int end = line.indexOf(QLatin1Char('}'), j + 1);
        j = end > 0 ? end + 1 : n;
      } else if (j < n && line.at(j) == QLatin1Char('(')) {
        const int end = line.indexOf(QLatin1Char(')'), j + 1);
        j = end > 0 ? end + 1 : n;
      } else if (j < n && QStringLiteral("@<^?*+%").contains(line.at(j))) {
        ++j; // Makefile automatic variables ($@, $<, $^ ...)
      } else {
        while (j < n && isIdentPart(line.at(j)))
          ++j;
      }
      appendSpan(spans, i, j - i, Role::Type);
      i = j;
      continue;
    }

    if (lang.atDecorator && line.at(i) == QLatin1Char('@')) {
      int j = i + 1;
      while (j < n && isIdentPart(line.at(j)))
        ++j;
      if (j > i + 1) {
        const QString word = line.mid(i + 1, j - i - 1);
        appendSpan(spans, i, j - i,
                   listContains(lang.keywords, word, lang.caseInsensitive) ? Role::Keyword : Role::Function);
        i = j;
        continue;
      }
    }

    if (line.at(i).isDigit() || (line.at(i) == QLatin1Char('.') && i + 1 < n && line.at(i + 1).isDigit())) {
      int j = i;
      if (line.mid(i, 2).compare(QStringLiteral("0x"), Qt::CaseInsensitive) == 0) {
        j = i + 2;
        while (j < n && isHexDigit(line.at(j)))
          ++j;
      } else {
        while (j < n && (line.at(j).isDigit() || line.at(j) == QLatin1Char('.')))
          ++j;
        if (j < n && (line.at(j) == QLatin1Char('e') || line.at(j) == QLatin1Char('E'))) {
          ++j;
          if (j < n && (line.at(j) == QLatin1Char('+') || line.at(j) == QLatin1Char('-')))
            ++j;
          while (j < n && line.at(j).isDigit())
            ++j;
        }
      }
      while (j < n && QStringLiteral("fFuUlLdD").contains(line.at(j)))
        ++j;
      appendSpan(spans, i, j - i, Role::Number);
      i = j;
      continue;
    }

    if (isIdentStart(line.at(i))) {
      int j = i + 1;
      while (j < n && isIdentPart(line.at(j)))
        ++j;
      const QString word = line.mid(i, j - i);
      Role role = Role::Text;
      if (listContains(lang.keywords, word, lang.caseInsensitive)) {
        role = Role::Keyword;
      } else if (listContains(lang.constants, word, lang.caseInsensitive)) {
        role = Role::Number;
      } else if (listContains(lang.types, word, lang.caseInsensitive)) {
        role = Role::Type;
      } else {
        int k = j;
        while (k < n && line.at(k).isSpace())
          ++k;
        const bool followedByParen = k < n && line.at(k) == QLatin1Char('(');
        const bool followedByColon = k < n && line.at(k) == QLatin1Char(':');
        const bool followedByEquals = k < n && line.at(k) == QLatin1Char('=');
        if ((lang.yamlKeys && followedByColon && first == i) || (lang.tomlKeys && followedByEquals) ||
            (lang.iniKeys && followedByEquals) || (lang.cssProps && followedByColon)) {
          role = Role::Type;
        } else if (lang.makefileTargets && followedByColon && first == i) {
          role = Role::Keyword;
        } else if (followedByParen) {
          role = Role::Function;
        }
      }
      appendSpan(spans, i, j - i, role);
      i = j;
      continue;
    }

    appendSpan(spans, i, 1, Role::Text);
    ++i;
  }
}

} // namespace codeshot
} // namespace FFChan
