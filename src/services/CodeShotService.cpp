#include "services/CodeShotService.h"

#include "core/Sysfetch.h"

#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QHash>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QRawFont>
#include <QStringList>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextLayout>
#include <QtMath>

#include <qsourcehighliter.h>

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>

namespace FFChan {

namespace {

constexpr int kMaxCanvasDimension = 5120;
constexpr int kMaxCanvasPixels = 32000000;
constexpr int kMaxPreviewDimension = 1600;
// A long file must not be auto-scaled below a legible code font. 9 px is the
// smallest size that still reads at 100% zoom in exported screenshots.
constexpr int kMinReadableFontPx = 9;
// Absolute long-edge guard for the auto canvas (PNG/QImage can technically go
// higher, but 65535 keeps the encoded file usable by common viewers).
constexpr int kMaxAutoCanvasLongEdge = 65535;
// Pagination defaults: a single default page matches the 5120 px canvas cap.
constexpr int kDefaultPageHeight = 5120;
constexpr int kDefaultPageLines = 100;
constexpr int kDefaultMaxLineWidth = 1600;
constexpr int kMinMaxLineWidth = 200;

enum class Role {
  Text,
  Comment,
  Keyword,
  String,
  Number,
  Function,
  Type,
  Preprocessor,
};

struct Span {
  int start = 0;
  int length = 0;
  Role role = Role::Text;
};

struct Theme {
  QString id;
  QString name;
  bool dark = true;
  QColor background;
  QColor background2;
  QColor canvas;
  QColor foreground;
  QColor comment;
  QColor keyword;
  QColor string;
  QColor number;
  QColor function;
  QColor type;
  QColor preprocessor;
  QColor lineNumber;
  QColor accent;
  QColor border;
};

struct ThemeDef {
  const char *id;
  const char *name;
  bool dark;
  const char *background;
  const char *background2;
  const char *canvas;
  const char *foreground;
  const char *comment;
  const char *keyword;
  const char *string;
  const char *number;
  const char *function;
  const char *type;
  const char *preprocessor;
  const char *lineNumber;
  const char *accent;
};

const QVector<ThemeDef> &themeDefs() {
  static const QVector<ThemeDef> defs = {
      {"one-dark", "One Dark", true, "#282c34", "#30343e", "#21252b", "#abb2bf", "#5c6370", "#c678dd", "#98c379",
       "#d19a66", "#61afef", "#e5c07b", "#d19a66", "#4b5263", "#61afef"},
      {"dracula", "Dracula", true, "#282a36", "#303342", "#21222c", "#f8f8f2", "#6272a4", "#ff79c6", "#f1fa8c",
       "#bd93f9", "#50fa7b", "#8be9fd", "#ffb86c", "#44475a", "#bd93f9"},
      {"monokai", "Monokai", true, "#272822", "#2f3028", "#1e1f1c", "#f8f8f2", "#75715e", "#f92672", "#e6db74",
       "#ae81ff", "#a6e22e", "#66d9ef", "#fd971f", "#49483e", "#a6e22e"},
      {"github-dark", "GitHub Dark", true, "#0d1117", "#161b22", "#010409", "#c9d1d9", "#8b949e", "#ff7b72", "#a5d6ff",
       "#79c0ff", "#d2a8ff", "#ffa657", "#ffa657", "#484f58", "#58a6ff"},
      {"github-light", "GitHub Light", false, "#ffffff", "#f6f8fa", "#eaeef2", "#24292f", "#6e7781", "#cf222e",
       "#0a3069", "#0550ae", "#8250df", "#953800", "#116329", "#8c959f", "#0969da"},
      {"nord", "Nord", true, "#2e3440", "#353c4a", "#272c36", "#d8dee9", "#616e88", "#81a1c1", "#a3be8c", "#b48ead",
       "#88c0d0", "#8fbcbb", "#d08770", "#4c566a", "#88c0d0"},
      {"solarized-dark", "Solarized Dark", true, "#002b36", "#073642", "#00212b", "#839496", "#586e75", "#859900",
       "#2aa198", "#d33682", "#268bd2", "#b58900", "#cb4b16", "#073642", "#268bd2"},
      {"solarized-light", "Solarized Light", false, "#fdf6e3", "#eee8d5", "#eee8d5", "#657b83", "#93a1a1", "#859900",
       "#2aa198", "#d33682", "#268bd2", "#b58900", "#cb4b16", "#93a1a1", "#268bd2"},
      {"tokyo-night", "Tokyo Night", true, "#1a1b26", "#202233", "#16161e", "#c0caf5", "#565f89", "#bb9af7", "#9ece6a",
       "#ff9e64", "#7aa2f7", "#2ac3de", "#e0af68", "#3b4261", "#7aa2f7"},
      {"catppuccin-mocha", "Catppuccin Mocha", true, "#1e1e2e", "#252537", "#181825", "#cdd6f4", "#6c7086", "#cba6f7",
       "#a6e3a1", "#fab387", "#89b4fa", "#f9e2af", "#f38ba8", "#45475a", "#89b4fa"},
  };
  return defs;
}

Theme makeTheme(const ThemeDef &def) {
  Theme theme;
  theme.id = QString::fromLatin1(def.id);
  theme.name = QString::fromLatin1(def.name);
  theme.dark = def.dark;
  theme.background = QColor(QString::fromLatin1(def.background));
  theme.background2 = QColor(QString::fromLatin1(def.background2));
  theme.canvas = QColor(QString::fromLatin1(def.canvas));
  theme.foreground = QColor(QString::fromLatin1(def.foreground));
  theme.comment = QColor(QString::fromLatin1(def.comment));
  theme.keyword = QColor(QString::fromLatin1(def.keyword));
  theme.string = QColor(QString::fromLatin1(def.string));
  theme.number = QColor(QString::fromLatin1(def.number));
  theme.function = QColor(QString::fromLatin1(def.function));
  theme.type = QColor(QString::fromLatin1(def.type));
  theme.preprocessor = QColor(QString::fromLatin1(def.preprocessor));
  theme.lineNumber = QColor(QString::fromLatin1(def.lineNumber));
  theme.accent = QColor(QString::fromLatin1(def.accent));
  theme.border = def.dark ? QColor(255, 255, 255, 38) : QColor(0, 0, 0, 30);
  return theme;
}

const QVector<Theme> &allThemes() {
  static const QVector<Theme> themes = [] {
    QVector<Theme> out;
    out.reserve(themeDefs().size());
    for (const ThemeDef &def : themeDefs())
      out.append(makeTheme(def));
    return out;
  }();
  return themes;
}

const Theme &themeById(const QString &id) {
  const QVector<Theme> &themes = allThemes();
  for (const Theme &theme : themes) {
    if (theme.id == id)
      return theme;
  }
  return themes.first();
}

struct LangDef {
  QString id;
  QString name;
  QStringList keywords;
  QStringList types;
  QStringList constants;
  QString lineComment;
  QString altLineComment;
  QString blockStart;
  QString blockEnd;
  QStringList quotes;
  bool hashPreproc = false;
  bool atDecorator = false;
  bool jsonKeys = false;
  bool cssProps = false;
  bool yamlKeys = false;
  bool dollarVars = false;
  bool caseInsensitive = false;
  bool tripleQuotes = false;
  bool markup = false;
  bool markdown = false;
  bool css = false;
  bool tomlKeys = false;
  bool iniKeys = false;
  bool iniSections = false;
  bool makefileTargets = false;
};

QStringList words(const char *text) { return QString::fromLatin1(text).split(QLatin1Char(' '), Qt::SkipEmptyParts); }

LangDef baseLang(const char *id, const char *name, const char *keywords, const char *types = "",
                 const char *constants = "") {
  LangDef lang;
  lang.id = QString::fromLatin1(id);
  lang.name = QString::fromLatin1(name);
  lang.keywords = words(keywords);
  lang.types = words(types);
  lang.constants = words(constants);
  lang.lineComment = QStringLiteral("//");
  lang.blockStart = QStringLiteral("/*");
  lang.blockEnd = QStringLiteral("*/");
  lang.quotes = {QStringLiteral("\""), QStringLiteral("'")};
  return lang;
}

QVector<LangDef> buildLanguages() {
  QVector<LangDef> out;

  {
    LangDef l = baseLang("cpp", "C++",
                         "alignas alignof asm auto break case catch class compl concept const "
                         "consteval constexpr constinit const_cast continue co_await co_return "
                         "co_yield decltype default delete do dynamic_cast else enum explicit "
                         "export extern for friend goto if inline mutable namespace new noexcept "
                         "not operator or override private protected public register "
                         "reinterpret_cast requires return sizeof static static_assert "
                         "static_cast struct switch template this thread_local throw try "
                         "typedef typeid typename union using virtual volatile while",
                         "bool char char8_t char16_t char32_t double float int long short signed "
                         "unsigned void wchar_t size_t ptrdiff_t int8_t int16_t int32_t int64_t "
                         "uint8_t uint16_t uint32_t uint64_t std string vector map unordered_map "
                         "set unique_ptr shared_ptr optional variant QString QColor QImage "
                         "QPainter QList QVector QVariant QObject qreal",
                         "true false nullptr NULL");
    l.hashPreproc = true;
    out.append(l);
  }

  {
    LangDef l = baseLang("c", "C",
                         "auto break case const continue default do else enum extern for goto "
                         "if inline register restrict return sizeof static struct switch "
                         "typedef union volatile while",
                         "bool char double float int long short signed unsigned void size_t "
                         "ptrdiff_t int8_t int16_t int32_t int64_t uint8_t uint16_t uint32_t "
                         "uint64_t FILE",
                         "true false NULL");
    l.hashPreproc = true;
    out.append(l);
  }

  {
    LangDef l = baseLang("python", "Python",
                         "and as assert async await break class continue def del elif else "
                         "except finally for from global if import in is lambda nonlocal not or "
                         "pass raise return try while with yield match case",
                         "bool bytes complex dict float frozenset int list object range set str "
                         "tuple type enumerate len map filter zip open print isinstance super "
                         "self cls",
                         "True False None");
    l.lineComment = QStringLiteral("#");
    l.blockStart.clear();
    l.blockEnd.clear();
    l.tripleQuotes = true;
    out.append(l);
  }

  {
    LangDef l = baseLang("javascript", "JavaScript",
                         "async await break case catch class const continue debugger default "
                         "delete do else export extends finally for from function get if import "
                         "in instanceof let new of return set static super switch this throw try "
                         "typeof var void while with yield",
                         "Array Boolean Date Error Function JSON Map Math Number Object Promise "
                         "Proxy Reflect RegExp Set String Symbol WeakMap WeakSet console document "
                         "window",
                         "true false null undefined NaN Infinity");
    l.quotes = {QStringLiteral("\""), QStringLiteral("'"), QStringLiteral("`")};
    out.append(l);
  }

  {
    LangDef l = baseLang("typescript", "TypeScript",
                         "abstract any as asserts async await break case catch class const "
                         "constructor continue declare default delete do else enum export "
                         "extends finally for from function get if implements import in infer "
                         "instanceof interface is keyof let module namespace never new of "
                         "override private protected public readonly require return satisfies set "
                         "static super switch this throw try type typeof undefined unique unknown "
                         "var void while with yield",
                         "Array Boolean Date Error Function JSON Map Math Number Object Promise "
                         "Record Set String Symbol Tuple console document window",
                         "true false null undefined NaN Infinity");
    l.quotes = {QStringLiteral("\""), QStringLiteral("'"), QStringLiteral("`")};
    l.atDecorator = true;
    out.append(l);
  }

  {
    LangDef l = baseLang("java", "Java",
                         "abstract assert break case catch class const continue default do else "
                         "enum extends final finally for goto if implements import instanceof "
                         "interface native new package private protected public record return "
                         "sealed static strictfp super switch synchronized this throw throws "
                         "transient try var volatile while yield permits",
                         "boolean byte char double float int long short void String Object List "
                         "Map Set Integer Double Boolean Long",
                         "true false null");
    l.atDecorator = true;
    out.append(l);
  }

  {
    LangDef l = baseLang("csharp", "C#",
                         "abstract as base break case catch checked class const continue default "
                         "delegate do else enum event explicit extern finally fixed for foreach "
                         "goto if implicit in interface internal is lock namespace new operator "
                         "out override params private protected public readonly ref return sealed "
                         "sizeof stackalloc static struct switch this throw try typeof unchecked "
                         "unsafe using virtual volatile while async await dynamic get init record "
                         "set",
                         "bool byte char decimal double float int long object sbyte short string "
                         "uint ulong ushort void var Task List Dictionary IEnumerable",
                         "true false null");
    l.hashPreproc = true;
    out.append(l);
  }

  {
    LangDef l = baseLang("go", "Go",
                         "break case chan const continue default defer else fallthrough for func "
                         "go goto if import interface map package range return select struct "
                         "switch type var",
                         "bool byte complex64 complex128 error float32 float64 int int8 int16 "
                         "int32 int64 rune string uint uint8 uint16 uint32 uint64 uintptr any",
                         "true false nil iota");
    l.quotes = {QStringLiteral("\""), QStringLiteral("'"), QStringLiteral("`")};
    out.append(l);
  }

  {
    LangDef l = baseLang("rust", "Rust",
                         "as async await break const continue crate dyn else enum extern fn for "
                         "if impl in let loop match mod move mut pub ref return self Self static "
                         "struct super trait type unsafe use where while",
                         "bool char f32 f64 i8 i16 i32 i64 i128 isize str String u8 u16 u32 u64 "
                         "u128 usize Vec Option Result Box Rc Arc",
                         "true false None Some Ok Err");
    out.append(l);
  }

  {
    LangDef l = baseLang("kotlin", "Kotlin",
                         "as break class continue do else false for fun if in interface is null "
                         "object package return super this throw true try typealias typeof val "
                         "var when while by catch constructor delegate dynamic field file finally "
                         "get import init param property receiver set setparam where actual "
                         "abstract annotation companion const crossinline data enum expect "
                         "external final infix inline inner internal lateinit noinline open "
                         "operator out override private protected public reified sealed suspend "
                         "tailrec vararg",
                         "Any Boolean Byte Char Double Float Int Long Nothing Short String Unit "
                         "List Map Set",
                         "");
    l.atDecorator = true;
    out.append(l);
  }

  {
    LangDef l = baseLang("swift", "Swift",
                         "associatedtype class deinit enum extension fileprivate func import init "
                         "inout internal let open operator private protocol public rethrows static "
                         "struct subscript typealias var break case continue default defer do else "
                         "fallthrough for guard if in repeat return switch where while as Any "
                         "catch false is nil super self Self throw throws true try",
                         "Bool Double Float Int String Array Dictionary Set Optional Result", "");
    l.atDecorator = true;
    out.append(l);
  }

  {
    LangDef l = baseLang("php", "PHP",
                         "abstract and array as break callable case catch class clone const "
                         "continue declare default do echo else elseif empty enddeclare endfor "
                         "endforeach endif endswitch endwhile eval exit extends final finally fn "
                         "for foreach function global goto if implements include include_once "
                         "instanceof insteadof interface isset list match namespace new or print "
                         "private protected public readonly require require_once return static "
                         "switch throw trait try unset use var while xor yield",
                         "bool int float string array object mixed void", "true false null");
    l.lineComment = QStringLiteral("//");
    l.dollarVars = true;
    out.append(l);
  }

  {
    LangDef l = baseLang("ruby", "Ruby",
                         "alias and begin break case class def defined do else elsif end ensure "
                         "false for if in module next nil not or redo rescue retry return self "
                         "super then true undef unless until when while yield require "
                         "attr_accessor attr_reader attr_writer",
                         "Array Hash String Integer Float Symbol Proc Range Struct", "");
    l.lineComment = QStringLiteral("#");
    l.blockStart.clear();
    l.blockEnd.clear();
    out.append(l);
  }

  {
    LangDef l = baseLang("html", "HTML", "", "", "");
    l.lineComment.clear();
    l.blockStart = QStringLiteral("<!--");
    l.blockEnd = QStringLiteral("-->");
    l.quotes = {QStringLiteral("\""), QStringLiteral("'")};
    l.markup = true;
    out.append(l);
  }

  {
    LangDef l = baseLang("xml", "XML", "", "", "");
    l.lineComment.clear();
    l.blockStart = QStringLiteral("<!--");
    l.blockEnd = QStringLiteral("-->");
    l.quotes = {QStringLiteral("\""), QStringLiteral("'")};
    l.markup = true;
    out.append(l);
  }

  {
    LangDef l = baseLang("css", "CSS",
                         "media import supports keyframes font-face charset namespace page layer "
                         "container",
                         "px em rem vh vw percent fr", "none auto inherit initial unset");
    // SCSS/SASS/LESS share the CSS lexer and additionally support // comments,
    // $variables and @mixin/@include directives.
    l.lineComment = QStringLiteral("//");
    l.blockStart = QStringLiteral("/*");
    l.blockEnd = QStringLiteral("*/");
    l.atDecorator = true;
    l.cssProps = true;
    l.css = true;
    l.dollarVars = true;
    out.append(l);
  }

  {
    LangDef l = baseLang("json", "JSON", "", "", "true false null");
    l.lineComment.clear();
    l.blockStart.clear();
    l.blockEnd.clear();
    l.quotes = {QStringLiteral("\"")};
    l.jsonKeys = true;
    out.append(l);
  }

  {
    LangDef l = baseLang("yaml", "YAML", "", "", "true false null yes no on off");
    l.lineComment = QStringLiteral("#");
    l.blockStart.clear();
    l.blockEnd.clear();
    l.yamlKeys = true;
    out.append(l);
  }

  {
    LangDef l = baseLang("shell", "Shell",
                         "if then else elif fi case esac for while until do done in function "
                         "select time coproc break continue return exit export local readonly "
                         "declare typeset unset shift source alias echo printf read cd pwd test",
                         "", "true false");
    l.lineComment = QStringLiteral("#");
    l.blockStart.clear();
    l.blockEnd.clear();
    l.dollarVars = true;
    out.append(l);
  }

  {
    LangDef l = baseLang("sql", "SQL",
                         "select from where insert into values update set delete create table "
                         "alter drop index view join inner left right full outer on group by "
                         "order having limit offset union all distinct as and or not null is like "
                         "between exists in case when then else end primary key foreign references "
                         "default constraint unique",
                         "int integer varchar text char date datetime timestamp boolean numeric "
                         "decimal float double serial bigint",
                         "null true false");
    l.lineComment = QStringLiteral("--");
    l.blockStart = QStringLiteral("/*");
    l.blockEnd = QStringLiteral("*/");
    l.quotes = {QStringLiteral("'"), QStringLiteral("\"")};
    l.caseInsensitive = true;
    out.append(l);
  }

  {
    LangDef l = baseLang("markdown", "Markdown", "", "", "");
    l.lineComment.clear();
    l.blockStart.clear();
    l.blockEnd.clear();
    l.markdown = true;
    out.append(l);
  }

  {
    // TOML: # comments, [table] headers, key = value pairs and multi-line
    // basic/literal strings.
    LangDef l = baseLang("toml", "TOML", "", "", "true false");
    l.lineComment = QStringLiteral("#");
    l.blockStart.clear();
    l.blockEnd.clear();
    l.tripleQuotes = true;
    l.tomlKeys = true;
    l.iniSections = true; // [table] headers share the INI section syntax
    out.append(l);
  }

  {
    // CMake: # comments, case-insensitive commands, ${VAR} variables.
    LangDef l = baseLang("cmake", "CMake",
                         "if elseif else endif foreach endforeach while endwhile function "
                         "endfunction macro endmacro return include set unset list string "
                         "message option project cmake_minimum_required cmake_policy "
                         "add_executable add_library add_custom_target add_custom_command "
                         "add_subdirectory target_link_libraries target_include_directories "
                         "target_compile_definitions target_compile_options "
                         "target_compile_features target_sources install find_package "
                         "find_library find_path find_program file configure_file "
                         "set_target_properties get_filename_component math");
    l.lineComment = QStringLiteral("#");
    l.blockStart.clear();
    l.blockEnd.clear();
    l.dollarVars = true;
    l.caseInsensitive = true;
    out.append(l);
  }

  {
    // Dockerfile: # comments, instruction keywords and $VARIABLES.
    LangDef l = baseLang("dockerfile", "Dockerfile",
                         "from run cmd label maintainer expose env add copy entrypoint volume "
                         "user workdir arg onbuild stopsignal healthcheck shell as",
                         "", "true false");
    l.lineComment = QStringLiteral("#");
    l.blockStart.clear();
    l.blockEnd.clear();
    l.dollarVars = true;
    l.caseInsensitive = true;
    out.append(l);
  }

  {
    // INI/CFG/ENV: '#' and ';' comments, [sections] and key = value pairs.
    LangDef l = baseLang("ini", "INI", "", "", "true false yes no on off");
    l.lineComment = QStringLiteral("#");
    l.altLineComment = QStringLiteral(";");
    l.blockStart.clear();
    l.blockEnd.clear();
    l.iniKeys = true;
    l.iniSections = true;
    out.append(l);
  }

  {
    // Makefile: # comments, targets before ':' and $(VAR)/$@ references.
    LangDef l = baseLang("makefile", "Makefile",
                         "ifeq ifneq ifdef ifndef else endif include -include export unexport "
                         "define endef vpath override");
    l.lineComment = QStringLiteral("#");
    l.blockStart.clear();
    l.blockEnd.clear();
    l.dollarVars = true;
    l.makefileTargets = true;
    out.append(l);
  }

  {
    // PowerShell: # comments, <# #> blocks, case-insensitive keywords and $vars.
    LangDef l = baseLang("powershell", "PowerShell",
                         "begin break catch class continue data define do dynamicparam else "
                         "elseif end exit filter finally for foreach from function hidden if in "
                         "param process return switch throw trap try until using var while "
                         "workflow",
                         "string int bool array hashtable psobject", "true false null");
    l.lineComment = QStringLiteral("#");
    l.blockStart = QStringLiteral("<#");
    l.blockEnd = QStringLiteral("#>");
    l.dollarVars = true;
    l.caseInsensitive = true;
    out.append(l);
  }

  {
    LangDef l = baseLang("plain", "Plain Text", "", "", "");
    l.lineComment.clear();
    l.blockStart.clear();
    l.blockEnd.clear();
    l.quotes.clear();
    out.append(l);
  }

  return out;
}

const QVector<LangDef> &allLanguages() {
  static const QVector<LangDef> languages = buildLanguages();
  return languages;
}

const LangDef &languageById(const QString &id) {
  const QVector<LangDef> &languages = allLanguages();
  for (const LangDef &lang : languages) {
    if (lang.id == id)
      return lang;
  }
  for (const LangDef &lang : languages) {
    if (lang.id == QStringLiteral("plain"))
      return lang;
  }
  return languages.first();
}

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

struct LexState {
  bool inBlockComment = false;
  QString blockEnd;
  bool inTripleString = false;
  QChar tripleQuote;
  bool inMarkdownFence = false;
  bool cssInBlock = false;
};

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

struct PreparedText {
  QVector<QString> lines;
  QVector<QVector<Span>> spans;
};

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

