#include "services/document/ofd/OfdPackageInternal.h"

#include <QDir>
#include <QXmlStreamReader>

namespace FFChan {
namespace document {
namespace ofd {
namespace detail {

bool parseResourceXml(const QMap<QString, QByteArray> &entries, const QString &resPath, OfdDoc &doc) {
  const QString actualRes = findOfdEntry(entries, resPath);
  if (actualRes.isEmpty())
    return true;
  QXmlStreamReader xml(entries.value(actualRes));
  QString baseDir;
  {
    const int slash = actualRes.lastIndexOf(QLatin1Char('/'));
    baseDir = (slash >= 0) ? actualRes.left(slash) : QString();
  }
  QString resBaseDir = baseDir;

  while (!xml.atEnd()) {
    xml.readNext();
    if (!xml.isStartElement())
      continue;
    const QString name = xml.name().toString();
    if (name == QLatin1String("Res")) {
      const QString baseLoc = localAttribute(xml, "BaseLoc").trimmed();
      if (!baseLoc.isEmpty()) {
        const QString resolved = resolveOfdPart(actualRes, baseLoc);
        if (!resolved.isEmpty())
          resBaseDir = resolved;
      }
    } else if (name == QLatin1String("ColorSpace")) {
      OfdColorSpace cs;
      cs.id = parseIntAttr(xml, "ID", -1);
      const QString t = localAttribute(xml, "Type").trimmed();
      if (!t.isEmpty())
        cs.type = t;
      cs.bitsPerComponent = parseIntAttr(xml, "BitsPerComponent", 8);
      while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isStartElement() && xml.name() == QLatin1String("CV")) {
          OfdColor c;
          c.valid = true;
          c.rawValue = xml.readElementText();
          cs.palette << resolveOfdColor(c, {}, -1).color;
        } else if (xml.isEndElement() && xml.name() == QLatin1String("ColorSpace")) {
          break;
        }
      }
      if (cs.id >= 0)
        doc.colorSpaces.insert(cs.id, cs);
    } else if (name == QLatin1String("DrawParam")) {
      OfdDrawParam dp;
      dp.id = parseIntAttr(xml, "ID", -1);
      dp.relativeId = parseIntAttr(xml, "Relative", -1);
      if (!localAttribute(xml, "LineWidth").isEmpty()) {
        dp.hasLineWidth = true;
        dp.lineWidth = parseDoubleAttr(xml, "LineWidth", 0.353);
      }
      dp.join = localAttribute(xml, "Join");
      dp.cap = localAttribute(xml, "Cap");
      if (!localAttribute(xml, "DashOffset").isEmpty()) {
        dp.hasDashOffset = true;
        dp.dashOffset = parseDoubleAttr(xml, "DashOffset", 0.0);
      }
      if (!localAttribute(xml, "DashPattern").isEmpty())
        dp.dashPattern = parseOfdDoubleList(localAttribute(xml, "DashPattern"));
      if (!localAttribute(xml, "MiterLimit").isEmpty()) {
        dp.hasMiterLimit = true;
        dp.miterLimit = parseDoubleAttr(xml, "MiterLimit", 4.234);
      }
      while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isStartElement()) {
          if (xml.name() == QLatin1String("FillColor"))
            dp.fillColor = parseColorElement(xml);
          else if (xml.name() == QLatin1String("StrokeColor"))
            dp.strokeColor = parseColorElement(xml);
        } else if (xml.isEndElement() && xml.name() == QLatin1String("DrawParam")) {
          break;
        }
      }
      if (dp.id >= 0)
        doc.drawParams.insert(dp.id, dp);
    } else if (name == QLatin1String("Font")) {
      OfdFont f;
      f.id = parseIntAttr(xml, "ID", -1);
      f.fontName = localAttribute(xml, "FontName");
      f.familyName = localAttribute(xml, "FamilyName");
      const QString cs = localAttribute(xml, "Charset");
      if (!cs.isEmpty())
        f.charset = cs;
      f.italic = parseBoolAttr(xml, "Italic", false);
      f.bold = parseBoolAttr(xml, "Bold", false);
      f.serif = parseBoolAttr(xml, "Serif", false);
      f.fixedWidth = parseBoolAttr(xml, "FixedWidth", false);
      while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isStartElement() && xml.name() == QLatin1String("FontFile")) {
          const QString loc = xml.readElementText().trimmed();
          QString candidate = resolveOfdFromDir(resBaseDir, loc);
          if (findOfdEntry(entries, candidate).isEmpty())
            candidate = resolveOfdPart(actualRes, loc);
          f.fontFile = findOfdEntry(entries, candidate);
        } else if (xml.isEndElement() && xml.name() == QLatin1String("Font")) {
          break;
        }
      }
      if (f.id >= 0)
        doc.fonts.insert(f.id, f);
    } else if (name == QLatin1String("MultiMedia")) {
      OfdMultiMedia mm;
      mm.id = parseIntAttr(xml, "ID", -1);
      const QString t = localAttribute(xml, "Type");
      if (!t.isEmpty())
        mm.type = t;
      mm.format = localAttribute(xml, "Format");
      while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isStartElement() && xml.name() == QLatin1String("MediaFile")) {
          const QString loc = xml.readElementText().trimmed();
          QString candidate = resolveOfdFromDir(resBaseDir, loc);
          if (findOfdEntry(entries, candidate).isEmpty())
            candidate = resolveOfdPart(actualRes, loc);
          mm.mediaFile = findOfdEntry(entries, candidate);
        } else if (xml.isEndElement() && xml.name() == QLatin1String("MultiMedia")) {
          break;
        }
      }
      if (mm.id >= 0)
        doc.multiMedias.insert(mm.id, mm);
    } else if (name == QLatin1String("CompositeGraphicUnit")) {
      OfdCompositeUnit unit;
      unit.id = parseIntAttr(xml, "ID", -1);
      unit.width = parseDoubleAttr(xml, "Width", 0.0);
      unit.height = parseDoubleAttr(xml, "Height", 0.0);
      while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isStartElement() && xml.name() == QLatin1String("Content")) {
          parseObjectContainerChildren(xml, QStringLiteral("Content"), unit.objects, 0);
        } else if (xml.isEndElement() && xml.name() == QLatin1String("CompositeGraphicUnit")) {
          break;
        }
      }
      if (unit.id >= 0)
        doc.compositeUnits.insert(unit.id, unit);
    }
  }
  return !xml.hasError();
}

