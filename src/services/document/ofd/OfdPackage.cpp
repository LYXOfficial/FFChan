#include "services/document/ofd/OfdPackageInternal.h"

#include "core/ZipMini.h"

#include <QDir>
#include <QXmlStreamReader>

namespace FFChan {
namespace document {
namespace ofd {

namespace {

constexpr int kMaxOfdPages = 2000;
constexpr int kMaxOfdDepth = 16;
constexpr int kMaxOfdObjectsPerContainer = 100000;

bool isEncryptionMarker(const QString &entryName) {
  const int slash = entryName.lastIndexOf(QLatin1Char('/'));
  const QString base = (slash >= 0 ? entryName.mid(slash + 1) : entryName).toLower();
  return base == QLatin1String("encryptions.xml") || base == QLatin1String("decryptseed.dat") ||
         base == QLatin1String("entriesmap.dat");
}

OfdZOrder parseZOrder(const QString &val, OfdZOrder defaultVal) {
  const QString low = val.trimmed().toLower();
  if (low == QLatin1String("background"))
    return OfdZOrder::Background;
  if (low == QLatin1String("foreground"))
    return OfdZOrder::Foreground;
  if (low == QLatin1String("body"))
    return OfdZOrder::Body;
  return defaultVal;
}

} // namespace

namespace detail {

bool parseBoolAttr(const QXmlStreamReader &xml, const char *name, bool defaultVal) {
  const QString v = localAttribute(xml, name).trimmed().toLower();
  if (v.isEmpty())
    return defaultVal;
  return v == QLatin1String("true") || v == QLatin1String("1");
}

double parseDoubleAttr(const QXmlStreamReader &xml, const char *name, double defaultVal) {
  const QString v = localAttribute(xml, name).trimmed();
  if (v.isEmpty())
    return defaultVal;
  bool ok = false;
  const double d = v.toDouble(&ok);
  return ok ? d : defaultVal;
}

int parseIntAttr(const QXmlStreamReader &xml, const char *name, int defaultVal) {
  const QString v = localAttribute(xml, name).trimmed();
  if (v.isEmpty())
    return defaultVal;
  bool ok = false;
  const int n = v.toInt(&ok);
  return ok ? n : defaultVal;
}

OfdColor parseColorElement(QXmlStreamReader &xml) {
  OfdColor color;
  color.valid = true;
  color.rawValue = localAttribute(xml, "Value");
  color.alpha = qBound(0, parseIntAttr(xml, "Alpha", 255), 255);
  color.colorSpaceId = parseIntAttr(xml, "ColorSpace", -1);
  color.paletteIndex = parseIntAttr(xml, "Index", -1);

  const QString tagName = xml.name().toString();
  while (!xml.atEnd()) {
    xml.readNext();
    if (xml.isStartElement()) {
      const QString sub = xml.name().toString();
      if (sub == QLatin1String("AxialShd") || sub == QLatin1String("RadialShd")) {
        color.shading =
            (sub == QLatin1String("AxialShd")) ? OfdColor::ShadingKind::Axial : OfdColor::ShadingKind::Radial;
        const QList<double> sp = parseOfdDoubleList(localAttribute(xml, "StartPoint"));
        const QList<double> ep = parseOfdDoubleList(localAttribute(xml, "EndPoint"));
        if (sp.size() >= 2)
          color.startPoint = QPointF(sp[0], sp[1]);
        if (ep.size() >= 2)
          color.endPoint = QPointF(ep[0], ep[1]);
        color.startRadius = parseDoubleAttr(xml, "StartRadius", 0.0);
        color.endRadius = parseDoubleAttr(xml, "EndRadius", 0.0);
        color.mapType = localAttribute(xml, "MapType");
      } else if (sub == QLatin1String("Segment")) {
        const double pos = qBound(0.0, parseDoubleAttr(xml, "Position", 0.0), 1.0);
        while (!xml.atEnd()) {
          xml.readNext();
          if (xml.isStartElement() && xml.name() == QLatin1String("Color")) {
            const OfdColor stopColor = parseColorElement(xml);
            const OfdColor resolved = resolveOfdColor(stopColor, {}, -1);
            OfdShadingStop stop;
            stop.position = pos;
            stop.color = resolved.color;
            color.stops << stop;
          } else if (xml.isEndElement() && xml.name() == QLatin1String("Segment")) {
            break;
          }
        }
      }
    } else if (xml.isEndElement() && xml.name() == tagName) {
      break;
    }
  }
  return color;
}

OfdPageArea parsePageAreaElement(QXmlStreamReader &xml) {
  OfdPageArea area;
  const QString rootTag = xml.name().toString();
  while (!xml.atEnd()) {
    xml.readNext();
    if (xml.isStartElement()) {
      const QString name = xml.name().toString();
      if (name == QLatin1String("PhysicalBox"))
        area.physicalBox = parseOfdBox(xml.readElementText());
      else if (name == QLatin1String("ApplicationBox"))
        area.applicationBox = parseOfdBox(xml.readElementText());
      else if (name == QLatin1String("ContentBox"))
        area.contentBox = parseOfdBox(xml.readElementText());
      else if (name == QLatin1String("BleedBox"))
        area.bleedBox = parseOfdBox(xml.readElementText());
    } else if (xml.isEndElement() && xml.name() == rootTag) {
      break;
    }
  }
  return area;
}

void parseClipsElement(QXmlStreamReader &xml, QList<OfdClip> &clipsOut) {
  while (!xml.atEnd()) {
    xml.readNext();
    if (xml.isStartElement()) {
      const QString name = xml.name().toString();
      if (name == QLatin1String("Area")) {
        OfdClip clip;
        clip.hasCtm = parseOfdCtm(localAttribute(xml, "CTM"), clip.ctm);
        const QString drawParamIgnored = localAttribute(xml, "DrawParam");
        Q_UNUSED(drawParamIgnored);
        while (!xml.atEnd()) {
          xml.readNext();
          if (xml.isStartElement()) {
            const QString sub = xml.name().toString();
            if (sub == QLatin1String("Path")) {
              const OfdBox b = parseOfdBox(localAttribute(xml, "Boundary"));
              QTransform pathCtm;
              const bool hasPathCtm = parseOfdCtm(localAttribute(xml, "CTM"), pathCtm);
              QString abbr;
              while (!xml.atEnd()) {
                xml.readNext();
                if (xml.isStartElement() && xml.name() == QLatin1String("AbbreviatedData")) {
                  abbr = xml.readElementText();
                } else if (xml.isEndElement() && xml.name() == QLatin1String("Path")) {
                  break;
                }
              }
              QPainterPath p = parseOfdAbbreviatedData(abbr);
              if (!p.isEmpty()) {
                QTransform tr;
                if (b.valid)
                  tr.translate(b.x, b.y);
                if (hasPathCtm)
                  tr = pathCtm * tr;
                clip.path.addPath(tr.map(p));
                clip.valid = true;
              }
            } else if (sub == QLatin1String("Text")) {
              const OfdBox b = parseOfdBox(localAttribute(xml, "Boundary"));
              if (b.valid && b.w > 0 && b.h > 0) {
                clip.path.addRect(b.toRectF());
                clip.valid = true;
              }
              xml.skipCurrentElement();
            }
          } else if (xml.isEndElement() && xml.name() == QLatin1String("Area")) {
            break;
          }
        }
        if (clip.valid)
          clipsOut << clip;
      }
    } else if (xml.isEndElement() && xml.name() == QLatin1String("Clips")) {
      break;
    }
  }
}

OfdObject parseSingleObject(QXmlStreamReader &xml, const QString &tagName, int depth);

void parseObjectContainerChildren(QXmlStreamReader &xml, const QString &containerTag, QList<OfdObject> &out,
                                  int depth) {
  if (depth > kMaxOfdDepth) {
    xml.skipCurrentElement();
    return;
  }
  while (!xml.atEnd()) {
    xml.readNext();
    if (xml.isStartElement()) {
      if (out.size() >= kMaxOfdObjectsPerContainer) {
        xml.skipCurrentElement();
        continue;
      }
      const QString name = xml.name().toString();
      if (name == QLatin1String("TextObject") || name == QLatin1String("PathObject") ||
          name == QLatin1String("ImageObject") || name == QLatin1String("CompositeObject") ||
          name == QLatin1String("PageBlock")) {
        out << parseSingleObject(xml, name, depth + 1);
      } else {
        xml.skipCurrentElement();
      }
    } else if (xml.isEndElement() && xml.name() == containerTag) {
      break;
    }
  }
}

OfdObject parseSingleObject(QXmlStreamReader &xml, const QString &tagName, int depth) {
  OfdObject obj;
  obj.id = parseIntAttr(xml, "ID", -1);
  obj.boundary = parseOfdBox(localAttribute(xml, "Boundary"));
  obj.hasCtm = parseOfdCtm(localAttribute(xml, "CTM"), obj.ctm);
  obj.alpha = qBound(0, parseIntAttr(xml, "Alpha", 255), 255);
  obj.visible = parseBoolAttr(xml, "Visible", true);
  obj.drawParamId = parseIntAttr(xml, "DrawParam", -1);

  if (tagName == QLatin1String("PageBlock")) {
    obj.kind = OfdObject::Kind::PageBlock;
    parseObjectContainerChildren(xml, tagName, obj.children, depth);
    return obj;
  }

  if (tagName == QLatin1String("TextObject")) {
    obj.kind = OfdObject::Kind::Text;
    obj.fontId = parseIntAttr(xml, "Font", -1);
    obj.fontSize = qMax(0.1, parseDoubleAttr(xml, "Size", 3.5));
    obj.weight = parseIntAttr(xml, "Weight", 400);
    obj.italic = parseBoolAttr(xml, "Italic", false);
    obj.hScale = parseDoubleAttr(xml, "HScale", 1.0);
    obj.readingDirection = parseIntAttr(xml, "ReadingDirection", 0);
    obj.charDirection = parseIntAttr(xml, "CharDirection", 0);
    obj.textFill = parseBoolAttr(xml, "Fill", true);
    obj.textStroke = parseBoolAttr(xml, "Stroke", false);
    obj.lineWidth = parseDoubleAttr(xml, "LineWidth", -1.0);
  } else if (tagName == QLatin1String("PathObject")) {
    obj.kind = OfdObject::Kind::Path;
    obj.pathStroke = parseBoolAttr(xml, "Stroke", true);
    obj.pathFill = parseBoolAttr(xml, "Fill", false);
    const QString rule = localAttribute(xml, "Rule").trimmed();
    if (!rule.isEmpty())
      obj.fillRule = rule;
    obj.lineWidth = parseDoubleAttr(xml, "LineWidth", -1.0);
    obj.cap = localAttribute(xml, "Cap");
    obj.join = localAttribute(xml, "Join");
    obj.miterLimit = parseDoubleAttr(xml, "MiterLimit", -1.0);
    const QString dashOffStr = localAttribute(xml, "DashOffset");
    if (!dashOffStr.isEmpty()) {
      obj.hasDashOffset = true;
      obj.dashOffset = dashOffStr.toDouble();
    }
    const QString dashPatStr = localAttribute(xml, "DashPattern");
    if (!dashPatStr.isEmpty())
      obj.dashPattern = parseOfdDoubleList(dashPatStr);
  } else if (tagName == QLatin1String("ImageObject")) {
    obj.kind = OfdObject::Kind::Image;
    obj.resourceId = parseIntAttr(xml, "ResourceID", -1);
    obj.imageMaskId = parseIntAttr(xml, "ImageMask", -1);
  } else if (tagName == QLatin1String("CompositeObject")) {
    obj.kind = OfdObject::Kind::Composite;
    obj.resourceId = parseIntAttr(xml, "ResourceID", -1);
  }

  while (!xml.atEnd()) {
    xml.readNext();
    if (xml.isStartElement()) {
      const QString sub = xml.name().toString();
      if (sub == QLatin1String("Clips")) {
        parseClipsElement(xml, obj.clips);
      } else if (sub == QLatin1String("FillColor")) {
        obj.fillColor = parseColorElement(xml);
      } else if (sub == QLatin1String("StrokeColor")) {
        obj.strokeColor = parseColorElement(xml);
      } else if (sub == QLatin1String("AbbreviatedData")) {
        obj.abbreviatedData = xml.readElementText();
      } else if (sub == QLatin1String("TextCode")) {
        OfdTextCode code;
        const QString xAttr = localAttribute(xml, "X");
        const QString yAttr = localAttribute(xml, "Y");
        code.hasX = !xAttr.isEmpty();
        code.hasY = !yAttr.isEmpty();
        code.x = code.hasX ? xAttr.toDouble() : 0.0;
        code.y = code.hasY ? yAttr.toDouble() : 0.0;
        code.deltaX = parseOfdDeltaArray(localAttribute(xml, "DeltaX"));
        code.deltaY = parseOfdDeltaArray(localAttribute(xml, "DeltaY"));
        code.text = xml.readElementText(QXmlStreamReader::IncludeChildElements);
        obj.textCodes << code;
      } else if (sub == QLatin1String("CGTransform")) {
        OfdCgTransform cg;
        cg.codePosition = parseIntAttr(xml, "CodePosition", 0);
        cg.codeCount = parseIntAttr(xml, "CodeCount", 0);
        cg.glyphCount = parseIntAttr(xml, "GlyphCount", 0);
        while (!xml.atEnd()) {
          xml.readNext();
          if (xml.isStartElement() && xml.name() == QLatin1String("Glyphs")) {
            const QList<double> nums = parseOfdDoubleList(xml.readElementText());
            for (double d : nums)
              cg.glyphs << static_cast<int>(d);
          } else if (xml.isEndElement() && xml.name() == QLatin1String("CGTransform")) {
            break;
          }
        }
        obj.cgTransforms << cg;
      } else {
        xml.skipCurrentElement();
      }
    } else if (xml.isEndElement() && xml.name() == tagName) {
      break;
    }
  }
  return obj;
}

} // namespace detail

namespace {

bool parsePageContentXml(const QByteArray &xmlBytes, const QString &partPath, OfdPageContent &out) {
  out.partPath = partPath;
  QXmlStreamReader xml(xmlBytes);
  while (!xml.atEnd()) {
    xml.readNext();
    if (xml.isStartElement()) {
      const QString name = xml.name().toString();
      if (name == QLatin1String("Area")) {
        out.area = detail::parsePageAreaElement(xml);
        out.hasArea = true;
      } else if (name == QLatin1String("Template")) {
        OfdTemplateRef ref;
        ref.templateId = detail::parseIntAttr(xml, "TemplateID", -1);
        ref.zOrder = parseZOrder(localAttribute(xml, "ZOrder"), OfdZOrder::Background);
        if (ref.templateId >= 0)
          out.templates << ref;
      } else if (name == QLatin1String("Layer")) {
        OfdLayer layer;
        layer.id = detail::parseIntAttr(xml, "ID", -1);
        layer.zOrder = parseZOrder(localAttribute(xml, "Type"), OfdZOrder::Body);
        layer.drawParamId = detail::parseIntAttr(xml, "DrawParam", -1);
        detail::parseObjectContainerChildren(xml, QStringLiteral("Layer"), layer.objects, 0);
        out.layers << layer;
      }
    }
  }
  return !xml.hasError();
}

} // namespace

QString findOfdEntry(const QMap<QString, QByteArray> &entries, const QString &name) {
  if (name.isEmpty())
    return QString();
  if (entries.contains(name))
    return name;
  const QString lower = name.toLower();
  for (auto it = entries.cbegin(); it != entries.cend(); ++it) {
    if (it.key().toLower() == lower)
      return it.key();
  }
  return QString();
}

QString resolveOfdFromDir(const QString &baseDir, const QString &loc) {
  if (loc.trimmed().isEmpty())
    return QString();
  QString clean = loc.trimmed();
  clean.replace(QLatin1Char('\\'), QLatin1Char('/'));
  if (clean.startsWith(QLatin1Char('/'))) {
    clean = clean.mid(1);
  } else if (!baseDir.isEmpty()) {
    clean = baseDir + QLatin1Char('/') + clean;
  }
  return QDir::cleanPath(clean);
}

QString resolveOfdPart(const QString &baseFile, const QString &loc) {
  if (loc.trimmed().isEmpty())
    return QString();
  QString clean = loc.trimmed();
  clean.replace(QLatin1Char('\\'), QLatin1Char('/'));
  if (clean.startsWith(QLatin1Char('/'))) {
    clean = clean.mid(1);
  } else {
    const int slash = baseFile.lastIndexOf(QLatin1Char('/'));
    if (slash >= 0)
      clean = baseFile.left(slash + 1) + clean;
  }
  return QDir::cleanPath(clean);
}

OfdPackageData loadOfdPackageFromEntries(QMap<QString, QByteArray> entries) {
  OfdPackageData pkg;
  pkg.entries = std::move(entries);
  for (auto it = pkg.entries.cbegin(); it != pkg.entries.cend(); ++it) {
    if (isEncryptionMarker(it.key())) {
      pkg.status = OfdReadResult::Encrypted;
      return pkg;
    }
  }

  const QString ofdXmlName = findOfdEntry(pkg.entries, QStringLiteral("OFD.xml"));
  if (ofdXmlName.isEmpty()) {
    pkg.status = OfdReadResult::NotOfd;
    return pkg;
  }

  struct DocBodyRef {
    OfdDocInfo info;
    QString docRoot;
    QString signatures;
  };
  QList<DocBodyRef> bodies;
  {
    QXmlStreamReader xml(pkg.entries.value(ofdXmlName));
    DocBodyRef cur;
    bool inBody = false;
    while (!xml.atEnd()) {
      xml.readNext();
      if (xml.isStartElement()) {
        const QString name = xml.name().toString();
        if (name == QLatin1String("DocBody")) {
          inBody = true;
          cur = DocBodyRef{};
        } else if (inBody) {
          if (name == QLatin1String("DocID"))
            cur.info.docId = xml.readElementText().trimmed();
          else if (name == QLatin1String("Title"))
            cur.info.title = xml.readElementText().trimmed();
          else if (name == QLatin1String("Author"))
            cur.info.author = xml.readElementText().trimmed();
          else if (name == QLatin1String("Subject"))
            cur.info.subject = xml.readElementText().trimmed();
          else if (name == QLatin1String("Creator"))
            cur.info.creator = xml.readElementText().trimmed();
          else if (name == QLatin1String("CreatorVersion"))
            cur.info.creatorVersion = xml.readElementText().trimmed();
          else if (name == QLatin1String("CreationDate"))
            cur.info.creationDate = xml.readElementText().trimmed();
          else if (name == QLatin1String("ModDate"))
            cur.info.modDate = xml.readElementText().trimmed();
          else if (name == QLatin1String("DocRoot"))
            cur.docRoot = resolveOfdPart(ofdXmlName, xml.readElementText().trimmed());
          else if (name == QLatin1String("Signatures"))
            cur.signatures = resolveOfdPart(ofdXmlName, xml.readElementText().trimmed());
        }
      } else if (xml.isEndElement() && xml.name() == QLatin1String("DocBody")) {
        if (!cur.docRoot.isEmpty())
          bodies << cur;
        inBody = false;
      }
    }
    if (xml.hasError() || bodies.isEmpty()) {
      pkg.status = OfdReadResult::Corrupt;
      return pkg;
    }
  }

  for (const DocBodyRef &body : bodies) {
    const QString documentName = findOfdEntry(pkg.entries, body.docRoot);
    if (documentName.isEmpty())
      continue;

    OfdDoc doc;
    doc.docRootPath = documentName;
    doc.info = body.info;

    QStringList publicResPaths;
    QStringList docResPaths;
    QList<QPair<int, QString>> templateRefs;
    QList<QPair<int, QString>> pageRefs;
    QString annotsPath;

    {
      QXmlStreamReader xml(pkg.entries.value(documentName));
      while (!xml.atEnd()) {
        xml.readNext();
        if (!xml.isStartElement())
          continue;
        const QString name = xml.name().toString();
        if (name == QLatin1String("PageArea")) {
          doc.defaultArea = detail::parsePageAreaElement(xml);
        } else if (name == QLatin1String("DefaultCS")) {
          doc.defaultColorSpaceId = xml.readElementText().trimmed().toInt();
        } else if (name == QLatin1String("PublicRes")) {
          publicResPaths << resolveOfdPart(documentName, xml.readElementText().trimmed());
        } else if (name == QLatin1String("DocumentRes")) {
          docResPaths << resolveOfdPart(documentName, xml.readElementText().trimmed());
        } else if (name == QLatin1String("TemplatePage")) {
          const int tid = detail::parseIntAttr(xml, "ID", -1);
          const QString loc = resolveOfdPart(documentName, localAttribute(xml, "BaseLoc"));
          if (tid >= 0 && !loc.isEmpty())
            templateRefs << qMakePair(tid, loc);
        } else if (name == QLatin1String("Page")) {
          const int pid = detail::parseIntAttr(xml, "ID", -1);
          const QString loc = resolveOfdPart(documentName, localAttribute(xml, "BaseLoc"));
          if (!loc.isEmpty() && pageRefs.size() < kMaxOfdPages)
            pageRefs << qMakePair(pid, loc);
        } else if (name == QLatin1String("Annotations")) {
          annotsPath = resolveOfdPart(documentName, xml.readElementText().trimmed());
        }
      }
      if (xml.hasError()) {
        pkg.status = OfdReadResult::Corrupt;
        return pkg;
      }
    }

    for (const QString &res : publicResPaths)
      detail::parseResourceXml(pkg.entries, res, doc);
    for (const QString &res : docResPaths)
      detail::parseResourceXml(pkg.entries, res, doc);

    for (const auto &tpl : templateRefs) {
      const QString tplEntry = findOfdEntry(pkg.entries, tpl.second);
      if (tplEntry.isEmpty())
        continue;
      OfdPageContent tplPage;
      tplPage.id = tpl.first;
      if (parsePageContentXml(pkg.entries.value(tplEntry), tplEntry, tplPage))
        doc.templatePages.insert(tpl.first, tplPage);
    }

    for (const auto &pgRef : pageRefs) {
      const QString pgEntry = findOfdEntry(pkg.entries, pgRef.second);
      if (pgEntry.isEmpty())
        continue;
      OfdPageContent page;
      page.id = pgRef.first;
      if (!parsePageContentXml(pkg.entries.value(pgEntry), pgEntry, page)) {
        pkg.status = OfdReadResult::Corrupt;
        return pkg;
      }
      doc.pages << page;
    }

    if (!annotsPath.isEmpty())
      detail::parseAnnotationsForDoc(pkg.entries, annotsPath, doc);
    if (!body.signatures.isEmpty())
      detail::parseSignaturesForDoc(pkg.entries, body.signatures, doc);

    if (!doc.pages.isEmpty())
      pkg.docs << doc;
  }

  if (pkg.docs.isEmpty()) {
    pkg.status = OfdReadResult::Corrupt;
    return pkg;
  }
  pkg.status = OfdReadResult::Ok;
  return pkg;
}

OfdPackageData loadOfdPackage(const QString &ofdPath) {
  QMap<QString, QByteArray> entries;
  if (!ZipMini::readAllEntries(ofdPath, entries)) {
    OfdPackageData pkg;
    pkg.status = OfdReadResult::NotOfd;
    return pkg;
  }
  return loadOfdPackageFromEntries(std::move(entries));
}

} // namespace ofd
} // namespace document
} // namespace FFChan