  if (const std::optional<QSourceHighlite::QSourceHighliter::Language> language = libraryLanguageFor(lang.id)) {
    PreparedText merged;
    if (overlayLibraryTokens(prepared, *language, &merged))
      prepared = std::move(merged);
  }
  return prepared;
}

struct ParsedOptions {
  QString code;
  QString languageId;
  QString themeId;
  QString frameId;
  QString fontFamily;
  // Glyph fallback for characters the primary font lacks. "" = auto-pick a
  // system CJK font, "none" = disabled, otherwise an explicit family name.
  QString fallbackFontFamily;
  QString title;
  int fontSize = 15;
  int padding = 28;
  int tabSize = 4;
  int width = 0;
  int height = 0;
  // Original (pre-clamp) canvas request, so the service can report when the
  // 5120 px limit changed the user's input.
  int requestedWidth = 0;
  int requestedHeight = 0;
  bool widthClamped = false;
  bool heightClamped = false;
  // Internal pagination flag: pages after the first keep the card frame but skip
  // the window title bar. Never parsed from QML.
  bool showTitleBar = true;
  // Internal pagination geometry shared by every page so cards keep one width and
  // the line-number gutter does not jump between pages.
  double forcedContentWidth = 0.0;
  int forcedLineNumberCount = 0;
  bool lineNumbers = true;
  bool highlight = true;
  // Pagination: "off" | "height" | "lines".
  QString pageMode = QStringLiteral("off");
  int pageHeight = kDefaultPageHeight;
  int pageLines = kDefaultPageLines;
  // Horizontal overflow: "wrap" soft-wraps long rows, "nowrap" truncates with
  // an ellipsis. maxLineWidthPx is measured in code pixels (the same
  // coordinate system as fontSize/padding).
  QString wrapMode = QStringLiteral("wrap");
  int maxLineWidthPx = kDefaultMaxLineWidth;
};

ParsedOptions parseOptions(const QVariantMap &options) {
  ParsedOptions parsed;
  parsed.code = options.value(QStringLiteral("code")).toString();
  parsed.languageId = options.value(QStringLiteral("language"), QStringLiteral("cpp")).toString();
  parsed.themeId = options.value(QStringLiteral("theme"), QStringLiteral("one-dark")).toString();
  parsed.frameId = options.value(QStringLiteral("frame"), QStringLiteral("window")).toString();
  parsed.fontFamily = options.value(QStringLiteral("fontFamily")).toString().trimmed();
  parsed.fallbackFontFamily = options.value(QStringLiteral("fallbackFontFamily")).toString().trimmed();
  parsed.title = options.value(QStringLiteral("title")).toString();
  parsed.fontSize = qBound(8, options.value(QStringLiteral("fontSize"), 15).toInt(), 64);
  parsed.padding = qBound(8, options.value(QStringLiteral("padding"), 28).toInt(), 120);
  parsed.tabSize = qBound(1, options.value(QStringLiteral("tabSize"), 4).toInt(), 12);
  parsed.requestedWidth = qMax(0, options.value(QStringLiteral("width"), 0).toInt());
  parsed.requestedHeight = qMax(0, options.value(QStringLiteral("height"), 0).toInt());
  parsed.width = qMin(parsed.requestedWidth, kMaxCanvasDimension);
  parsed.height = qMin(parsed.requestedHeight, kMaxCanvasDimension);
  parsed.widthClamped = parsed.requestedWidth > kMaxCanvasDimension;
  parsed.heightClamped = parsed.requestedHeight > kMaxCanvasDimension;
  parsed.lineNumbers = options.value(QStringLiteral("lineNumbers"), true).toBool();
  parsed.highlight = options.value(QStringLiteral("highlight"), true).toBool();
  parsed.pageMode = options.value(QStringLiteral("pageMode"), QStringLiteral("off")).toString();
  if (parsed.pageMode != QStringLiteral("off") && parsed.pageMode != QStringLiteral("height") &&
      parsed.pageMode != QStringLiteral("lines")) {
    parsed.pageMode = QStringLiteral("off");
  }
  parsed.pageHeight =
      qBound(200, options.value(QStringLiteral("pageHeight"), kDefaultPageHeight).toInt(), kMaxCanvasDimension);
  parsed.pageLines = qBound(1, options.value(QStringLiteral("pageLines"), kDefaultPageLines).toInt(), 10000);
  parsed.wrapMode =
      options.value(QStringLiteral("wrapMode"), QStringLiteral("wrap")).toString() == QStringLiteral("nowrap")
          ? QStringLiteral("nowrap")
          : QStringLiteral("wrap");
  parsed.maxLineWidthPx =
      qBound(kMinMaxLineWidth, options.value(QStringLiteral("maxLineWidthPx"), kDefaultMaxLineWidth).toInt(),
             kMaxCanvasDimension);

  if (parsed.fontFamily.isEmpty())
    parsed.fontFamily = QString();
  if (parsed.frameId != QStringLiteral("plain") && parsed.frameId != QStringLiteral("rounded") &&
      parsed.frameId != QStringLiteral("window")) {
    parsed.frameId = QStringLiteral("window");
  }
  return parsed;
}

QString pickDefaultFontFamily() {
  static const QStringList preferred = {
      QStringLiteral("JetBrains Mono"),
      QStringLiteral("JetBrainsMono Nerd Font"),
      QStringLiteral("JetBrainsMonoNL Nerd Font"),
      QStringLiteral("Fira Code"),
      QStringLiteral("Source Code Pro"),
      QStringLiteral("Cascadia Code"),
      QStringLiteral("Consolas"),
      QStringLiteral("DejaVu Sans Mono"),
      QStringLiteral("Noto Sans Mono"),
      QStringLiteral("Sarasa Mono SC"),
      QStringLiteral("Adwaita Mono"),
  };
  const QStringList families = QFontDatabase::families();
  for (const QString &candidate : preferred) {
    for (const QString &family : families) {
      if (family.compare(candidate, Qt::CaseInsensitive) == 0)
        return family;
    }
  }
  QString fixed = QFontDatabase::systemFont(QFontDatabase::FixedFont).family();
  if (!fixed.isEmpty())
    return fixed;
  return families.isEmpty() ? QStringLiteral("monospace") : families.first();
}

QFont makeFont(const ParsedOptions &options) {
  QFont font(options.fontFamily.isEmpty() ? pickDefaultFontFamily() : options.fontFamily);
  font.setPixelSize(options.fontSize);
  font.setStyleHint(QFont::Monospace, QFont::PreferAntialias);
  font.setStyleStrategy(QFont::PreferAntialias);
  return font;
}

// Preferred CJK-capable families used when the chosen code font has no glyph for a
// character (Chinese comments, Japanese strings, Korean identifiers, box drawing...).
// Monospace CJK fonts come first so Latin code keeps its column alignment when the
// whole line is Chinese; proportional system fonts are only a last resort.
const QStringList &fallbackFontCandidates() {
  static const QStringList candidates = {
      QStringLiteral("Sarasa Mono SC"),
      QStringLiteral("Sarasa Mono HC"),
      QStringLiteral("Noto Sans Mono CJK SC"),
      QStringLiteral("Noto Sans Mono CJK TC"),
      QStringLiteral("Source Han Mono SC"),
      QStringLiteral("Microsoft YaHei Mono"),
      QStringLiteral("Microsoft YaHei UI"),
      QStringLiteral("Microsoft YaHei"),
      QStringLiteral("PingFang SC"),
      QStringLiteral("Hiragino Sans GB"),
      QStringLiteral("Noto Sans CJK SC"),
      QStringLiteral("Source Han Sans SC"),
      QStringLiteral("WenQuanYi Micro Hei"),
      QStringLiteral("WenQuanYi Zen Hei"),
      QStringLiteral("SimSun"),
      QStringLiteral("NSimSun"),
      QStringLiteral("DejaVu Sans"),
  };
  return candidates;
}

QString findFamily(const QStringList &families, const QString &name) {
  for (const QString &family : families) {
    if (family.compare(name, Qt::CaseInsensitive) == 0)
      return family;
  }
  return QString();
}

bool rawFontSupports(const QRawFont &raw, uint ucs4) { return raw.isValid() && raw.supportsCharacter(ucs4); }

// Picks a CJK-capable family different from the primary code font. Returns an empty
// string when the system has no usable fallback (or the primary already covers CJK).
QString pickFallbackFontFamily(const QString &primaryFamily) {
  const QStringList families = QFontDatabase::families();
  auto supportsCjk = [](const QString &family) {
    const QRawFont raw = QRawFont::fromFont(QFont(family));
    // U+4E2D (中) + U+3042 (あ) + U+AC00 (가): Chinese, Japanese and Korean coverage.
    return rawFontSupports(raw, 0x4E2D) && rawFontSupports(raw, 0x3042) && rawFontSupports(raw, 0xAC00);
  };

  if (!primaryFamily.isEmpty() && supportsCjk(primaryFamily))
    return QString();

  for (const QString &candidate : fallbackFontCandidates()) {
    const QString family = findFamily(families, candidate);
    if (!family.isEmpty() && family.compare(primaryFamily, Qt::CaseInsensitive) != 0 && supportsCjk(family))
      return family;
  }

  // Minimal installs may not carry any of the well-known families: scan the
  // installed list instead (bounded so a pathological font list stays cheap).
  const int scanLimit = qMin(families.size(), 256);
  for (int i = 0; i < scanLimit; ++i) {
    const QString &family = families.at(i);
    if (family.compare(primaryFamily, Qt::CaseInsensitive) == 0)
      continue;
    if (supportsCjk(family))
      return family;
  }
  return QString();
}

// Primary code font plus the font used for glyphs the primary lacks. Keeping the
// pair together makes measurement and painting agree: wrapping, the gutter and the
// painted runs all use the fallback advance for Chinese/Japanese/Korean text
// instead of the primary font's .notdef width.
struct FontSet {
  FontSet() : primaryMetrics(QFont()), fallbackMetrics(QFont()) {}
  FontSet(const FontSet &) = default;
  FontSet &operator=(const FontSet &) = default;

