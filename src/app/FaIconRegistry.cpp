#include "app/FaIconRegistry.h"

#include "QtAwesome.h"

#include <QChar>

namespace FFChan {

FaIconRegistry::FaIconRegistry(fa::QtAwesome *awesome, QObject *parent) : QObject(parent) {
  if (!awesome)
    return;
  m_solidFamily = awesome->fontName(fa::fa_solid);
  m_regularFamily = awesome->fontName(fa::fa_regular);
  m_brandsFamily = awesome->fontName(fa::fa_brands);
  m_solidWeight = static_cast<int>(fa::QtAwesome::FA_SOLID_FONT_WEIGHT);
  m_regularWeight = static_cast<int>(fa::QtAwesome::FA_REGULAR_FONT_WEIGHT);
  m_brandsWeight = static_cast<int>(fa::QtAwesome::FA_BRANDS_FONT_WEIGHT);
  m_solidPoints = awesome->namedCodePoints(fa::fa_solid);
  m_regularPoints = awesome->namedCodePoints(fa::fa_regular);
  m_brandsPoints = awesome->namedCodePoints(fa::fa_brands);
}

FaIconRegistry::Resolved FaIconRegistry::lookup(const QString &name) const {
  if (name.isEmpty())
    return {};

  int style = fa::fa_solid;
  QString iconName = name;
  const int slash = name.indexOf(QLatin1Char('/'));
  if (slash > 0) {
    const QString prefix = name.left(slash);
    iconName = name.mid(slash + 1);
    if (prefix == QLatin1String("regular") || prefix == QLatin1String("fa-regular"))
      style = fa::fa_regular;
    else if (prefix == QLatin1String("brands") || prefix == QLatin1String("fa-brands"))
      style = fa::fa_brands;
    else
      style = fa::fa_solid;
  }
  if (iconName.startsWith(QLatin1String("fa-")))
    iconName = iconName.mid(3);

  const auto findIn = [&](int targetStyle) -> int {
    const QHash<QString, int> &table = targetStyle == fa::fa_regular
                                           ? m_regularPoints
                                           : (targetStyle == fa::fa_brands ? m_brandsPoints : m_solidPoints);
    return table.value(iconName, 0);
  };

  if (const int cp = findIn(style); cp > 0)
    return {style, cp};
  if (slash < 0) {
    if (const int cp = findIn(fa::fa_regular); cp > 0)
      return {fa::fa_regular, cp};
    if (const int cp = findIn(fa::fa_brands); cp > 0)
      return {fa::fa_brands, cp};
  }
  return {};
}

QString FaIconRegistry::glyph(const QString &name) const {
  const Resolved res = lookup(name);
  if (res.codePoint <= 0 || res.codePoint > 0xFFFF)
    return {};
  return QString(QChar(static_cast<ushort>(res.codePoint)));
}

QString FaIconRegistry::fontFamily(const QString &name) const {
  const Resolved res = lookup(name);
  if (res.style == fa::fa_regular)
    return m_regularFamily;
  if (res.style == fa::fa_brands)
    return m_brandsFamily;
  return m_solidFamily;
}

int FaIconRegistry::fontWeight(const QString &name) const {
  const Resolved res = lookup(name);
  if (res.style == fa::fa_regular)
    return m_regularWeight;
  if (res.style == fa::fa_brands)
    return m_brandsWeight;
  return m_solidWeight;
}

} // namespace FFChan