void parseAnnotationsForDoc(const QMap<QString, QByteArray> &entries, const QString &annotsPath, OfdDoc &doc) {
  const QString actual = findOfdEntry(entries, annotsPath);
  if (actual.isEmpty())
    return;
  QList<QPair<int, QString>> pageAnnotFiles;
  {
    QXmlStreamReader xml(entries.value(actual));
    while (!xml.atEnd()) {
      xml.readNext();
      if (xml.isStartElement() && xml.name() == QLatin1String("Page")) {
        const int pageId = parseIntAttr(xml, "PageID", -1);
        while (!xml.atEnd()) {
          xml.readNext();
          if (xml.isStartElement() && xml.name() == QLatin1String("FileLoc")) {
            const QString loc = resolveOfdPart(actual, xml.readElementText().trimmed());
            if (pageId >= 0 && !loc.isEmpty())
              pageAnnotFiles << qMakePair(pageId, loc);
          } else if (xml.isEndElement() && xml.name() == QLatin1String("Page")) {
            break;
          }
        }
      }
    }
  }
  for (const auto &pair : pageAnnotFiles) {
    const QString pageAnnotEntry = findOfdEntry(entries, pair.second);
    if (pageAnnotEntry.isEmpty())
      continue;
    QXmlStreamReader xml(entries.value(pageAnnotEntry));
    OfdLayer layer;
    layer.zOrder = OfdZOrder::Foreground;
    while (!xml.atEnd()) {
      xml.readNext();
      if (xml.isStartElement() && xml.name() == QLatin1String("Annot")) {
        const bool visible = parseBoolAttr(xml, "Visible", true);
        if (!visible) {
          xml.skipCurrentElement();
          continue;
        }
        while (!xml.atEnd()) {
          xml.readNext();
          if (xml.isStartElement() && xml.name() == QLatin1String("Appearance")) {
            const OfdBox appBox = parseOfdBox(localAttribute(xml, "Boundary"));
            QList<OfdObject> objs;
            parseObjectContainerChildren(xml, QStringLiteral("Appearance"), objs, 0);
            if (appBox.valid) {
              OfdObject block;
              block.kind = OfdObject::Kind::PageBlock;
              block.hasCtm = true;
              block.ctm = QTransform::fromTranslate(appBox.x, appBox.y);
              block.children = objs;
              layer.objects << block;
            } else {
              layer.objects << objs;
            }
          } else if (xml.isEndElement() && xml.name() == QLatin1String("Annot")) {
            break;
          }
        }
      }
    }
    if (!layer.objects.isEmpty()) {
      for (OfdPageContent &pg : doc.pages) {
        if (pg.id == pair.first) {
          pg.annotLayers << layer;
          break;
        }
      }
    }
  }
}