  QFont primary;
  QFont fallback;
  QFontMetricsF primaryMetrics;
  QFontMetricsF fallbackMetrics;
  std::optional<QRawFont> primaryRaw;
  std::optional<QRawFont> fallbackRaw;
  bool hasFallback = false;

  bool usesFallback(uint ucs4) const {
    return hasFallback && primaryRaw && fallbackRaw && !rawFontSupports(*primaryRaw, ucs4) &&
           rawFontSupports(*fallbackRaw, ucs4);
  }
};

FontSet makeFontSet(const ParsedOptions &options) {
  FontSet set;
  set.primary = makeFont(options);
  const bool fallbackDisabled = options.fallbackFontFamily == QLatin1String("none");
  if (fallbackDisabled) {
    // A plain QFont would still merge glyphs from system fonts. NoFontMerging is the
    // only way to actually turn the fallback off (missing glyphs become .notdef boxes),
    // and it keeps the measured advances consistent with what is painted.
    set.primary.setStyleStrategy(QFont::NoFontMerging);
  }
  set.primaryMetrics = QFontMetricsF(set.primary);
  set.primaryRaw = QRawFont::fromFont(set.primary);
  QString fallbackFamily;
  if (fallbackDisabled) {
    fallbackFamily.clear();
  } else if (!options.fallbackFontFamily.isEmpty()) {
    fallbackFamily = options.fallbackFontFamily;
  } else {
    fallbackFamily = pickFallbackFontFamily(set.primary.family());
  }
  if (!fallbackFamily.isEmpty()) {
    set.fallback = set.primary;
    set.fallback.setFamily(fallbackFamily);
    set.fallback.setFamilies(QStringList{fallbackFamily});
    set.fallbackMetrics = QFontMetricsF(set.fallback);
    set.fallbackRaw = QRawFont::fromFont(set.fallback);
    set.hasFallback = set.fallbackRaw->isValid();
  }
  return set;
}

// Number of UTF-16 code units of the code point starting at `index`.
int codePointLength(const QString &text, int index) {
  if (text.at(index).isHighSurrogate() && index + 1 < text.size() && text.at(index + 1).isLowSurrogate())
    return 2;
  return 1;
}

uint codePointAt(const QString &text, int index, int length) {
  if (length == 2)
    return QChar::surrogateToUcs4(text.at(index), text.at(index + 1));
  return text.at(index).unicode();
}

bool textNeedsFallback(const FontSet &fonts, const QString &text) {
  if (!fonts.hasFallback)
    return false;
  for (int i = 0; i < text.size();) {
    const int len = codePointLength(text, i);
    if (fonts.usesFallback(codePointAt(text, i, len)))
      return true;
    i += len;
  }
  return false;
}

double advanceText(const FontSet &fonts, const QString &text) {
  if (text.isEmpty())
    return 0.0;
  if (!fonts.hasFallback || !textNeedsFallback(fonts, text))
    return fonts.primaryMetrics.horizontalAdvance(text);

  double total = 0.0;
  int runStart = 0;
  bool runFallback = false;
  bool first = true;
  for (int i = 0; i < text.size();) {
    const int len = codePointLength(text, i);
    const bool useFallback = fonts.usesFallback(codePointAt(text, i, len));
    if (first) {
      runFallback = useFallback;
      first = false;
    } else if (useFallback != runFallback) {
      total += (runFallback ? fonts.fallbackMetrics : fonts.primaryMetrics)
                   .horizontalAdvance(text.mid(runStart, i - runStart));
      runStart = i;
      runFallback = useFallback;
    }
    i += len;
  }
  total += (runFallback ? fonts.fallbackMetrics : fonts.primaryMetrics).horizontalAdvance(text.mid(runStart));
  return total;
}

void drawTextRuns(QPainter &painter, const FontSet &fonts, const QPointF &baseline, const QString &text) {
  if (text.isEmpty())
    return;
  if (!fonts.hasFallback || !textNeedsFallback(fonts, text)) {
    painter.setFont(fonts.primary);
    painter.drawText(baseline, text);
    return;
  }

  double x = baseline.x();
  int runStart = 0;
  bool runFallback = false;
  bool first = true;
  for (int i = 0; i < text.size();) {
    const int len = codePointLength(text, i);
    const bool useFallback = fonts.usesFallback(codePointAt(text, i, len));
    if (first) {
      runFallback = useFallback;
      first = false;
    } else if (useFallback != runFallback) {
      const QString run = text.mid(runStart, i - runStart);
      painter.setFont(runFallback ? fonts.fallback : fonts.primary);
      painter.drawText(QPointF(x, baseline.y()), run);
      x += (runFallback ? fonts.fallbackMetrics : fonts.primaryMetrics).horizontalAdvance(run);
      runStart = i;
      runFallback = useFallback;
    }
    i += len;
  }
  const QString run = text.mid(runStart);
  painter.setFont(runFallback ? fonts.fallback : fonts.primary);
  painter.drawText(QPointF(x, baseline.y()), run);
}

QString elideTextWithFallback(const FontSet &fonts, const QString &text, double maxWidth) {
  if (advanceText(fonts, text) <= maxWidth)
    return text;
  const QString ellipsis = QString(QChar(0x2026));
  const double ellipsisWidth = advanceText(fonts, ellipsis);
  QString out;
  double width = 0.0;
  for (int i = 0; i < text.size();) {
    const int len = codePointLength(text, i);
    const QString ch = text.mid(i, len);
    const double advance = advanceText(fonts, ch);
    if (width + advance + ellipsisWidth > maxWidth)
      break;
    out += ch;
    width += advance;
    i += len;
  }
  return out + ellipsis;
}

QColor blendColor(const QColor &front, const QColor &back, double backWeight) {
  const double w = qBound(0.0, backWeight, 1.0);
  return QColor::fromRgbF(front.redF() * (1.0 - w) + back.redF() * w, front.greenF() * (1.0 - w) + back.greenF() * w,
                          front.blueF() * (1.0 - w) + back.blueF() * w);
}

QColor roleColor(Role role, const Theme &theme) {
  switch (role) {
  case Role::Comment:
    return theme.comment;
  case Role::Keyword:
    return theme.keyword;
  case Role::String:
    return theme.string;
  case Role::Number:
    return theme.number;
  case Role::Function:
    return theme.function;
  case Role::Type:
    return theme.type;
  case Role::Preprocessor:
    return theme.preprocessor;
  case Role::Text:
  default:
    return theme.foreground;
  }
}

double measureLine(const QString &line, const QVector<Span> &spans, const FontSet &fonts) {
  double width = 0.0;
  for (const Span &span : spans) {
    width += advanceText(fonts, line.mid(span.start, span.length));
  }
  return width;
}

// A painted row: a logical source line, or one soft-wrapped slice of it.
// Continuation rows carry lineNumber == 0 so the gutter stays aligned with the
// original source lines.
struct RowLayout {
  QString text;
  QVector<Span> spans;
  int lineNumber = 0;
};

struct LayoutRows {
  QVector<RowLayout> rows;
  int logicalLineCount = 1;
  int truncatedLines = 0;
  bool wrapped = false;
  // Row index of the first visual row for each logical source line.
  QVector<int> firstRowByLine;
};

QVector<Span> sliceSpans(const QVector<Span> &spans, int start, int end) {
  QVector<Span> out;
  if (start < 0)
    start = 0;
  for (const Span &span : spans) {
    const int spanStart = span.start;
    const int spanEnd = span.start + span.length;
    if (spanEnd <= start || spanStart >= end)
      continue;
    const int from = qMax(spanStart, start);
    const int to = qMin(spanEnd, end);
    appendSpan(out, from - start, to - from, span.role);
  }
  return out;
}

void appendRow(LayoutRows &layout, const QString &line, const QVector<Span> &spans, int start, int length,
               int lineNumber) {
  RowLayout row;
  row.text = line.mid(start, length);
  row.spans = sliceSpans(spans, start, start + length);
  row.lineNumber = lineNumber;
  layout.rows.append(row);
}

// Splits each logical line into visual rows for the current wrap/truncate mode.
LayoutRows layoutRows(const PreparedText &prepared, const ParsedOptions &options, const FontSet &fonts) {
  LayoutRows layout;
  const int logicalLines = qMax(1, prepared.lines.size());
  layout.logicalLineCount = logicalLines;
  layout.firstRowByLine.resize(logicalLines);
  const double limit = qMax(1.0, static_cast<double>(options.maxLineWidthPx));
  const QString ellipsis = QString(QChar(0x2026));
  const double ellipsisWidth = advanceText(fonts, ellipsis);

  for (int lineIndex = 0; lineIndex < prepared.lines.size(); ++lineIndex) {
    const QString &line = prepared.lines.at(lineIndex);
    const QVector<Span> &spans = prepared.spans.at(lineIndex);
    layout.firstRowByLine[lineIndex] = layout.rows.size();
    const int lineNumber = lineIndex + 1;
    const double width = measureLine(line, spans, fonts);

    if (options.wrapMode == QStringLiteral("nowrap") && width > limit) {
      int low = 0;
      int high = line.size();
      int keep = 0;
      while (low <= high) {
        const int mid = (low + high) / 2;
        if (advanceText(fonts, line.left(mid)) + ellipsisWidth <= limit) {
          keep = mid;
          low = mid + 1;
        } else {
          high = mid - 1;
        }
      }
      // Never split a surrogate pair.
      if (keep > 0 && keep < line.size() && line.at(keep - 1).isHighSurrogate() && line.at(keep).isLowSurrogate())
        --keep;
      if (keep < line.size()) {
        RowLayout row;
        row.text = line.left(keep) + ellipsis;
        row.spans = sliceSpans(spans, 0, keep);
        appendSpan(row.spans, keep, 1, Role::Text);
        row.lineNumber = lineNumber;
        layout.rows.append(row);
        ++layout.truncatedLines;
        continue;
      }
    }

    if (options.wrapMode != QStringLiteral("nowrap") && width > limit) {
      layout.wrapped = true;
      int start = 0;
      bool firstRow = true;
      while (start < line.size()) {
        if (advanceText(fonts, line.mid(start)) <= limit) {
          appendRow(layout, line, spans, start, line.size() - start, firstRow ? lineNumber : 0);
          break;
        }
        int low = 1;
        int high = line.size() - start;
        int best = 1;
        while (low <= high) {
          const int mid = (low + high) / 2;
          if (advanceText(fonts, line.mid(start, mid)) <= limit) {
            best = mid;
            low = mid + 1;
          } else {
            high = mid - 1;
          }
        }
        int end = start + best;
        if (end < line.size()) {
          int breakAt = -1;
          for (int k = end - 1; k > start; --k) {
            if (line.at(k).isSpace()) {
              breakAt = k;
              break;
            }
          }
          if (breakAt > start)
            end = breakAt + 1;
          if (end < line.size() && line.at(end - 1).isHighSurrogate() && line.at(end).isLowSurrogate())
            ++end;
        }
        appendRow(layout, line, spans, start, end - start, firstRow ? lineNumber : 0);
        start = end;
        firstRow = false;
      }
      continue;
    }

    appendRow(layout, line, spans, 0, line.size(), lineNumber);
  }
  return layout;
}

struct NaturalLayout {
  FontSet fonts;
  LayoutRows rows;
  double spaceWidth = 1.0;
  double lineHeight = 1.0;
  double maxLineWidth = 0.0;
  double maxNumberWidth = 0.0;
  double gutterWidth = 0.0;
  double titleHeight = 0.0;
  double outer = 0.0;
  double padding = 0.0;
  int cardWidth = 1;
  int cardHeight = 1;
  int imageWidth = 1;
  int imageHeight = 1;
};

NaturalLayout computeNaturalLayout(const ParsedOptions &options, const PreparedText &prepared) {
  NaturalLayout layout;
  layout.fonts = makeFontSet(options);
  const QFontMetricsF &metrics = layout.fonts.primaryMetrics;
  layout.padding = options.padding;
  layout.spaceWidth = qMax(1.0, advanceText(layout.fonts, QStringLiteral(" ")));
  // Reserve room for the fallback font only when the text actually uses it and
  // it is taller than the primary one, otherwise Chinese/Japanese lines can
  // clip their descenders while pure-ASCII shots keep their original height.
  bool usesFallbackGlyphs = false;
  if (layout.fonts.hasFallback) {
    for (const QString &line : prepared.lines) {
      if (textNeedsFallback(layout.fonts, line)) {
        usesFallbackGlyphs = true;
        break;
      }
    }
  }
  const double fontHeight =
      usesFallbackGlyphs ? qMax(metrics.height(), layout.fonts.fallbackMetrics.height()) : metrics.height();
  layout.lineHeight = qMax(1.0, fontHeight * 1.38);
  layout.rows = layoutRows(prepared, options, layout.fonts);
  for (const RowLayout &row : layout.rows.rows)
    layout.maxLineWidth = qMax(layout.maxLineWidth, measureLine(row.text, row.spans, layout.fonts));
  // Pagination renders every page with the full document's content width and
  // line-number gutter, otherwise each page card would be a different size.
  layout.maxLineWidth = qMax(layout.maxLineWidth, options.forcedContentWidth);

  const int logicalLines = qMax(1, layout.rows.logicalLineCount);
  const int visualRows = qMax(1, layout.rows.rows.size());
  const int numberCount = qMax(logicalLines, options.forcedLineNumberCount);
  layout.maxNumberWidth = options.lineNumbers ? advanceText(layout.fonts, QString::number(numberCount)) : 0.0;
  layout.gutterWidth = options.lineNumbers ? layout.maxNumberWidth + 2.0 * layout.spaceWidth : 0.0;
  layout.titleHeight = (options.frameId == QStringLiteral("window") && options.showTitleBar)
                           ? qMax(32.0, static_cast<double>(options.fontSize) * 2.25)
                           : 0.0;
  layout.outer =
      options.frameId == QStringLiteral("plain") ? 0.0 : qMax(12.0, static_cast<double>(options.padding) * 0.5);
  layout.cardWidth = qMax(1, qCeil(2.0 * options.padding + layout.gutterWidth + layout.maxLineWidth));
  layout.cardHeight = qMax(1, qCeil(2.0 * options.padding + layout.titleHeight + layout.lineHeight * visualRows));
  layout.imageWidth = qMax(1, qCeil(layout.cardWidth + 2.0 * layout.outer));
  layout.imageHeight = qMax(1, qCeil(layout.cardHeight + 2.0 * layout.outer));
  return layout;
}

// Wraps/truncation depend only on the font size; scaling the font and the
// max-line-width by the same factor keeps preview and export rows identical.
ParsedOptions scaleOptions(const ParsedOptions &base, double scale) {
  ParsedOptions scaled = base;
  scaled.fontSize = qMax(1, qRound(static_cast<double>(base.fontSize) * scale));
  scaled.padding = qMax(2, qRound(static_cast<double>(base.padding) * scale));
  scaled.maxLineWidthPx = qMax(1, qRound(static_cast<double>(base.maxLineWidthPx) * scale));
  return scaled;
}

// Logical source-line range painted on one page. Pages are rendered as
// independent cards (frame + padding + rounded corners), and only the first one
// carries the window title bar.
struct PageSlice {
  int firstLine = 0;
  int lastLine = 0;
};

struct PagePlan {
  int pageCount = 1;
  int pageWidth = 0;
  QVector<int> pageHeights;
  QVector<PageSlice> slices;
  // Shared page-card width / gutter geometry (layout pixels, before contentScale).
  double forcedContentWidth = 0.0;
  int forcedLineNumberCount = 0;
};

struct LayoutPlan;
PagePlan computePagePlan(const LayoutPlan &plan, const QSize &canvas, double contentScale);

struct LayoutPlan {
  ParsedOptions options;
  Theme theme;
  LangDef language;
  PreparedText text;
  FontSet fonts;
  LayoutRows rows;
  double lineHeight = 0.0;
  double spaceWidth = 1.0;
  double maxLineWidth = 0.0;
  double maxNumberWidth = 0.0;
  double gutterWidth = 0.0;
  double titleHeight = 0.0;
  double outer = 0.0;
  QSize baseSize;
};

LayoutPlan buildPlan(const QVariantMap &rawOptions) {
  LayoutPlan plan;
  plan.options = parseOptions(rawOptions);
  plan.theme = themeById(plan.options.themeId);
  plan.language = languageById(plan.options.languageId);
  plan.text = prepareText(plan.options.code, plan.language, plan.options.tabSize);

  const NaturalLayout natural = computeNaturalLayout(plan.options, plan.text);
  plan.fonts = natural.fonts;
  plan.rows = natural.rows;
  plan.spaceWidth = natural.spaceWidth;
  plan.lineHeight = natural.lineHeight;
  plan.maxLineWidth = natural.maxLineWidth;
  plan.maxNumberWidth = natural.maxNumberWidth;
  plan.gutterWidth = natural.gutterWidth;
  plan.titleHeight = natural.titleHeight;
  plan.outer = natural.outer;
  plan.baseSize = QSize(natural.imageWidth, natural.imageHeight);
  return plan;
}

QSize logicalCanvasSize(const LayoutPlan &plan, double *contentScale, QString *warning, QStringList *warningCodes) {
  const double baseWidth = qMax(1.0, static_cast<double>(plan.baseSize.width()));
  const double baseHeight = qMax(1.0, static_cast<double>(plan.baseSize.height()));
  auto addWarning = [warning, warningCodes](const QString &code, const QString &message) {
    if (message.isEmpty())
      return;
    if (warning) {
      if (!warning->isEmpty())
        *warning += QLatin1Char(' ');
      *warning += message;
    }
    if (warningCodes && !warningCodes->contains(code))
      warningCodes->append(code);
  };

  // Paginated shots are exported page by page, so the full document height must
  // not shrink the font (that was what made long paginated shots tiny). Only the
  // requested width drives the content scale.
  if (plan.options.pageMode != QStringLiteral("off")) {
    double scale = 1.0;
    if (plan.options.width > 0)
      scale = static_cast<double>(plan.options.width) / baseWidth;
    scale = qMax(0.005, qMin(scale, static_cast<double>(kMaxCanvasDimension) / baseWidth));
    const int canvasWidth = qMax(1, qRound(baseWidth * scale));
    const int canvasHeight = qBound(1, qRound(baseHeight * scale), 1000000);
    if (contentScale)
      *contentScale = scale;
    return QSize(canvasWidth, canvasHeight);
  }

  const bool explicitWidth = plan.options.width > 0;
  const bool explicitHeight = plan.options.height > 0;
  const double maxScale = qMax(0.005, qMin(static_cast<double>(kMaxCanvasDimension) / baseWidth,
                                           static_cast<double>(kMaxCanvasDimension) / baseHeight));
  double scale = 1.0;
  int canvasWidth = 1;
  int canvasHeight = 1;

  if (!explicitWidth && !explicitHeight) {
    // Automatic canvas. Shrinking a long file until it fits 5120 px used to
    // collapse the code font to ~1 px (e.g. 3200 lines -> 23x5120). Keep the
    // content at a readable minimum instead and let the canvas grow, then clamp
    // the absolute long edge / pixel budget below.
    const double minReadableScale =
        qMin(1.0, static_cast<double>(kMinReadableFontPx) / qMax(1.0, static_cast<double>(plan.options.fontSize)));
    scale = qMin(1.0, qMax(maxScale, minReadableScale));
    if (scale > maxScale + 0.0001) {
      addWarning(QStringLiteral("autoCanvasExpanded"),
                 QStringLiteral("代码较长：自动画布已保持可读字号，画布超过 5120 px。"));
    }
    canvasWidth = qMax(1, qRound(baseWidth * scale));
    canvasHeight = qMax(1, qRound(baseHeight * scale));

    const int longest = qMax(canvasWidth, canvasHeight);
    if (longest > kMaxAutoCanvasLongEdge) {
      const double factor = static_cast<double>(kMaxAutoCanvasLongEdge) / longest;
      scale *= factor;
      canvasWidth = qMax(1, static_cast<int>(canvasWidth * factor));
      canvasHeight = qMax(1, static_cast<int>(canvasHeight * factor));
      addWarning(QStringLiteral("longEdgeClamped"),
                 QStringLiteral("内容过长：画布长边已限制为 %1 px，文字可能偏小。").arg(kMaxAutoCanvasLongEdge));
    }
  } else {
    // Explicit canvas dimensions stay authoritative (including the documented
    // 5120 px cap), so 6000 is clamped exactly like before; the warning simply
    // reports the clamp back to the UI.
    if (plan.options.width > 0) {
      scale = static_cast<double>(plan.options.width) / baseWidth;
    }
    if (plan.options.height > 0) {
      scale = qMin(scale, static_cast<double>(plan.options.height) / baseHeight);
    }
    scale = qMax(0.005, qMin(scale, maxScale));
    canvasWidth = explicitWidth ? plan.options.width : qMax(1, qRound(baseWidth * scale));
    canvasHeight = explicitHeight ? plan.options.height : qMax(1, qRound(baseHeight * scale));
    canvasWidth = qBound(1, canvasWidth, kMaxCanvasDimension);
    canvasHeight = qBound(1, canvasHeight, kMaxCanvasDimension);
    if (plan.options.widthClamped || plan.options.heightClamped) {
      addWarning(QStringLiteral("singleSideClamped"),
                 QStringLiteral("画布单边上限为 %1 px，已自动收紧。").arg(kMaxCanvasDimension));
    }
  }

  if (static_cast<double>(canvasWidth) * canvasHeight > kMaxCanvasPixels) {
    const double factor =
        std::sqrt(static_cast<double>(kMaxCanvasPixels) / (static_cast<double>(canvasWidth) * canvasHeight));
    canvasWidth = qMax(1, static_cast<int>(canvasWidth * factor));
    canvasHeight = qMax(1, static_cast<int>(canvasHeight * factor));
    scale *= factor;
    addWarning(QStringLiteral("pixelBudgetClamped"),
               QStringLiteral("内容过长：画布已缩小到 %1 万像素上限，文字可能偏小。").arg(kMaxCanvasPixels / 10000));
  }

  if (contentScale)
    *contentScale = scale;
  return QSize(canvasWidth, canvasHeight);
}

PagePlan computePagePlan(const LayoutPlan &plan, const QSize &canvas, double contentScale) {
  PagePlan pages;
  pages.pageWidth = qMax(1, canvas.width());
  const int canvasHeight = qMax(1, canvas.height());
  const ParsedOptions &options = plan.options;

  // Geometry of the full document, evaluated with the same scaling used for
  // rendering. Every page reuses its content width and line-number gutter.
  const double pxScale = qMax(1e-6, contentScale);
  const ParsedOptions scaled = scaleOptions(options, pxScale);
  const NaturalLayout full = computeNaturalLayout(scaled, plan.text);
  const int logicalLines = qMax(1, full.rows.logicalLineCount);
  const int totalRows = qMax(1, full.rows.rows.size());
  pages.pageWidth = qMax(1, qRound(full.imageWidth * pxScale));
  pages.forcedContentWidth = full.maxLineWidth;
  pages.forcedLineNumberCount = logicalLines;
  pages.slices = {PageSlice{0, logicalLines}};
  pages.pageHeights = {canvasHeight};

  if (options.pageMode == QStringLiteral("off")) {
    pages.pageCount = 1;
    return pages;
  }

  QVector<int> lineStartRow(logicalLines + 1, totalRows);
  for (int i = 0; i < logicalLines; ++i)
    lineStartRow[i] = qBound(0, full.rows.firstRowByLine.value(i, totalRows - 1), totalRows - 1);
  lineStartRow[logicalLines] = totalRows;
  auto lineRows = [&](int line) { return qMax(1, lineStartRow[line + 1] - lineStartRow[line]); };
  auto pageHeightPx = [&](int firstLine, int lastLine, bool firstPage) {
    int rows = 0;
    for (int line = firstLine; line < lastLine; ++line)
      rows += lineRows(line);
    const double natural =
        2.0 * full.outer + 2.0 * full.padding + (firstPage ? full.titleHeight : 0.0) + rows * full.lineHeight;
    return qMax(1, qRound(natural * pxScale));
  };

  QVector<PageSlice> slices;
  if (options.pageMode == QStringLiteral("height")) {
    // Everything fits in one card: keep the exact previous single-page output.
    if (pageHeightPx(0, logicalLines, true) <= options.pageHeight) {
      pages.pageCount = 1;
      return pages;
    }
    const double maxNatural = options.pageHeight / pxScale;
    int line = 0;
    while (line < logicalLines) {
      const bool firstPage = slices.isEmpty();
      const double fixedHeight = 2.0 * full.outer + 2.0 * full.padding + (firstPage ? full.titleHeight : 0.0);
      int count = 0;
      double contentHeight = 0.0;
      while (line + count < logicalLines) {
        const double rowHeight = lineRows(line + count) * full.lineHeight;
        if (count > 0 && fixedHeight + contentHeight + rowHeight > maxNatural + 0.5)
          break;
        contentHeight += rowHeight;
        ++count;
        if (fixedHeight + contentHeight >= maxNatural)
          break;
      }
      if (count == 0)
        count = 1;
      slices.append(PageSlice{line, line + count});
      line += count;
    }
  } else {
    if (logicalLines <= options.pageLines) {
      pages.pageCount = 1;
      return pages;
    }
    int pageTotal = (logicalLines + options.pageLines - 1) / options.pageLines;
    int linesPerPage = options.pageLines;
    // An orphan last page (only a few lines) looks broken when shared; spread the
    // lines evenly over the same page count instead.
    const int lastPageLines = logicalLines - (pageTotal - 1) * linesPerPage;
    if (lastPageLines * 4 < linesPerPage && pageTotal > 1)
      linesPerPage = qMax(1, (logicalLines + pageTotal - 1) / pageTotal);
    for (int line = 0; line < logicalLines; line += linesPerPage)
      slices.append(PageSlice{line, qMin(logicalLines, line + linesPerPage)});
  }

  if (slices.size() <= 1) {
    pages.pageCount = 1;
    return pages;
  }
  pages.slices = slices;
  pages.pageCount = slices.size();
  pages.pageHeights.clear();
  for (int i = 0; i < slices.size(); ++i)
    pages.pageHeights.append(pageHeightPx(slices.at(i).firstLine, slices.at(i).lastLine, i == 0));
  return pages;
}

QImage paintNatural(const ParsedOptions &options, const Theme &theme, const PreparedText &text) {
  const NaturalLayout layout = computeNaturalLayout(options, text);
  const FontSet &fonts = layout.fonts;
  const QFontMetricsF &metrics = fonts.primaryMetrics;
  const double padding = layout.padding;
  const double titleHeight = layout.titleHeight;
  const double outer = layout.outer;
  const double gutterWidth = layout.gutterWidth;
  const double maxNumberWidth = layout.maxNumberWidth;
  const double spaceWidth = layout.spaceWidth;
  const double lineHeight = layout.lineHeight;
  const int cardWidth = layout.cardWidth;
  const int cardHeight = layout.cardHeight;
  const int imageWidth = layout.imageWidth;
  const int imageHeight = layout.imageHeight;

  QImage image(imageWidth, imageHeight, QImage::Format_ARGB32_Premultiplied);
  image.fill(options.frameId == QStringLiteral("plain") ? theme.background : theme.canvas);

  QPainter painter(&image);
  painter.setRenderHint(QPainter::Antialiasing, true);
  painter.setRenderHint(QPainter::TextAntialiasing, true);
  painter.setRenderHint(QPainter::SmoothPixmapTransform, true);

  const QRectF card(outer, outer, cardWidth, cardHeight);
  const double radius =
      options.frameId == QStringLiteral("plain") ? 0.0 : qMax(6.0, static_cast<double>(options.fontSize) * 0.9);
  QPainterPath cardPath;
  if (radius > 0.0) {
    cardPath.addRoundedRect(card, radius, radius);
  } else {
    cardPath.addRect(card);
  }

  QLinearGradient backgroundGradient(card.topLeft(), card.bottomRight());
  backgroundGradient.setColorAt(0.0, theme.background);
  backgroundGradient.setColorAt(1.0, theme.background2);
  painter.fillPath(cardPath, backgroundGradient);

  if (options.frameId != QStringLiteral("plain")) {
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(theme.border, 1.0));
    painter.drawPath(cardPath);
  }

