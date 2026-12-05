#include "services/codeshot/CodeShotInternal.h"

#include <QFontDatabase>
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

} // namespace

bool FontSet::usesFallback(uint ucs4) const {
  return hasFallback && primaryRaw && fallbackRaw && !rawFontSupports(*primaryRaw, ucs4) &&
         rawFontSupports(*fallbackRaw, ucs4);
}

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