void parseSignaturesForDoc(const QMap<QString, QByteArray> &entries, const QString &signsPath, OfdDoc &doc) {
  const QString actual = findOfdEntry(entries, signsPath);
  if (actual.isEmpty())
    return;
  QStringList sigFiles;
  {
    QXmlStreamReader xml(entries.value(actual));
    while (!xml.atEnd()) {
      xml.readNext();
      if (xml.isStartElement() && xml.name() == QLatin1String("Signature")) {
        const QString baseLoc = localAttribute(xml, "BaseLoc").trimmed();
        if (!baseLoc.isEmpty())
          sigFiles << resolveOfdPart(actual, baseLoc);
      }
    }
  }
  for (const QString &sigPart : sigFiles) {
    const QString sigEntry = findOfdEntry(entries, sigPart);
    if (sigEntry.isEmpty())
      continue;
    QList<OfdStampAnnot> localStamps;
    QString signedValueLoc;
    QXmlStreamReader xml(entries.value(sigEntry));
    while (!xml.atEnd()) {
      xml.readNext();
      if (xml.isStartElement()) {
        const QString name = xml.name().toString();
        if (name == QLatin1String("StampAnnot")) {
          OfdStampAnnot st;
          st.pageRef = parseIntAttr(xml, "PageRef", -1);
          st.boundary = parseOfdBox(localAttribute(xml, "Boundary"));
          st.clip = parseOfdBox(localAttribute(xml, "Clip"));
          if (st.pageRef >= 0 && st.boundary.valid && st.boundary.w > 0.0 && st.boundary.h > 0.0)
            localStamps << st;
        } else if (name == QLatin1String("SignedValue")) {
          signedValueLoc = resolveOfdPart(sigEntry, xml.readElementText().trimmed());
        }
      }
    }
    if (localStamps.isEmpty() || signedValueLoc.isEmpty())
      continue;
    const QString valEntry = findOfdEntry(entries, signedValueLoc);
    if (valEntry.isEmpty())
      continue;
    bool isOfdSeal = false;
    const QByteArray media = extractSealMediaFromSignedValue(entries.value(valEntry), isOfdSeal);
    if (media.isEmpty())
      continue;
    for (OfdStampAnnot &st : localStamps) {
      st.sealImageBytes = media;
      st.isOfdSeal = isOfdSeal;
      doc.stamps << st;
    }
  }
}

} // namespace detail
} // namespace ofd
} // namespace document
} // namespace FFChan
