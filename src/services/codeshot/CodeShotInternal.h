// Internal declarations shared by the CodeShotService translation units.
//
// The public API lives in services/CodeShotService.h; this header only promotes
// the data types and stateless helpers that were originally TU-private inside
// the single 3k-line implementation so the focused units under
// services/codeshot/ share exactly one definition of each. Only the linkage and
// namespace changed (anonymous namespace -> FFChan::codeshot); the structs,
// constants and function bodies were moved verbatim.
#pragma once

#include <QColor>
#include <QFont>
#include <QFontMetricsF>
#include <QImage>
#include <QPointF>
#include <QRawFont>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <QVector>

#include <optional>

class QPainter;

namespace FFChan {
namespace codeshot {

inline constexpr int kMaxCanvasDimension = 5120;
inline constexpr int kMaxCanvasPixels = 32000000;
inline constexpr int kMaxPreviewDimension = 1600;
// A long file must not be auto-scaled below a legible code font. 9 px is the
// smallest size that still reads at 100% zoom in exported screenshots.
inline constexpr int kMinReadableFontPx = 9;
// Absolute long-edge guard for the auto canvas (PNG/QImage can technically go
// higher, but 65535 keeps the encoded file usable by common viewers).
inline constexpr int kMaxAutoCanvasLongEdge = 65535;
// Pagination defaults: a single default page matches the 5120 px canvas cap.
inline constexpr int kDefaultPageHeight = 5120;
inline constexpr int kDefaultPageLines = 100;
inline constexpr int kDefaultMaxLineWidth = 1600;
inline constexpr int kMinMaxLineWidth = 200;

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

// Cross-line lexer state (block comments, triple-quoted strings, Markdown
// fences, CSS declaration blocks).
struct LexState {
  bool inBlockComment = false;
  QString blockEnd;
  bool inTripleString = false;
  QChar tripleQuote;
  bool inMarkdownFence = false;
  bool cssInBlock = false;
};

struct PreparedText {
  QVector<QString> lines;
  QVector<QVector<Span>> spans;
};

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
  // Pagination: first source line (0-based) of the page being rendered, so page 2
  // continues numbering instead of restarting at 1. Never parsed from QML.
  int lineNumberOffset = 0;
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

  bool usesFallback(uint ucs4) const;
};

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

// CodeTheme.cpp ------------------------------------------------------------
const QVector<ThemeDef> &themeDefs();
const QVector<Theme> &allThemes();
const Theme &themeById(const QString &id);
QColor blendColor(const QColor &front, const QColor &back, double backWeight);
QColor roleColor(Role role, const Theme &theme);

// CodeLanguage.cpp ---------------------------------------------------------
const QVector<LangDef> &allLanguages();
const LangDef &languageById(const QString &id);

// CodeFileTypes.cpp --------------------------------------------------------
QString languageForPath(const QString &path);

// CodeLexer.cpp ------------------------------------------------------------
bool startsWith(const QString &text, int pos, const QString &token);
bool isIdentStart(QChar c);
bool isIdentPart(QChar c);
bool isHexDigit(QChar c);
bool listContains(const QStringList &list, const QString &word, bool caseInsensitive);
void appendSpan(QVector<Span> &spans, int start, int length, Role role);
PreparedText prepareText(const QString &code, const LangDef &lang, int tabSize);
QString escapeHtml(const QString &text);

// CodeLexerGeneric.cpp -----------------------------------------------------
void lexCssLine(const QString &line, const LangDef &lang, LexState &state, QVector<Span> &spans);
void lexGenericLine(const QString &line, const LangDef &lang, LexState &state, QVector<Span> &spans);

// CodeHighlightLibrary.cpp -------------------------------------------------
// Deliberately hides QSourceHighlite types: the third-party header stays inside
// CodeHighlightLibrary.cpp.
void mergeLibraryTokens(const QString &languageId, PreparedText &prepared);

// CodeFonts.cpp ------------------------------------------------------------
QString pickDefaultFontFamily();
QStringList recommendedFonts(const QString &category);
QFont makeFont(const ParsedOptions &options);
QString pickFallbackFontFamily(const QString &primaryFamily, const QString &sampleText = QString());
FontSet makeFontSet(const ParsedOptions &options, const QString &sampleText = QString());
bool textNeedsFallback(const FontSet &fonts, const QString &text);
double advanceText(const FontSet &fonts, const QString &text);
void drawTextRuns(QPainter &painter, const FontSet &fonts, const QPointF &baseline, const QString &text);
QString elideTextWithFallback(const FontSet &fonts, const QString &text, double maxWidth);

// CodeLayout.cpp -----------------------------------------------------------
ParsedOptions parseOptions(const QVariantMap &options);
double measureLine(const QString &line, const QVector<Span> &spans, const FontSet &fonts);
LayoutRows layoutRows(const PreparedText &prepared, const ParsedOptions &options, const FontSet &fonts);
NaturalLayout computeNaturalLayout(const ParsedOptions &options, const PreparedText &prepared);
// Wraps/truncation depend only on the font size; scaling the font and the
// max-line-width by the same factor keeps preview and export rows identical.
ParsedOptions scaleOptions(const ParsedOptions &base, double scale);
LayoutPlan buildPlan(const QVariantMap &rawOptions);
QSize logicalCanvasSize(const LayoutPlan &plan, double *contentScale, QString *warning, QStringList *warningCodes);

// CodePaging.cpp -----------------------------------------------------------
PagePlan computePagePlan(const LayoutPlan &plan, const QSize &canvas, double contentScale);

// CodeRender.cpp -----------------------------------------------------------
QImage paintNatural(const ParsedOptions &options, const Theme &theme, const PreparedText &text);
QImage renderCodePage(const LayoutPlan &plan, const PageSlice &slice, const PagePlan &pages, double contentScale,
                      bool firstPage);
QImage paintPlan(const LayoutPlan &plan, const QSize &canvasSize, double contentScale);
QImage renderWithPreviewLimit(const QVariantMap &options, int maxDimension, QSize *logicalOut, QSize *naturalOut,
                              QString *warningOut = nullptr, QStringList *warningCodesOut = nullptr,
                              int *pageCountOut = nullptr);

} // namespace codeshot
} // namespace FFChan
