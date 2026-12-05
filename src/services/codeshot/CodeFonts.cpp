#include "services/codeshot/CodeShotInternal.h"

#include <QFontDatabase>
#include <QFontInfo>
#include <QPainter>
#include <QSet>

namespace FFChan {
namespace codeshot {

QString pickDefaultFontFamily() {
  static const QStringList preferred = {
      QStringLiteral("JetBrains Mono"),
      QStringLiteral("JetBrainsMono Nerd Font"),
      QStringLiteral("JetBrainsMonoNL Nerd Font"),
      QStringLiteral("Maple Mono NF CN"),
      QStringLiteral("Maple Mono CN"),
      QStringLiteral("Maple Mono NF"),
      QStringLiteral("Maple Mono"),
      QStringLiteral("Fira Code"),
      QStringLiteral("FiraCode Nerd Font"),
      QStringLiteral("Cascadia Code"),
      QStringLiteral("Cascadia Mono"),
      QStringLiteral("Source Code Pro"),
      QStringLiteral("IBM Plex Mono"),
      QStringLiteral("Intel One Mono"),
      QStringLiteral("Hack"),
      QStringLiteral("Consolas"),
      QStringLiteral("Sarasa Mono SC"),
      QStringLiteral("等距更纱黑体 SC"),
      QStringLiteral("Noto Sans Mono CJK SC"),
      QStringLiteral("DejaVu Sans Mono"),
      QStringLiteral("Noto Sans Mono"),
      QStringLiteral("Liberation Mono"),
      QStringLiteral("SF Mono"),
      QStringLiteral("Menlo"),
      QStringLiteral("Monaco"),
      QStringLiteral("Adwaita Mono"),
  };
  const QStringList families = QFontDatabase::families();
  for (const QString &candidate : preferred) {
    for (const QString &family : families) {
      if (family.compare(candidate, Qt::CaseInsensitive) == 0)
        return family;
    }
  }
  for (const QString &family : families) {
    if (QFontDatabase::isFixedPitch(family) && QFontDatabase::isScalable(family))
      return family;
  }
  QString fixed = QFontDatabase::systemFont(QFontDatabase::FixedFont).family();
  if (!fixed.isEmpty())
    return fixed;
  return families.isEmpty() ? QStringLiteral("monospace") : families.first();
}

namespace {

QString findFamily(const QStringList &families, const QString &name) {
  for (const QString &family : families) {
    if (family.compare(name, Qt::CaseInsensitive) == 0)
      return family;
  }
  return QString();
}

void collectAliasSlots(const QStringList &families, const QVector<QStringList> &slotsList, QStringList &out,
                       int maxCount, bool requireCjk = false) {
  for (const QStringList &aliases : slotsList) {
    if (out.size() >= maxCount)
      break;
    for (const QString &alias : aliases) {
      const QString match = findFamily(families, alias);
      if (match.isEmpty() || out.contains(match, Qt::CaseInsensitive))
        continue;
      if (requireCjk) {
        const QRawFont raw = QRawFont::fromFont(QFont(match));
        if (!raw.isValid() || !raw.supportsCharacter(0x4E2D))
          continue;
      }
      out.append(match);
      break;
    }
  }
}

const QVector<QStringList> &monoFontSlots() {
  static const QVector<QStringList> slotsList = {
      {QStringLiteral("JetBrains Mono")},
      {QStringLiteral("JetBrainsMono Nerd Font"), QStringLiteral("JetBrainsMonoNL Nerd Font")},
      {QStringLiteral("Maple Mono NF CN"), QStringLiteral("Maple Mono CN")},
      {QStringLiteral("Maple Mono NF"), QStringLiteral("Maple Mono")},
      {QStringLiteral("Fira Code"), QStringLiteral("FiraCode Nerd Font")},
      {QStringLiteral("Cascadia Code"), QStringLiteral("Cascadia Mono")},
      {QStringLiteral("Sarasa Mono SC"), QStringLiteral("等距更纱黑体 SC")},
      {QStringLiteral("Noto Sans Mono CJK SC"), QStringLiteral("Source Han Mono SC")},
      {QStringLiteral("Source Code Pro")},
      {QStringLiteral("IBM Plex Mono")},
      {QStringLiteral("Hack"), QStringLiteral("Hack Nerd Font")},
      {QStringLiteral("Consolas")},
      {QStringLiteral("SF Mono"), QStringLiteral("Menlo"), QStringLiteral("Monaco")},
      {QStringLiteral("Noto Sans Mono")},
      {QStringLiteral("Ubuntu Mono")},
      {QStringLiteral("DejaVu Sans Mono")},
      {QStringLiteral("Liberation Mono")},
      {QStringLiteral("Courier New")},
  };
  return slotsList;
}

const QVector<QStringList> &cjkSansSlots() {
  static const QVector<QStringList> slotsList = {
      {QStringLiteral("PingFang SC"), QStringLiteral("苹方-简")},
      {QStringLiteral("Microsoft YaHei UI")},
      {QStringLiteral("Microsoft YaHei"), QStringLiteral("微软雅黑")},
      {QStringLiteral("HarmonyOS Sans SC"), QStringLiteral("Harmony Sans SC"), QStringLiteral("HarmonyOS Sans"),
       QStringLiteral("鸿蒙黑体")},
      {QStringLiteral("MiSans"), QStringLiteral("MiSans VF")},
      {QStringLiteral("Sarasa Gothic SC"), QStringLiteral("更纱黑体 SC"), QStringLiteral("Sarasa UI SC"),
       QStringLiteral("更纱黑体 UI SC")},
      {QStringLiteral("Noto Sans CJK SC"), QStringLiteral("Noto Sans SC")},
      {QStringLiteral("Source Han Sans SC"), QStringLiteral("Source Han Sans CN"), QStringLiteral("思源黑体"),
       QStringLiteral("思源黑体 CN")},
      {QStringLiteral("OPPOSans")},
      {QStringLiteral("Alibaba PuHuiTi 3.0"), QStringLiteral("Alibaba PuHuiTi 2.0"), QStringLiteral("Alibaba PuHuiTi"),
       QStringLiteral("阿里巴巴普惠体")},
      {QStringLiteral("DengXian"), QStringLiteral("等线")},
      {QStringLiteral("WenQuanYi Micro Hei"), QStringLiteral("文泉驿微米黑"), QStringLiteral("WenQuanYi Zen Hei"),
       QStringLiteral("文泉驿正黑")},
      {QStringLiteral("SimHei"), QStringLiteral("黑体")},
      {QStringLiteral("SimSun"), QStringLiteral("宋体"), QStringLiteral("NSimSun"), QStringLiteral("新宋体")},
  };
  return slotsList;
}

const QVector<QStringList> &uiSansSlots() {
  static const QVector<QStringList> slotsList = {
      {QStringLiteral("Segoe UI")},       {QStringLiteral("Inter")},
      {QStringLiteral("Noto Sans")},      {QStringLiteral("Roboto")},
      {QStringLiteral("SF Pro Text")},    {QStringLiteral("Arial")},
      {QStringLiteral("Liberation Sans")}, {QStringLiteral("DejaVu Sans")},
  };
  return slotsList;
}

} // namespace

QStringList recommendedFonts(const QString &category) {
  constexpr int kMaxRecommended = 14;
  const QStringList families = QFontDatabase::families();
  QStringList out;
  const QString mode = category.trimmed().toLower();

  if (mode == QLatin1String("mono")) {
    collectAliasSlots(families, monoFontSlots(), out, kMaxRecommended);
    if (out.size() < 8) {
      for (const QString &family : families) {
        if (out.size() >= 8)
          break;
        if (QFontDatabase::isFixedPitch(family) && QFontDatabase::isScalable(family) &&
            !out.contains(family, Qt::CaseInsensitive)) {
          out.append(family);
        }
      }
    }
  } else if (mode == QLatin1String("fallback")) {
    static const QVector<QStringList> fallbackExtra = {
        {QStringLiteral("Sarasa Mono SC"), QStringLiteral("等距更纱黑体 SC")},
        {QStringLiteral("Maple Mono NF CN"), QStringLiteral("Maple Mono CN")},
        {QStringLiteral("Noto Sans Mono CJK SC"), QStringLiteral("Source Han Mono SC")},
    };
    collectAliasSlots(families, cjkSansSlots(), out, kMaxRecommended, true);
    collectAliasSlots(families, fallbackExtra, out, kMaxRecommended, true);
    if (out.isEmpty()) {
      for (const QString &family : families) {
        if (out.size() >= 8)
          break;
        if (!QFontDatabase::isScalable(family))
          continue;
        const QRawFont raw = QRawFont::fromFont(QFont(family));
        if (raw.isValid() && raw.supportsCharacter(0x4E2D) && !out.contains(family, Qt::CaseInsensitive))
          out.append(family);
      }
    }
    if (out.isEmpty())
      collectAliasSlots(families, uiSansSlots(), out, kMaxRecommended);
  } else {
    collectAliasSlots(families, cjkSansSlots(), out, kMaxRecommended);
    collectAliasSlots(families, uiSansSlots(), out, kMaxRecommended);
  }

  if (out.isEmpty()) {
    for (const QString &family : families) {
      if (out.size() >= 6)
        break;
      if (QFontDatabase::isScalable(family) && !out.contains(family, Qt::CaseInsensitive))
        out.append(family);
    }
    for (const QString &family : families) {
      if (out.size() >= 6)
        break;
      if (!out.contains(family, Qt::CaseInsensitive))
        out.append(family);
    }
  }
  return out;
}

QFont makeFont(const ParsedOptions &options) {
  const QString family = options.fontFamily.isEmpty() ? pickDefaultFontFamily() : options.fontFamily;
  QFont font(family);
  font.setPixelSize(options.fontSize);
  const auto hint = QFontDatabase::isFixedPitch(family) ? QFont::Monospace : QFont::SansSerif;
  font.setStyleHint(hint, QFont::PreferAntialias);
  font.setStyleStrategy(QFont::PreferAntialias);
  return font;
}

namespace {

QString systemSansFontFamily() {
  QString family = QFontDatabase::systemFont(QFontDatabase::GeneralFont).family().trimmed();
  if (!family.isEmpty())
    return family;
  QFont sans;
  sans.setStyleHint(QFont::SansSerif, QFont::PreferAntialias);
  return QFontInfo(sans).family().trimmed();
}

bool rawFontSupports(const QRawFont &raw, uint ucs4) { return raw.isValid() && raw.supportsCharacter(ucs4); }

} // namespace

bool FontSet::usesFallback(uint ucs4) const {
  return hasFallback && primaryRaw && !rawFontSupports(*primaryRaw, ucs4);
}

// Auto fallback uses the system sans font directly so Qt's native font merging
// resolves CJK/symbol glyphs without probing individual installed font files.
QString pickFallbackFontFamily(const QString &primaryFamily, const QString & /*sampleText*/) {
  QString sans = systemSansFontFamily();
  if (sans.isEmpty() || sans.compare(primaryFamily, Qt::CaseInsensitive) == 0)
    return QString();
  return sans;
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
    set.fallback.setStyleHint(QFont::SansSerif, QFont::PreferAntialias);
    set.fallback.setFamily(fallbackFamily);
    set.fallback.setFamilies(QStringList{fallbackFamily});
    set.fallbackMetrics = QFontMetricsF(set.fallback);
    set.fallbackRaw = QRawFont::fromFont(set.fallback);
    set.hasFallback = true;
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
