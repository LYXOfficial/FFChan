#include "services/codeshot/CodeShotInternal.h"

#include <QFontDatabase>
#include <QSet>
#include <QPainter>

namespace FFChan {
namespace codeshot {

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

namespace {

// Preferred CJK-capable families used when the chosen code font has no glyph for a
// character (Chinese comments, Japanese strings, Korean identifiers, box drawing...).
// Monospace CJK fonts come first so Latin code keeps its column alignment when the
// whole line is Chinese; proportional system fonts are only a last resort.
const QStringList &fallbackFontCandidates() {
  // Ordered by "good default for a Simplified-Chinese desktop, then Japanese and
  // Korean systems". The picker only accepts a family when it actually covers
  // the text being rendered (see below), so a Korean-only or Adobe-* font can no
  // longer win just because it was first in QFontDatabase order.
  static const QStringList candidates = {
      // Cross-platform / macOS fonts
      QStringLiteral("PingFang SC"),
      QStringLiteral("Hiragino Sans GB"),
      // Windows Simplified-Chinese UI fonts
      QStringLiteral("Microsoft YaHei UI"),
      QStringLiteral("Microsoft YaHei"),
      QStringLiteral("微软雅黑"),
      QStringLiteral("DengXian"),
      QStringLiteral("等线"),
      QStringLiteral("SimHei"),
      QStringLiteral("黑体"),
      QStringLiteral("SimSun"),
      QStringLiteral("NSimSun"),
      QStringLiteral("宋体"),
      // Bundled-style pan-CJK fonts (Dev/CI machines)
      QStringLiteral("Sarasa Mono SC"),
      QStringLiteral("Sarasa Mono HC"),
      QStringLiteral("Sarasa Term SC"),
      QStringLiteral("Sarasa Fixed SC"),
      QStringLiteral("Noto Sans Mono CJK SC"),
      QStringLiteral("Noto Sans Mono CJK TC"),
      QStringLiteral("Source Han Mono SC"),
      QStringLiteral("Source Han Mono"),
      QStringLiteral("Noto Sans CJK SC"),
      QStringLiteral("Noto Sans CJK TC"),
      QStringLiteral("Source Han Sans SC"),
      QStringLiteral("Source Han Sans"),
      QStringLiteral("Microsoft YaHei Mono"),
      // Linux fallbacks
      QStringLiteral("WenQuanYi Micro Hei"),
      QStringLiteral("WenQuanYi Zen Hei"),
      QStringLiteral("Droid Sans Fallback"),
      // Japanese systems
      QStringLiteral("Yu Gothic UI"),
      QStringLiteral("Yu Gothic"),
      QStringLiteral("Meiryo"),
      QStringLiteral("MS Gothic"),
      QStringLiteral("Hiragino Kaku Gothic ProN"),
      // Korean systems
      QStringLiteral("Malgun Gothic"),
      QStringLiteral("Apple SD Gothic Neo"),
      QStringLiteral("NanumGothic"),
      QStringLiteral("Gulim"),
      // Last resort that still has partial coverage on minimal installs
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

} // namespace

bool FontSet::usesFallback(uint ucs4) const {
  return hasFallback && primaryRaw && fallbackRaw && !rawFontSupports(*primaryRaw, ucs4) &&
         rawFontSupports(*fallbackRaw, ucs4);
}

namespace {

// Characters that must render for the fallback to be useful. "中/简/们" are
// Simplified-Chinese-only shapes a Korean Hanja font does not carry, "あ" covers
// Japanese kana and the pair keeps a Latin-only font from ever being chosen.
QSet<uint> defaultProbeCodePoints() {
  return QSet<uint>{0x4E2D, 0x7B80, 0x4EEC, 0x3042};
}

// Distinct non-Latin code points of the text actually being rendered (bounded so
// a huge paste does not turn font selection into O(n) work per family).
QSet<uint> sampleCodePoints(const QString &text) {
  QSet<uint> points;
  constexpr int kMaxPoints = 512;
  for (int i = 0; i < text.size() && points.size() < kMaxPoints;) {
    const uint first = text.at(i).unicode();
    uint ucs4 = first;
    int length = 1;
    if (QChar::isHighSurrogate(first) && i + 1 < text.size() && text.at(i + 1).isLowSurrogate()) {
      ucs4 = QChar::surrogateToUcs4(text.at(i), text.at(i + 1));
      length = 2;
    }
    // Latin/symbols are usually covered by the primary font; only CJK-ish and
    // pictographic code points decide the fallback.
    if (ucs4 >= 0x2E80)
      points.insert(ucs4);
    i += length;
  }
  return points;
}

int coveredCount(const QRawFont &raw, const QSet<uint> &points) {
  if (!raw.isValid())
    return 0;
  int covered = 0;
  for (uint ucs4 : points) {
    if (raw.supportsCharacter(ucs4))
      ++covered;
  }
  return covered;
}

} // namespace

// Picks a CJK-capable family different from the primary code font. The text
// being rendered is taken into account: with Simplified Chinese content a
// Chinese font wins over a Korean-only font, and a Korean/Japanese document
// selects the matching system font. Without sample text (used by the QML label
// that shows the resolved auto font) a Simplified-Chinese probe is used.
// Returns an empty string when no installed font improves on the primary one.
QString pickFallbackFontFamily(const QString &primaryFamily, const QString &sampleText) {
  QSet<uint> required = sampleCodePoints(sampleText);
  if (required.isEmpty())
    required = defaultProbeCodePoints();
  if (required.isEmpty())
    return QString();

  const QStringList families = QFontDatabase::families();
  const QRawFont primaryRaw = QRawFont::fromFont(QFont(primaryFamily));
  if (!primaryFamily.isEmpty() && coveredCount(primaryRaw, required) == required.size())
    return QString();

  const int needed = required.size();
  QRawFont bestRaw;
  QString bestFamily;
  int bestCoverage = 0;

  // Preferred list first: the first family covering every required character is
  // the answer. Otherwise remember the one with the best (partial) coverage.
  for (const QString &candidate : fallbackFontCandidates()) {
    const QString family = findFamily(families, candidate);
    if (family.isEmpty() || family.compare(primaryFamily, Qt::CaseInsensitive) == 0)
      continue;
    const QRawFont raw = QRawFont::fromFont(QFont(family));
    const int covered = coveredCount(raw, required);
    if (covered > bestCoverage) {
      bestCoverage = covered;
      bestFamily = family;
      bestRaw = raw;
    }
    if (covered == needed)
      return family;
  }

  // Minimal installs may not carry any of the well-known families: scan the
  // installed list instead (bounded so a pathological font list stays cheap).
  const int scanLimit = qMin(families.size(), 256);
  for (int i = 0; i < scanLimit; ++i) {
    const QString &family = families.at(i);
    if (family.compare(primaryFamily, Qt::CaseInsensitive) == 0)
      continue;
    const QRawFont raw = QRawFont::fromFont(QFont(family));
    const int covered = coveredCount(raw, required);
    if (covered > bestCoverage) {
      bestCoverage = covered;
      bestFamily = family;
      bestRaw = raw;
    }
    if (covered == needed)
      return family;
  }

  // Partial coverage is still better than no fallback at all (mixed scripts can
  // legitimately have no single font covering everything); Qt keeps merging the
  // remaining glyphs from the system at paint time.
  return bestCoverage > 0 ? bestFamily : QString();
}

FontSet makeFontSet(const ParsedOptions &options, const QString &sampleText) {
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
    fallbackFamily = pickFallbackFontFamily(set.primary.family(), sampleText);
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

namespace {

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

} // namespace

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

} // namespace codeshot
} // namespace FFChan