  if (options.frameId == QStringLiteral("rounded")) {
    painter.save();
    painter.setClipPath(cardPath);
    QLinearGradient accentGradient(card.topLeft(), card.topRight());
    QColor accent = theme.accent;
    accent.setAlpha(theme.dark ? 170 : 140);
    accentGradient.setColorAt(0.0, accent);
    accent.setAlpha(0);
    accentGradient.setColorAt(1.0, accent);
    painter.fillRect(QRectF(card.x(), card.y(), card.width(), qMax(1.5, static_cast<double>(options.fontSize) * 0.10)),
                     accentGradient);
    painter.restore();
  }

  if (options.frameId == QStringLiteral("window") && options.showTitleBar) {
    painter.save();
    painter.setClipPath(cardPath);
    painter.fillRect(QRectF(card.x(), card.y(), card.width(), titleHeight),
                     theme.dark ? QColor(255, 255, 255, 20) : QColor(0, 0, 0, 12));

    const double dotRadius = qMax(3.0, titleHeight * 0.17);
    const double dotY = card.y() + titleHeight / 2.0;
    double dotX = card.x() + qMax(static_cast<double>(options.padding) * 0.8, dotRadius * 2.0);
    const QColor dots[3] = {QColor(QStringLiteral("#ff5f56")), QColor(QStringLiteral("#ffbd2e")),
                            QColor(QStringLiteral("#27c93f"))};
    painter.setPen(Qt::NoPen);
    for (int i = 0; i < 3; ++i) {
      painter.setBrush(dots[i]);
      painter.drawEllipse(QPointF(dotX, dotY), dotRadius, dotRadius);
      dotX += dotRadius * 2.7;
    }

    // Title bar text: horizontally centred on the card (the old code centred it
    // inside the asymmetric area right of the traffic lights, which read as
    // "off-centre") and drawn in the foreground colour blended 15% towards the
    // bar instead of the low-contrast comment colour.
    FontSet titleFonts = fonts;
    const int titlePx = qMax(8, qRound(static_cast<double>(options.fontSize) * 0.78));
    titleFonts.primary.setPixelSize(titlePx);
    titleFonts.primary.setWeight(QFont::DemiBold);
    titleFonts.primaryMetrics = QFontMetricsF(titleFonts.primary);
    if (titleFonts.hasFallback) {
      titleFonts.fallback.setPixelSize(titlePx);
      titleFonts.fallback.setWeight(QFont::DemiBold);
      titleFonts.fallbackMetrics = QFontMetricsF(titleFonts.fallback);
    }
    const double titleLeft = dotX + dotRadius * 1.6;
    const double titleRight = card.right() - qMax(static_cast<double>(options.padding) * 0.6, dotRadius * 2.0);
    const double available = qMax(10.0, titleRight - titleLeft);
    const QString title =
        elideTextWithFallback(titleFonts, options.title.isEmpty() ? QStringLiteral("code") : options.title, available);
    // Centre the title on the card (the old code centred it inside the
    // asymmetric area right of the traffic lights, which pushed it visually to
    // the right). Long titles clamp at the traffic lights and are elided.
    const double titleWidth = advanceText(titleFonts, title);
    const double titleX =
        qBound(titleLeft, card.center().x() - titleWidth / 2.0, qMax(titleLeft, titleRight - titleWidth));
    // Vertical centre using the tight glyph box instead of the full font box,
    // which otherwise leaves the text a couple of pixels below the dots. CJK
    // titles are measured with the fallback metrics they are painted with.
    const QFontMetricsF &titleVMetrics =
        textNeedsFallback(titleFonts, title) ? titleFonts.fallbackMetrics : titleFonts.primaryMetrics;
    const QRectF titleBounds = titleVMetrics.boundingRect(title);
    const double titleBaseline = card.y() + titleHeight / 2.0 - (titleBounds.top() + titleBounds.bottom()) / 2.0;
    painter.setPen(blendColor(theme.foreground, theme.background, 0.15));
    drawTextRuns(painter, titleFonts, QPointF(titleX, titleBaseline), title);

    painter.setPen(QPen(theme.border, 1.0));
    painter.drawLine(QPointF(card.x(), card.y() + titleHeight), QPointF(card.right(), card.y() + titleHeight));
    painter.restore();
  }

