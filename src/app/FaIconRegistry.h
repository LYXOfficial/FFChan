#pragma once

#include <QHash>
#include <QObject>
#include <QString>

namespace fa {
class QtAwesome;
}

namespace FFChan {

// Resolves FontAwesome icon names into Unicode glyph strings and font metadata
// so FaIcon.qml can render directly as a GPU distance-field Text item instead
// of synchronously rasterizing a new QPixmap per icon/color on every theme switch.
class FaIconRegistry : public QObject {
  Q_OBJECT
public:
  explicit FaIconRegistry(fa::QtAwesome *awesome, QObject *parent = nullptr);

  Q_INVOKABLE QString glyph(const QString &name) const;
  Q_INVOKABLE QString fontFamily(const QString &name) const;
  Q_INVOKABLE int fontWeight(const QString &name) const;

private:
  struct Resolved {
    int style = 0;
    int codePoint = 0;
  };

  Resolved lookup(const QString &name) const;

  QString m_solidFamily;
  QString m_regularFamily;
  QString m_brandsFamily;
  int m_solidWeight = 900;
  int m_regularWeight = 400;
  int m_brandsWeight = 400;
  QHash<QString, int> m_solidPoints;
  QHash<QString, int> m_regularPoints;
  QHash<QString, int> m_brandsPoints;
};

} // namespace FFChan
