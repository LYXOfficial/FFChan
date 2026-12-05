#include "services/codeshot/CodeShotInternal.h"

#include <QTextBlock>
#include <QTextCharFormat>
#include <QTextDocument>
#include <QTextLayout>

#include <qsourcehighliter.h>

#include <QHash>
#include <QColor>
#include <QVector>

#include <optional>
#include <utility>

namespace FFChan {
namespace codeshot {

namespace {

// Languages whose token stream starts from the vendored QSourceHighlite engine.
// The FFChan lexer still runs and supplies every character the library does not
// format (its CodeBlock format), which keeps the formats upstream misses
// (HTML comments, INI keys, CSS selectors, Python triple-quoted strings, ...)
// exactly as before while the library drives keyword/string/comment/type/
// number/builtin recognition.
std::optional<QSourceHighlite::QSourceHighliter::Language> libraryLanguageFor(const QString &id) {
  using Highlighter = QSourceHighlite::QSourceHighliter;
  static const QHash<QString, Highlighter::Language> languages = {
      {QStringLiteral("c"), Highlighter::CodeC},           {QStringLiteral("cpp"), Highlighter::CodeCpp},
      {QStringLiteral("csharp"), Highlighter::CodeCSharp}, {QStringLiteral("cmake"), Highlighter::CodeCMake},
      {QStringLiteral("css"), Highlighter::CodeCSS},       {QStringLiteral("go"), Highlighter::CodeGo},
      {QStringLiteral("html"), Highlighter::CodeXML},      {QStringLiteral("xml"), Highlighter::CodeXML},
      {QStringLiteral("ini"), Highlighter::CodeINI},       {QStringLiteral("java"), Highlighter::CodeJava},
      {QStringLiteral("javascript"), Highlighter::CodeJs}, {QStringLiteral("typescript"), Highlighter::CodeTypeScript},
      {QStringLiteral("json"), Highlighter::CodeJSON},     {QStringLiteral("makefile"), Highlighter::CodeMake},
      {QStringLiteral("php"), Highlighter::CodePHP},       {QStringLiteral("python"), Highlighter::CodePython},
      {QStringLiteral("rust"), Highlighter::CodeRust},     {QStringLiteral("sql"), Highlighter::CodeSQL},
      {QStringLiteral("shell"), Highlighter::CodeBash},    {QStringLiteral("yaml"), Highlighter::CodeYAML},
  };
  const auto it = languages.constFind(id);
  if (it == languages.constEnd())
    return std::nullopt;
  return it.value();
}

// The highlighter is created with its single Monokai theme; only the colour of
// each format range is used, to recover the token role. FFChan's own themes
// then decide the real colour. Unknown/block colours map to Text so the FFChan
// lexer still provides the role for that character.
Role roleForLibraryFormat(const QTextCharFormat &format) {
  if (format.background().style() != Qt::NoBrush)
    return Role::Number; // css "color: #hex" swatch
  static const QHash<QRgb, Role> roles = {
      {qRgb(249, 38, 114), Role::Keyword},  // keyword / other
      {qRgb(230, 219, 116), Role::String},  // string
      {qRgb(117, 113, 94), Role::Comment},  // comment
      {qRgb(102, 217, 239), Role::Type},    // type
      {qRgb(174, 129, 255), Role::Number},  // numeric literal
      {qRgb(166, 226, 46), Role::Function}, // builtin
      {qRgb(227, 226, 214), Role::Text},    // block / default text
  };
  const QColor color = format.foreground().color();
  if (!color.isValid())
    return Role::Text;
  return roles.value(color.rgb(), Role::Text);
}

// Runs QSourceHighlite over an offscreen QTextDocument and merges the resulting
// QTextLayout format ranges on top of the FFChan lexer's spans. Returns false
// when the document does not round-trip (keeps the plain lexer result then).
bool overlayLibraryTokens(const PreparedText &base, QSourceHighlite::QSourceHighliter::Language language,
                          PreparedText *out) {
  QTextDocument document;
  QSourceHighlite::QSourceHighliter highlighter(&document, QSourceHighlite::QSourceHighliter::Themes::Monokai);
  highlighter.setCurrentLanguage(language);
  document.setPlainText(base.lines.join(QLatin1Char('\n')));
  highlighter.rehighlight();
  if (document.blockCount() != base.lines.size())
    return false;

  PreparedText merged;
  merged.lines = base.lines;
  merged.spans.reserve(base.lines.size());
  QTextBlock block = document.firstBlock();
  for (int index = 0; block.isValid(); block = block.next(), ++index) {
    if (index >= base.lines.size())
      return false;
    const QString text = block.text();
    if (text != base.lines.at(index))
      return false;

    QVector<Role> libraryRoles(text.size(), Role::Text);
    if (block.layout()) {
      const QVector<QTextLayout::FormatRange> ranges = block.layout()->formats();
      for (const QTextLayout::FormatRange &range : ranges) {
        if (range.length <= 0)
          continue;
        const int start = qBound(0, range.start, text.size());
        const int end = qBound(start, range.start + range.length, text.size());
        const Role role = roleForLibraryFormat(range.format);
        if (role == Role::Text)
          continue;
        for (int i = start; i < end; ++i)
          libraryRoles[i] = role;
      }
    }

    QVector<Role> lineRoles(text.size(), Role::Text);
    const QVector<Span> &fallback = base.spans.at(index);
    for (const Span &span : fallback) {
      const int start = qBound(0, span.start, text.size());
      const int end = qBound(start, span.start + span.length, text.size());
      for (int i = start; i < end; ++i)
        lineRoles[i] = span.role;
    }
    for (int i = 0; i < text.size(); ++i) {
      if (libraryRoles.at(i) != Role::Text)
        lineRoles[i] = libraryRoles.at(i);
    }

    QVector<Span> spans;
    if (!text.isEmpty()) {
      int runStart = 0;
      Role runRole = lineRoles.first();
      for (int i = 1; i <= text.size(); ++i) {
        const bool last = i == text.size();
        const Role role = last ? runRole : lineRoles.at(i);
        if (last || role != runRole) {
          appendSpan(spans, runStart, i - runStart, runRole);
          runStart = i;
          runRole = role;
        }
      }
    }
    merged.spans.append(spans);
  }
  if (merged.spans.size() != merged.lines.size())
    return false;
  *out = std::move(merged);
  return true;
}

} // namespace

void mergeLibraryTokens(const QString &languageId, PreparedText &prepared) {
  const std::optional<QSourceHighlite::QSourceHighliter::Language> language = libraryLanguageFor(languageId);
  if (!language)
    return;
  PreparedText merged;
  if (overlayLibraryTokens(prepared, *language, &merged))
    prepared = std::move(merged);
}

} // namespace codeshot
} // namespace FFChan