  const double contentX = card.x() + padding;
  const double contentY = card.y() + titleHeight + padding;
  const double codeX = contentX + gutterWidth;
  const int rowCount = qMax(1, layout.rows.rows.size());
  const double codeHeight = lineHeight * rowCount;

  painter.save();
  painter.setClipPath(cardPath);
  painter.setFont(fonts.primary);

  for (int i = 0; i < layout.rows.rows.size(); ++i) {
    const RowLayout &row = layout.rows.rows.at(i);
    const double baseline = contentY + i * lineHeight + (lineHeight - metrics.height()) / 2.0 + metrics.ascent();

    // Wrapped continuation rows keep the gutter blank so the numbers still
    // match the original source lines.
    if (options.lineNumbers && row.lineNumber > 0) {
      const QString number = QString::number(row.lineNumber);
      const double numberX = contentX + maxNumberWidth - advanceText(fonts, number);
      painter.setPen(theme.lineNumber);
      drawTextRuns(painter, fonts, QPointF(numberX, baseline), number);
    }

    double x = codeX;
    for (const Span &span : row.spans) {
      painter.setPen(options.highlight ? roleColor(span.role, theme) : theme.foreground);
      const QString part = row.text.mid(span.start, span.length);
      drawTextRuns(painter, fonts, QPointF(x, baseline), part);
      x += advanceText(fonts, part);
    }
  }

  if (options.lineNumbers) {
    painter.setPen(QPen(theme.border, 1.0));
    const double separatorX = contentX + maxNumberWidth + spaceWidth * 0.9;
    painter.drawLine(QPointF(separatorX, contentY), QPointF(separatorX, contentY + codeHeight));
  }

  painter.restore();
  painter.end();
  return image;
}

// Renders one paginated page as an independent card. The first page keeps the
// window title bar; later pages keep the frame, background, rounded corners,
// padding and line-number gutter, but start directly with the code.
QImage renderCodePage(const LayoutPlan &plan, const PageSlice &slice, const PagePlan &pages, double contentScale,
                      bool firstPage) {
  ParsedOptions scaled = scaleOptions(plan.options, contentScale);
  scaled.showTitleBar = firstPage;
  scaled.forcedContentWidth = pages.forcedContentWidth;
  scaled.forcedLineNumberCount = pages.forcedLineNumberCount;

  PreparedText pageText;
  const int count = qMax(0, slice.lastLine - slice.firstLine);
  pageText.lines = plan.text.lines.mid(slice.firstLine, count);
  pageText.spans = plan.text.spans.mid(slice.firstLine, count);
  if (pageText.lines.isEmpty()) {
    pageText.lines.append(QString());
    pageText.spans.append(QVector<Span>());
  }

  QImage image = paintNatural(scaled, plan.theme, pageText);
  if (image.isNull())
    return QImage();
  if (pages.pageWidth > 0 && image.width() != pages.pageWidth) {
    const int height = qMax(1, qRound(static_cast<double>(image.height()) * pages.pageWidth / image.width()));
    image = image.scaled(pages.pageWidth, height, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
  }
  return image;
}

QImage paintPlan(const LayoutPlan &plan, const QSize &canvasSize, double contentScale) {
  const ParsedOptions scaled = scaleOptions(plan.options, contentScale);

  const QImage content = paintNatural(scaled, plan.theme, plan.text);
  if (content.isNull())
    return QImage();

  QImage output(canvasSize, QImage::Format_ARGB32_Premultiplied);
  output.fill(plan.options.frameId == QStringLiteral("plain") ? plan.theme.background : plan.theme.canvas);

  QPainter painter(&output);
  painter.setRenderHint(QPainter::Antialiasing, true);
  painter.setRenderHint(QPainter::TextAntialiasing, true);
  painter.setRenderHint(QPainter::SmoothPixmapTransform, true);

  const double fit = qMin(1.0, qMin(static_cast<double>(canvasSize.width()) / qMax(1, content.width()),
                                    static_cast<double>(canvasSize.height()) / qMax(1, content.height())));
  const double targetWidth = content.width() * fit;
  const double targetHeight = content.height() * fit;
  const QRectF target((canvasSize.width() - targetWidth) / 2.0, (canvasSize.height() - targetHeight) / 2.0, targetWidth,
                      targetHeight);
  painter.drawImage(target, content);
  painter.end();
  return output;
}

QImage renderWithPreviewLimit(const QVariantMap &options, int maxDimension, QSize *logicalOut, QSize *naturalOut,
                              QString *warningOut = nullptr, QStringList *warningCodesOut = nullptr,
                              int *pageCountOut = nullptr) {
  const LayoutPlan plan = buildPlan(options);
  if (naturalOut)
    *naturalOut = plan.baseSize;
  double contentScale = 1.0;
  QString warning;
  QStringList warningCodes;
  const QSize canvas = logicalCanvasSize(plan, &contentScale, &warning, &warningCodes);
  const PagePlan pages = computePagePlan(plan, canvas, contentScale);

  // A paginated shot previews its first page (the UI shows the page count).
  if (logicalOut) {
    *logicalOut = pages.pageCount > 1 ? QSize(pages.pageWidth, pages.pageHeights.value(0, canvas.height())) : canvas;
  }
  if (pageCountOut)
    *pageCountOut = pages.pageCount;
  if (warningOut)
    *warningOut = std::move(warning);
  if (warningCodesOut)
    *warningCodesOut = std::move(warningCodes);

  if (pages.pageCount > 1) {
    QImage pageImage = renderCodePage(plan, pages.slices.first(), pages, contentScale, true);
    if (pageImage.isNull())
      return QImage();
    if (maxDimension > 0) {
      const int longest = qMax(pageImage.width(), pageImage.height());
      if (longest > maxDimension)
        pageImage = pageImage.scaled(maxDimension, maxDimension, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }
    return pageImage;
  }

  if (maxDimension <= 0)
    return paintPlan(plan, canvas, contentScale);

  const int longest = qMax(canvas.width(), canvas.height());
  double previewScale = 1.0;
  QSize previewCanvas = canvas;
  if (longest > maxDimension) {
    previewScale = static_cast<double>(maxDimension) / longest;
    previewCanvas =
        QSize(qMax(1, qRound(canvas.width() * previewScale)), qMax(1, qRound(canvas.height() * previewScale)));
  }
  return paintPlan(plan, previewCanvas, contentScale * previewScale);
}

} // namespace

CodeShotService::CodeShotService(QObject *parent) : QObject(parent) {}

QVariantList CodeShotService::languages() const {
  QVariantList list;
  for (const LangDef &lang : allLanguages()) {
    QVariantMap entry;
    entry.insert(QStringLiteral("id"), lang.id);
    entry.insert(QStringLiteral("name"), lang.name);
    list.append(entry);
  }
  return list;
}

QVariantList CodeShotService::themes() const {
  QVariantList list;
  for (const Theme &theme : allThemes()) {
    QVariantMap entry;
    entry.insert(QStringLiteral("id"), theme.id);
    entry.insert(QStringLiteral("name"), theme.name);
    entry.insert(QStringLiteral("dark"), theme.dark);
    entry.insert(QStringLiteral("background"), theme.background);
    entry.insert(QStringLiteral("foreground"), theme.foreground);
    entry.insert(QStringLiteral("comment"), theme.comment);
    entry.insert(QStringLiteral("keyword"), theme.keyword);
    entry.insert(QStringLiteral("string"), theme.string);
    entry.insert(QStringLiteral("number"), theme.number);
    entry.insert(QStringLiteral("function"), theme.function);
    entry.insert(QStringLiteral("type"), theme.type);
    entry.insert(QStringLiteral("accent"), theme.accent);
    list.append(entry);
  }
  return list;
}

QVariantList CodeShotService::frames() const {
  QVariantList list;
  const QVector<QPair<QString, QString>> frames = {
      {QStringLiteral("plain"), QStringLiteral("Plain")},
      {QStringLiteral("rounded"), QStringLiteral("Rounded")},
      {QStringLiteral("window"), QStringLiteral("Window")},
  };
  for (const auto &frame : frames) {
    QVariantMap entry;
    entry.insert(QStringLiteral("id"), frame.first);
    entry.insert(QStringLiteral("name"), frame.second);
    list.append(entry);
  }
  return list;
}

QStringList CodeShotService::fontFamilies() const {
  QStringList families = QFontDatabase::families();
  const QString preferred = pickDefaultFontFamily();
  if (!preferred.isEmpty() && !families.contains(preferred)) {
    families.prepend(preferred);
  }
  return families;
}

QString CodeShotService::defaultFontFamily() const { return pickDefaultFontFamily(); }

QString CodeShotService::fallbackFontFor(const QString &fontFamily) const {
  const QString family = fontFamily.trimmed().isEmpty() ? pickDefaultFontFamily() : fontFamily.trimmed();
  return pickFallbackFontFamily(family);
}

QString CodeShotService::resolvedFallbackFont(const QString &fontFamily, const QString &setting) const {
  QString mode = setting.trimmed();
  if (mode == QLatin1String("none"))
    return QString();
  if (!mode.isEmpty())
    return mode;
  return fallbackFontFor(fontFamily);
}

void CodeShotService::updatePreview(const QVariantMap &options) {
  QSize logical;
  QSize natural;
  QString warning;
  QStringList warningCodes;
  int pageCount = 1;
  const QImage preview =
      renderWithPreviewLimit(options, kMaxPreviewDimension, &logical, &natural, &warning, &warningCodes, &pageCount);
  if (preview.isNull())
    return;

  m_outputWidth = logical.width();
  m_outputHeight = logical.height();
  m_naturalWidth = natural.width();
  m_naturalHeight = natural.height();
  m_pageCount = qMax(1, pageCount);
  m_preview = preview;
  m_previewWarning = std::move(warning);
  m_previewWarningCodes = std::move(warningCodes);
  ++m_previewRevision;
  emit previewChanged();
}

QVariantList CodeShotService::exportImages(const QVariantMap &options, const QString &path) {
  QVariantList written;
  QString target = path.trimmed();
  if (target.isEmpty()) {
    setStatus(QStringLiteral("No output path was selected."));
    return written;
  }
  if (QFileInfo(target).suffix().isEmpty())
    target += QStringLiteral(".png");

  const LayoutPlan plan = buildPlan(options);
  double contentScale = 1.0;
  const QSize canvas = logicalCanvasSize(plan, &contentScale, nullptr, nullptr);
  const PagePlan pages = computePagePlan(plan, canvas, contentScale);

  const QFileInfo info(target);
  const QString suffix = info.suffix().isEmpty() ? QStringLiteral("png") : info.suffix();
  if (pages.pageCount <= 1) {
    const QImage image = paintPlan(plan, canvas, contentScale);
    if (image.isNull()) {
      setStatus(QStringLiteral("The code screenshot could not be rendered."));
      return written;
    }
    if (!image.save(target)) {
      setStatus(QStringLiteral("Cannot write %1").arg(QDir::toNativeSeparators(target)));
      return written;
    }
    written.append(target);
    setStatus(QString());
    return written;
  }

  // Multi-page export: every page is rendered as its own card (frame, padding,
  // rounded corners); only the first one carries the window title bar. Page stems
  // come from the shared output/index-regex rule, e.g. "name_1.png".
  const Sysfetch sysfetch;
  for (int page = 0; page < pages.pageCount; ++page) {
    const QString stem = sysfetch.formatIndexedStem(info.completeBaseName(), page + 1);
    const QString pagePath = QDir(info.absolutePath()).filePath(stem + QLatin1Char('.') + suffix);
    const QImage pageImage = renderCodePage(plan, pages.slices.value(page), pages, contentScale, page == 0);
    if (pageImage.isNull() || !pageImage.save(pagePath)) {
      setStatus(QStringLiteral("Cannot write %1").arg(QDir::toNativeSeparators(pagePath)));
      return QVariantList();
    }
    written.append(pagePath);
  }
  setStatus(QString());
  return written;
}

bool CodeShotService::exportImage(const QVariantMap &options, const QString &path) {
  return !exportImages(options, path).isEmpty();
}

QVariantMap CodeShotService::layoutMetrics(const QVariantMap &options) const {
  const LayoutPlan plan = buildPlan(options);
  double contentScale = 1.0;
  const QSize canvas = logicalCanvasSize(plan, &contentScale, nullptr, nullptr);
  const PagePlan pages = computePagePlan(plan, canvas, contentScale);

  QVariantMap metrics;
  metrics.insert(QStringLiteral("logicalLines"), plan.rows.logicalLineCount);
  metrics.insert(QStringLiteral("rows"), plan.rows.rows.size());
  int numberedRows = 0;
  for (const RowLayout &row : plan.rows.rows) {
    if (row.lineNumber > 0)
      ++numberedRows;
  }
  metrics.insert(QStringLiteral("numberedRows"), numberedRows);
  metrics.insert(QStringLiteral("wrapped"), plan.rows.wrapped);
  metrics.insert(QStringLiteral("truncatedLines"), plan.rows.truncatedLines);
  metrics.insert(QStringLiteral("naturalWidth"), plan.baseSize.width());
  metrics.insert(QStringLiteral("naturalHeight"), plan.baseSize.height());
  metrics.insert(QStringLiteral("canvasWidth"), canvas.width());
  metrics.insert(QStringLiteral("canvasHeight"), canvas.height());
  metrics.insert(QStringLiteral("pageCount"), pages.pageCount);
  metrics.insert(QStringLiteral("pageWidth"), pages.pageWidth);
  metrics.insert(QStringLiteral("pageHeight"), pages.pageHeights.value(0, canvas.height()));
  return metrics;
}

bool CodeShotService::copyToClipboard(const QVariantMap &options) {
  const QImage image = renderImage(options);
  if (image.isNull()) {
    setStatus(QStringLiteral("The code screenshot could not be rendered."));
    return false;
  }
  QClipboard *clipboard = QGuiApplication::clipboard();
  if (!clipboard) {
    setStatus(QStringLiteral("The system clipboard is unavailable."));
    return false;
  }
  clipboard->setImage(image);
  setStatus(QString());
  return true;
}

QString CodeShotService::languageForPath(const QString &path) const {
  const QFileInfo info(path);
  const QString fileName = info.fileName().toLower();

  // Files whose name (not suffix) identifies the language.
  static const QHash<QString, QString> byFileName = {
      {QStringLiteral("dockerfile"), QStringLiteral("dockerfile")},
      {QStringLiteral("containerfile"), QStringLiteral("dockerfile")},
      {QStringLiteral("cmakelists.txt"), QStringLiteral("cmake")},
      {QStringLiteral("makefile"), QStringLiteral("makefile")},
      {QStringLiteral("gnumakefile"), QStringLiteral("makefile")},
      {QStringLiteral(".env"), QStringLiteral("ini")},
  };
  const auto byName = byFileName.constFind(fileName);
  if (byName != byFileName.constEnd())
    return byName.value();
  // Dockerfile.dev / Dockerfile.prod style names.
  if (fileName.startsWith(QStringLiteral("dockerfile.")))
    return QStringLiteral("dockerfile");

  const QString suffix = info.suffix().toLower();
  static const QHash<QString, QString> bySuffix = {
      {QStringLiteral("c"), QStringLiteral("c")},
      {QStringLiteral("h"), QStringLiteral("cpp")},
      {QStringLiteral("cc"), QStringLiteral("cpp")},
      {QStringLiteral("cpp"), QStringLiteral("cpp")},
      {QStringLiteral("cxx"), QStringLiteral("cpp")},
      {QStringLiteral("hpp"), QStringLiteral("cpp")},
      {QStringLiteral("hxx"), QStringLiteral("cpp")},
      {QStringLiteral("m"), QStringLiteral("cpp")},
      {QStringLiteral("mm"), QStringLiteral("cpp")},
      {QStringLiteral("py"), QStringLiteral("python")},
      {QStringLiteral("pyw"), QStringLiteral("python")},
      {QStringLiteral("js"), QStringLiteral("javascript")},
      {QStringLiteral("mjs"), QStringLiteral("javascript")},
      {QStringLiteral("cjs"), QStringLiteral("javascript")},
      {QStringLiteral("jsx"), QStringLiteral("javascript")},
      {QStringLiteral("dart"), QStringLiteral("javascript")},
      {QStringLiteral("ts"), QStringLiteral("typescript")},
      {QStringLiteral("tsx"), QStringLiteral("typescript")},
      {QStringLiteral("java"), QStringLiteral("java")},
      {QStringLiteral("scala"), QStringLiteral("java")},
      {QStringLiteral("cs"), QStringLiteral("csharp")},
      {QStringLiteral("go"), QStringLiteral("go")},
      {QStringLiteral("rs"), QStringLiteral("rust")},
      {QStringLiteral("kt"), QStringLiteral("kotlin")},
      {QStringLiteral("kts"), QStringLiteral("kotlin")},
      {QStringLiteral("swift"), QStringLiteral("swift")},
      {QStringLiteral("php"), QStringLiteral("php")},
      {QStringLiteral("rb"), QStringLiteral("ruby")},
      {QStringLiteral("html"), QStringLiteral("html")},
      {QStringLiteral("htm"), QStringLiteral("html")},
      {QStringLiteral("vue"), QStringLiteral("html")},
      {QStringLiteral("svelte"), QStringLiteral("html")},
      {QStringLiteral("xml"), QStringLiteral("xml")},
      {QStringLiteral("svg"), QStringLiteral("xml")},
      {QStringLiteral("xaml"), QStringLiteral("xml")},
      {QStringLiteral("css"), QStringLiteral("css")},
      {QStringLiteral("scss"), QStringLiteral("css")},
      {QStringLiteral("sass"), QStringLiteral("css")},
      {QStringLiteral("less"), QStringLiteral("css")},
      {QStringLiteral("json"), QStringLiteral("json")},
      {QStringLiteral("toml"), QStringLiteral("toml")},
      {QStringLiteral("yaml"), QStringLiteral("yaml")},
      {QStringLiteral("yml"), QStringLiteral("yaml")},
      {QStringLiteral("ini"), QStringLiteral("ini")},
      {QStringLiteral("cfg"), QStringLiteral("ini")},
      {QStringLiteral("conf"), QStringLiteral("ini")},
      {QStringLiteral("env"), QStringLiteral("ini")},
      {QStringLiteral("cmake"), QStringLiteral("cmake")},
      {QStringLiteral("mk"), QStringLiteral("makefile")},
      {QStringLiteral("mak"), QStringLiteral("makefile")},
      {QStringLiteral("make"), QStringLiteral("makefile")},
      {QStringLiteral("dockerfile"), QStringLiteral("dockerfile")},
      {QStringLiteral("ps1"), QStringLiteral("powershell")},
      {QStringLiteral("psm1"), QStringLiteral("powershell")},
      {QStringLiteral("psd1"), QStringLiteral("powershell")},
      {QStringLiteral("sh"), QStringLiteral("shell")},
      {QStringLiteral("bash"), QStringLiteral("shell")},
      {QStringLiteral("zsh"), QStringLiteral("shell")},
      {QStringLiteral("fish"), QStringLiteral("shell")},
      {QStringLiteral("sql"), QStringLiteral("sql")},
      {QStringLiteral("md"), QStringLiteral("markdown")},
      {QStringLiteral("markdown"), QStringLiteral("markdown")},
  };
  const auto it = bySuffix.constFind(suffix);
  return it == bySuffix.constEnd() ? QStringLiteral("plain") : it.value();
}

bool CodeShotService::isCodeFile(const QString &path) const {
  // "plain" is the fallback for files the highlighter does not recognise (e.g.
  // .txt), so those keep their existing document/media routing. Everything the
  // lexer knows about is a code-shot candidate, even when an office format
  // (Markdown/HTML/XML/JSON/YAML) could also open it: dragging such a file
  // should prefer the code screenshot UI.
  return !path.isEmpty() && languageForPath(path) != QStringLiteral("plain");
}

QVariantMap CodeShotService::readCodeFile(const QString &path) const {
  QVariantMap result;
  result.insert(QStringLiteral("ok"), false);

  const QFileInfo info(path);
  if (path.isEmpty() || !info.exists() || !info.isFile()) {
    result.insert(QStringLiteral("errorKey"), QStringLiteral("codeShot.openError.notFound"));
    return result;
  }
  constexpr qint64 kMaxCodeFileBytes = 512 * 1024;
  if (info.size() > kMaxCodeFileBytes) {
    result.insert(QStringLiteral("errorKey"), QStringLiteral("codeShot.openError.tooLarge"));
    return result;
  }

  QFile file(path);
  if (!file.open(QIODevice::ReadOnly)) {
    result.insert(QStringLiteral("errorKey"), QStringLiteral("codeShot.openError.unreadable"));
    return result;
  }
  const QByteArray data = file.readAll();
  if (data.contains('\0')) {
    result.insert(QStringLiteral("errorKey"), QStringLiteral("codeShot.openError.binary"));
    return result;
  }

  result.insert(QStringLiteral("ok"), true);
  result.insert(QStringLiteral("text"), QString::fromUtf8(data));
  result.insert(QStringLiteral("language"), languageForPath(path));
  result.insert(QStringLiteral("fileName"), info.fileName());
  result.insert(QStringLiteral("size"), info.size());
  return result;
}

QString CodeShotService::highlightHtml(const QString &code, const QString &languageId, const QString &themeId,
                                       bool highlight, int tabSize) const {
  // The editor overlay is a convenience, not a document viewer. Skip very large
  // files so typing stays responsive; the plain TextArea remains usable.
  if (code.size() > 300000)
    return QString();

  const Theme &theme = themeById(themeId);
  const LangDef &language = languageById(languageId);
  const PreparedText text = prepareText(code, language, qBound(1, tabSize, 12));

  QStringList lines;
  lines.reserve(text.lines.size());
  for (int i = 0; i < text.lines.size(); ++i) {
    const QString &line = text.lines.at(i);
    const QVector<Span> &spans = text.spans.at(i);
    QString html;
    for (const Span &span : spans) {
      const QColor color = highlight ? roleColor(span.role, theme) : theme.foreground;
      html += QStringLiteral("<span style=\"color:%1\">%2</span>")
                  .arg(color.name(), escapeHtml(line.mid(span.start, span.length)));
    }
    lines.append(html);
  }
  return lines.join(QStringLiteral("<br/>"));
}

void CodeShotService::clearStatus() { setStatus(QString()); }

QImage CodeShotService::renderImage(const QVariantMap &options) const {
  return renderWithPreviewLimit(options, 0, nullptr, nullptr);
}

QImage CodeShotPreviewProvider::requestImage(const QString &id, QSize *size, const QSize &requestedSize) {
  Q_UNUSED(id);
  if (!m_service)
    return QImage();
  QImage image = m_service->previewImage();
  if (image.isNull())
    return QImage();
  if (requestedSize.isValid() && !requestedSize.isEmpty()) {
    image = image.scaled(requestedSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
  }
  if (size)
    *size = image.size();
  return image;
}

void CodeShotService::setStatus(const QString &message) {
  if (m_lastMessage == message)
    return;
  m_lastMessage = message;
  emit statusChanged();
}

} // namespace FFChan
