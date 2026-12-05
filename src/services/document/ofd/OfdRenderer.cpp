#include "services/document/ofd/OfdRenderer.h"

#include "core/ZipMini.h"
#include "services/document/ofd/OfdPackage.h"
#include "services/document/ofd/OfdTextExtractor.h"

#include <QBrush>
#include <QFont>
#include <QFontDatabase>
#include <QGlyphRun>
#include <QLinearGradient>
#include <QPainter>
#include <QPen>
#include <QRadialGradient>
#include <QRawFont>
#include <QSet>
#include <QtMath>
#include <algorithm>

namespace FFChan {
namespace document {
namespace ofd {

namespace {

// 100 painter units per mm avoids integer pixel-size quantization for fonts & strokes
// on both QImage and QPdfWriter regardless of paint-device logical DPI.
constexpr double kUnitsPerMm = 100.0;

struct RenderContext {
  const OfdPackageData &pkg;
  const OfdDoc &doc;
  bool isPdfDevice = false;
  QMap<int, QImage> imageCache;
  QMap<int, QRawFont> rawFontCache;
  QMap<int, QString> familyCache;
  QSet<int> activeComposites;
};

OfdDrawParam resolveDrawParamChain(const OfdDoc &doc, int paramId) {
  OfdDrawParam merged;
  if (paramId < 0 || !doc.drawParams.contains(paramId))
    return merged;

  QList<int> chain;
  int cur = paramId;
  for (int depth = 0; depth < 16 && cur >= 0 && doc.drawParams.contains(cur); ++depth) {
    if (chain.contains(cur))
      break;
    chain.prepend(cur);
    cur = doc.drawParams.value(cur).relativeId;
  }

  for (int id : chain) {
    const OfdDrawParam &dp = doc.drawParams.value(id);
    if (dp.hasLineWidth) {
      merged.hasLineWidth = true;
      merged.lineWidth = dp.lineWidth;
    }
    if (!dp.join.isEmpty())
      merged.join = dp.join;
    if (!dp.cap.isEmpty())
      merged.cap = dp.cap;
    if (dp.hasDashOffset) {
      merged.hasDashOffset = true;
      merged.dashOffset = dp.dashOffset;
    }
    if (!dp.dashPattern.isEmpty())
      merged.dashPattern = dp.dashPattern;
    if (dp.hasMiterLimit) {
      merged.hasMiterLimit = true;
      merged.miterLimit = dp.miterLimit;
    }
    if (dp.fillColor.valid)
      merged.fillColor = dp.fillColor;
    if (dp.strokeColor.valid)
      merged.strokeColor = dp.strokeColor;
  }
  return merged;
}

QBrush makeOfdBrush(const OfdColor &raw, const OfdDoc &doc) {
  const OfdColor c = resolveOfdColor(raw, doc.colorSpaces, doc.defaultColorSpaceId);
  if (c.shading == OfdColor::ShadingKind::Axial && !c.stops.isEmpty()) {
    QLinearGradient grad(c.startPoint * kUnitsPerMm, c.endPoint * kUnitsPerMm);
    if (c.mapType.compare(QLatin1String("Repeat"), Qt::CaseInsensitive) == 0)
      grad.setSpread(QGradient::RepeatSpread);
    else if (c.mapType.compare(QLatin1String("Reflect"), Qt::CaseInsensitive) == 0)
      grad.setSpread(QGradient::ReflectSpread);
    for (const OfdShadingStop &s : c.stops) {
      QColor sc = s.color;
      sc.setAlpha(qRound(sc.alpha() * (c.alpha / 255.0)));
      grad.setColorAt(s.position, sc);
    }
    return QBrush(grad);
  }
  if (c.shading == OfdColor::ShadingKind::Radial && !c.stops.isEmpty()) {
    QRadialGradient grad(c.endPoint * kUnitsPerMm, qMax(1.0, c.endRadius * kUnitsPerMm),
                         c.startPoint * kUnitsPerMm, qMax(0.0, c.startRadius * kUnitsPerMm));
    for (const OfdShadingStop &s : c.stops) {
      QColor sc = s.color;
      sc.setAlpha(qRound(sc.alpha() * (c.alpha / 255.0)));
      grad.setColorAt(s.position, sc);
    }
    return QBrush(grad);
  }
  return QBrush(c.color);
}

QPen makeOfdPen(const OfdColor &rawColor, const OfdDoc &doc, double lineWidthMm, const QString &cap,
                const QString &join, double miterLimit, double dashOffsetMm, const QList<double> &dashPatternMm) {
  const OfdColor c = resolveOfdColor(rawColor, doc.colorSpaces, doc.defaultColorSpaceId);
  QPen pen(c.color);
  const double lw = (lineWidthMm > 0.0) ? lineWidthMm : 0.353;
  pen.setWidthF(lw * kUnitsPerMm);

  if (cap.compare(QLatin1String("Round"), Qt::CaseInsensitive) == 0)
    pen.setCapStyle(Qt::RoundCap);
  else if (cap.compare(QLatin1String("Square"), Qt::CaseInsensitive) == 0)
    pen.setCapStyle(Qt::SquareCap);
  else
    pen.setCapStyle(Qt::FlatCap);

  if (join.compare(QLatin1String("Round"), Qt::CaseInsensitive) == 0)
    pen.setJoinStyle(Qt::RoundJoin);
  else if (join.compare(QLatin1String("Bevel"), Qt::CaseInsensitive) == 0)
    pen.setJoinStyle(Qt::BevelJoin);
  else
    pen.setJoinStyle(Qt::MiterJoin);

  if (miterLimit > 0.0)
    pen.setMiterLimit(miterLimit);

  if (!dashPatternMm.isEmpty()) {
    QList<qreal> pattern;
    pattern.reserve(dashPatternMm.size() + 1);
    const double scale = qMax(0.01, lw);
    for (double d : dashPatternMm) {
      if (d > 0.0)
        pattern << (d / scale);
    }
    if (!pattern.isEmpty()) {
      if (pattern.size() % 2 == 1)
        pattern << pattern.first();
      pen.setDashPattern(pattern);
      pen.setDashOffset(dashOffsetMm / scale);
    }
  }
  return pen;
}

QString pickSystemFontFamily(const OfdFont &fontInfo) {
  static const QStringList allFamilies = QFontDatabase::families();
  auto findMatch = [&](const QStringList &candidates) -> QString {
    for (const QString &cand : candidates) {
      for (const QString &f : allFamilies) {
        if (f.compare(cand, Qt::CaseInsensitive) == 0)
          return f;
      }
    }
    return QString();
  };

  QStringList tries;
  if (!fontInfo.familyName.isEmpty())
    tries << fontInfo.familyName;
  if (!fontInfo.fontName.isEmpty())
    tries << fontInfo.fontName;

  const QString joined = (fontInfo.fontName + QLatin1Char(' ') + fontInfo.familyName).toLower();
  if (joined.contains(QStringLiteral("楷")) || joined.contains(QStringLiteral("kaiti")) ||
      joined.contains(QStringLiteral("stkaiti"))) {
    tries << QStringLiteral("KaiTi") << QStringLiteral("KaiTi_GB2312") << QStringLiteral("AR PL UKai CN")
          << QStringLiteral("Kaiti SC") << QStringLiteral("Noto Serif CJK SC");
  } else if (joined.contains(QStringLiteral("仿宋")) || joined.contains(QStringLiteral("fangsong"))) {
    tries << QStringLiteral("FangSong") << QStringLiteral("FangSong_GB2312") << QStringLiteral("STFangsong")
          << QStringLiteral("Noto Serif CJK SC");
  } else if (joined.contains(QStringLiteral("黑")) || joined.contains(QStringLiteral("hei")) ||
             joined.contains(QStringLiteral("yahei")) || joined.contains(QStringLiteral("雅黑"))) {
    tries << QStringLiteral("SimHei") << QStringLiteral("Microsoft YaHei") << QStringLiteral("Noto Sans CJK SC")
          << QStringLiteral("WenQuanYi Micro Hei") << QStringLiteral("WenQuanYi Zen Hei");
  } else if (joined.contains(QStringLiteral("宋")) || joined.contains(QStringLiteral("song")) ||
             fontInfo.serif) {
    tries << QStringLiteral("SimSun") << QStringLiteral("NSimSun") << QStringLiteral("Noto Serif CJK SC")
          << QStringLiteral("Songti SC") << QStringLiteral("Noto Sans CJK SC");
  }

  tries << QStringLiteral("Noto Sans CJK SC") << QStringLiteral("Source Han Sans SC")
        << QStringLiteral("Microsoft YaHei") << QStringLiteral("WenQuanYi Micro Hei")
        << QStringLiteral("DejaVu Sans");

  QString hit = findMatch(tries);
  if (!hit.isEmpty())
    return hit;
  return QFont().defaultFamily();
}

QString resolveFontFamily(RenderContext &ctx, int fontId, OfdFont &fontMetaOut) {
  if (ctx.doc.fonts.contains(fontId))
    fontMetaOut = ctx.doc.fonts.value(fontId);
  if (ctx.familyCache.contains(fontId))
    return ctx.familyCache.value(fontId);
  const QString fam = pickSystemFontFamily(fontMetaOut);
  ctx.familyCache.insert(fontId, fam);
  return fam;
}

QRawFont resolveRawFont(RenderContext &ctx, int fontId, double pixelSize) {
  if (!ctx.doc.fonts.contains(fontId))
    return QRawFont();
  const OfdFont &meta = ctx.doc.fonts.value(fontId);
  if (meta.fontFile.isEmpty())
    return QRawFont();
  if (!ctx.rawFontCache.contains(fontId)) {
    const QByteArray data = ctx.pkg.entries.value(meta.fontFile);
    QRawFont rf(data, pixelSize);
    ctx.rawFontCache.insert(fontId, rf);
  }
  QRawFont rf = ctx.rawFontCache.value(fontId);
  if (rf.isValid())
    rf.setPixelSize(pixelSize);
  return rf;
}

QImage resolveImage(RenderContext &ctx, int resourceId) {
  if (ctx.imageCache.contains(resourceId))
    return ctx.imageCache.value(resourceId);
  QImage img;
  if (ctx.doc.multiMedias.contains(resourceId)) {
    const QString file = ctx.doc.multiMedias.value(resourceId).mediaFile;
    if (!file.isEmpty() && ctx.pkg.entries.contains(file)) {
      img = QImage::fromData(ctx.pkg.entries.value(file));
    }
  }
  ctx.imageCache.insert(resourceId, img);
  return img;
}

QTransform mmTransformToPainter(const QTransform &mmTr) {
  // Scale translation components (dx, dy) from mm to kUnitsPerMm while keeping linear part.
  return QTransform(mmTr.m11(), mmTr.m12(), mmTr.m21(), mmTr.m22(), mmTr.dx() * kUnitsPerMm,
                    mmTr.dy() * kUnitsPerMm);
}

void applyClips(QPainter &painter, const QList<OfdClip> &clips) {
  for (const OfdClip &clip : clips) {
    if (!clip.valid || clip.path.isEmpty())
      continue;
    QPainterPath mapped = clip.path;
    if (clip.hasCtm)
      mapped = clip.ctm.map(mapped);
    const QTransform toUnits = QTransform::fromScale(kUnitsPerMm, kUnitsPerMm);
    painter.setClipPath(toUnits.map(mapped), Qt::IntersectClip);
  }
}

void renderObjects(RenderContext &ctx, const QList<OfdObject> &objects, int inheritedDrawParam, QPainter &painter,
                   int depth);

void renderPathObject(RenderContext &ctx, const OfdObject &obj, const OfdDrawParam &dp, QPainter &painter) {
  QPainterPath path = parseOfdAbbreviatedData(obj.abbreviatedData);
  if (path.isEmpty())
    return;
  if (obj.fillRule.compare(QLatin1String("EvenOdd"), Qt::CaseInsensitive) == 0)
    path.setFillRule(Qt::OddEvenFill);
  else
    path.setFillRule(Qt::WindingFill);

  const QTransform toUnits = QTransform::fromScale(kUnitsPerMm, kUnitsPerMm);
  path = toUnits.map(path);

  painter.save();
  if (obj.boundary.valid)
    painter.translate(obj.boundary.x * kUnitsPerMm, obj.boundary.y * kUnitsPerMm);
  if (obj.hasCtm)
    painter.setTransform(mmTransformToPainter(obj.ctm), true);

  if (obj.pathFill) {
    const OfdColor fc = obj.fillColor.valid ? obj.fillColor : dp.fillColor;
    QColor fallbackBlack;
    if (!fc.valid) {
      OfdColor defColor;
      defColor.valid = true;
      defColor.rawValue = QStringLiteral("0 0 0");
      painter.setBrush(makeOfdBrush(defColor, ctx.doc));
    } else {
      painter.setBrush(makeOfdBrush(fc, ctx.doc));
    }
  } else {
    painter.setBrush(Qt::NoBrush);
  }

  if (obj.pathStroke) {
    OfdColor sc = obj.strokeColor.valid ? obj.strokeColor : dp.strokeColor;
    if (!sc.valid) {
      sc.valid = true;
      sc.rawValue = QStringLiteral("0 0 0");
    }
    const double lw = (obj.lineWidth > 0.0) ? obj.lineWidth : (dp.hasLineWidth ? dp.lineWidth : 0.353);
    const QString cap = !obj.cap.isEmpty() ? obj.cap : dp.cap;
    const QString join = !obj.join.isEmpty() ? obj.join : dp.join;
    const double miter = (obj.miterLimit > 0.0) ? obj.miterLimit : (dp.hasMiterLimit ? dp.miterLimit : 4.234);
    const double dashOff = obj.hasDashOffset ? obj.dashOffset : (dp.hasDashOffset ? dp.dashOffset : 0.0);
    const QList<double> dashPat = !obj.dashPattern.isEmpty() ? obj.dashPattern : dp.dashPattern;
    painter.setPen(makeOfdPen(sc, ctx.doc, lw, cap, join, miter, dashOff, dashPat));
  } else {
    painter.setPen(Qt::NoPen);
  }

  painter.drawPath(path);
  painter.restore();
}

void renderImageObject(RenderContext &ctx, const OfdObject &obj, QPainter &painter) {
  const QImage img = resolveImage(ctx, obj.resourceId);
  if (img.isNull())
    return;

  painter.save();
  if (obj.boundary.valid) {
    painter.setClipRect(QRectF(obj.boundary.x * kUnitsPerMm, obj.boundary.y * kUnitsPerMm,
                               obj.boundary.w * kUnitsPerMm, obj.boundary.h * kUnitsPerMm),
                        Qt::IntersectClip);
    painter.translate(obj.boundary.x * kUnitsPerMm, obj.boundary.y * kUnitsPerMm);
  }

  if (obj.hasCtm) {
    // GB/T 33190 §10: ImageObject occupies unit square [0,0,1,1] transformed by CTM.
    painter.setTransform(mmTransformToPainter(obj.ctm), true);
    painter.drawImage(QRectF(0.0, 0.0, 1.0 * kUnitsPerMm, 1.0 * kUnitsPerMm), img);
  } else if (obj.boundary.valid) {
    painter.drawImage(QRectF(0.0, 0.0, obj.boundary.w * kUnitsPerMm, obj.boundary.h * kUnitsPerMm), img);
  }
  painter.restore();
}

void renderTextObject(RenderContext &ctx, const OfdObject &obj, const OfdDrawParam &dp, QPainter &painter) {
  if (obj.textCodes.isEmpty() && obj.cgTransforms.isEmpty())
    return;

  OfdFont fontMeta;
  const QString family = resolveFontFamily(ctx, obj.fontId, fontMeta);
  const double pxSize = qMax(1.0, obj.fontSize * kUnitsPerMm);

  QFont font(family);
  font.setPixelSize(qRound(pxSize));
  font.setBold(fontMeta.bold || obj.weight >= 600);
  font.setItalic(fontMeta.italic || obj.italic);
  font.setStyleStrategy(QFont::PreferAntialias);

  OfdColor fc = obj.fillColor.valid ? obj.fillColor : dp.fillColor;
  if (!fc.valid) {
    fc.valid = true;
    fc.rawValue = QStringLiteral("0 0 0");
  }
  const OfdColor resolvedFill = resolveOfdColor(fc, ctx.doc.colorSpaces, ctx.doc.defaultColorSpaceId);

  QRawFont rawFont = resolveRawFont(ctx, obj.fontId, pxSize);
  const bool canUseRawFont = !ctx.isPdfDevice && rawFont.isValid();

  painter.save();
  painter.setFont(font);
  painter.setPen(obj.textFill ? QPen(resolvedFill.color) : Qt::NoPen);

  // If TextObject has explicit CTM, apply Boundary translate + CTM once around local TextCode origin.
  const bool useLocalCtm = obj.hasCtm;
  if (useLocalCtm) {
    if (obj.boundary.valid)
      painter.translate(obj.boundary.x * kUnitsPerMm, obj.boundary.y * kUnitsPerMm);
    painter.setTransform(mmTransformToPainter(obj.ctm), true);
  }

  for (const OfdTextCode &code : obj.textCodes) {
    if (code.text.isEmpty())
      continue;

    QPointF originMm;
    if (useLocalCtm) {
      originMm = QPointF(code.hasX ? code.x : 0.0, code.hasY ? code.y : 0.0);
    } else {
      originMm = resolveOfdTextCodeOrigin(obj, code, QTransform());
    }

    const QStringList lines = code.text.split(QLatin1Char('\n'));
    double curLineY = originMm.y();
    for (const QString &line : lines) {
      if (line.isEmpty()) {
        curLineY += obj.fontSize * 1.2;
        continue;
      }

      if (code.deltaX.isEmpty() && code.deltaY.isEmpty() && qFuzzyCompare(obj.hScale, 1.0) &&
          obj.charDirection == 0 && obj.readingDirection == 0) {
        painter.drawText(QPointF(originMm.x() * kUnitsPerMm, curLineY * kUnitsPerMm), line);
      } else {
        const QList<uint> cps = utf8ToCodePoints(line);
        double cx = originMm.x();
        double cy = curLineY;
        const QFontMetricsF fm(font);

        for (int i = 0; i < cps.size(); ++i) {
          const QString glyphStr = QString::fromUcs4(reinterpret_cast<const char32_t *>(&cps[i]), 1);
          painter.save();
          painter.translate(cx * kUnitsPerMm, cy * kUnitsPerMm);
          if (obj.charDirection != 0)
            painter.rotate(obj.charDirection);
          if (!qFuzzyCompare(obj.hScale, 1.0) && obj.hScale > 0.05)
            painter.scale(obj.hScale, 1.0);

          bool drewRaw = false;
          if (canUseRawFont && rawFont.supportsCharacter(cps[i])) {
            const QList<quint32> gids = rawFont.glyphIndexesForString(glyphStr);
            if (!gids.isEmpty() && gids.first() != 0) {
              QGlyphRun run;
              run.setRawFont(rawFont);
              run.setGlyphIndexes(gids.mid(0, 1));
              run.setPositions({QPointF(0.0, 0.0)});
              painter.drawGlyphRun(QPointF(0.0, 0.0), run);
              drewRaw = true;
            }
          }
          if (!drewRaw)
            painter.drawText(QPointF(0.0, 0.0), glyphStr);
          painter.restore();

          if (i < code.deltaX.size())
            cx += code.deltaX.at(i);
          else if (!code.deltaX.isEmpty() || code.deltaY.isEmpty())
            cx += (fm.horizontalAdvance(glyphStr) / kUnitsPerMm) * obj.hScale;
          if (i < code.deltaY.size())
            cy += code.deltaY.at(i);
        }
      }
      curLineY += obj.fontSize * 1.2;
    }
  }
  painter.restore();
}

void renderObjects(RenderContext &ctx, const QList<OfdObject> &objects, int inheritedDrawParam, QPainter &painter,
                   int depth) {
  if (depth > 16)
    return;
  for (const OfdObject &obj : objects) {
    if (!obj.visible || obj.alpha <= 0)
      continue;
    const int dpId = (obj.drawParamId >= 0) ? obj.drawParamId : inheritedDrawParam;
    const OfdDrawParam dp = resolveDrawParamChain(ctx.doc, dpId);

    painter.save();
    if (obj.alpha < 255)
      painter.setOpacity(painter.opacity() * (obj.alpha / 255.0));
    if (!obj.clips.isEmpty())
      applyClips(painter, obj.clips);

    if (obj.kind == OfdObject::Kind::PageBlock) {
      if (obj.hasCtm)
        painter.setTransform(mmTransformToPainter(obj.ctm), true);
      renderObjects(ctx, obj.children, dpId, painter, depth + 1);
    } else if (obj.kind == OfdObject::Kind::Composite) {
      if (!ctx.activeComposites.contains(obj.resourceId) && ctx.doc.compositeUnits.contains(obj.resourceId)) {
        if (obj.boundary.valid)
          painter.translate(obj.boundary.x * kUnitsPerMm, obj.boundary.y * kUnitsPerMm);
        if (obj.hasCtm)
          painter.setTransform(mmTransformToPainter(obj.ctm), true);
        ctx.activeComposites.insert(obj.resourceId);
        renderObjects(ctx, ctx.doc.compositeUnits.value(obj.resourceId).objects, dpId, painter, depth + 1);
        ctx.activeComposites.remove(obj.resourceId);
      }
    } else if (obj.kind == OfdObject::Kind::Path) {
      renderPathObject(ctx, obj, dp, painter);
    } else if (obj.kind == OfdObject::Kind::Image) {
      renderImageObject(ctx, obj, painter);
    } else if (obj.kind == OfdObject::Kind::Text) {
      renderTextObject(ctx, obj, dp, painter);
    }
    painter.restore();
  }
}

void renderStampAnnotations(const OfdDoc &doc, const OfdPageContent &page, QPainter &painter, bool isPdfDevice) {
  for (const OfdStampAnnot &st : doc.stamps) {
    if (st.pageRef != page.id || !st.boundary.valid)
      continue;
    painter.save();
    if (st.clip.valid && st.clip.w > 0.0 && st.clip.h > 0.0) {
      painter.setClipRect(QRectF((st.boundary.x + st.clip.x) * kUnitsPerMm,
                                 (st.boundary.y + st.clip.y) * kUnitsPerMm, st.clip.w * kUnitsPerMm,
                                 st.clip.h * kUnitsPerMm),
                          Qt::IntersectClip);
    }
    if (st.isOfdSeal) {
      QMap<QString, QByteArray> sealEntries;
      if (ZipMini::readAllEntriesFromBytes(st.sealImageBytes, sealEntries)) {
        const OfdPackageData sealPkg = loadOfdPackageFromEntries(std::move(sealEntries));
        if (sealPkg.status == OfdReadResult::Ok && sealPkg.totalPages() > 0) {
          painter.translate(st.boundary.x * kUnitsPerMm, st.boundary.y * kUnitsPerMm);
          QSizeF sealMm;
          int sd = 0, sp = 0;
          if (locateOfdPage(sealPkg, 0, sd, sp, sealMm) && sealMm.width() > 0.0 && sealMm.height() > 0.0) {
            painter.scale(st.boundary.w / sealMm.width(), st.boundary.h / sealMm.height());
            renderOfdPageToPainter(sealPkg, sd, sp, painter,
                                   QSizeF(sealMm.width() * kUnitsPerMm, sealMm.height() * kUnitsPerMm), isPdfDevice);
          }
        }
      }
    } else {
      const QImage sealImg = QImage::fromData(st.sealImageBytes);
      if (!sealImg.isNull()) {
        painter.drawImage(QRectF(st.boundary.x * kUnitsPerMm, st.boundary.y * kUnitsPerMm,
                                 st.boundary.w * kUnitsPerMm, st.boundary.h * kUnitsPerMm),
                          sealImg);
      }
    }
    painter.restore();
  }
}

} // namespace

bool locateOfdPage(const OfdPackageData &pkg, int globalPageIndex, int &docIndexOut, int &localPageIndexOut,
                   QSizeF &pageSizeMmOut) {
  if (pkg.status != OfdReadResult::Ok || globalPageIndex < 0)
    return false;
  int rem = globalPageIndex;
  for (int d = 0; d < pkg.docs.size(); ++d) {
    const OfdDoc &doc = pkg.docs.at(d);
    if (rem < doc.pages.size()) {
      docIndexOut = d;
      localPageIndexOut = rem;
      const OfdPageContent &pg = doc.pages.at(rem);
      const OfdBox box = pg.hasArea ? pg.area.effectiveBox() : doc.defaultArea.effectiveBox();
      pageSizeMmOut = QSizeF(qMax(1.0, box.w), qMax(1.0, box.h));
      return true;
    }
    rem -= doc.pages.size();
  }
  return false;
}

bool renderOfdPageToPainter(const OfdPackageData &pkg, int docIndex, int pageIndex, QPainter &painter,
                            const QSizeF &pageSizePx, bool isPdfDevice) {
  if (docIndex < 0 || docIndex >= pkg.docs.size())
    return false;
  const OfdDoc &doc = pkg.docs.at(docIndex);
  if (pageIndex < 0 || pageIndex >= doc.pages.size())
    return false;
  const OfdPageContent &page = doc.pages.at(pageIndex);
  const OfdBox box = page.hasArea ? page.area.effectiveBox() : doc.defaultArea.effectiveBox();
  const double pageW = qMax(1.0, box.w);
  const double pageH = qMax(1.0, box.h);

  RenderContext ctx{pkg, doc, isPdfDevice, {}, {}, {}, {}};

  painter.save();
  painter.setRenderHint(QPainter::Antialiasing, true);
  painter.setRenderHint(QPainter::TextAntialiasing, true);
  painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
  painter.scale(pageSizePx.width() / (pageW * kUnitsPerMm), pageSizePx.height() / (pageH * kUnitsPerMm));
  if (!qFuzzyIsNull(box.x) || !qFuzzyIsNull(box.y))
    painter.translate(-box.x * kUnitsPerMm, -box.y * kUnitsPerMm);

  auto drawTemplates = [&](OfdZOrder order) {
    for (const OfdTemplateRef &ref : page.templates) {
      if (ref.zOrder != order || !doc.templatePages.contains(ref.templateId))
        continue;
      const OfdPageContent &tpl = doc.templatePages.value(ref.templateId);
      for (const OfdLayer &layer : tpl.layers)
        renderObjects(ctx, layer.objects, layer.drawParamId, painter, 0);
    }
  };
  auto drawLayers = [&](const QList<OfdLayer> &layers, OfdZOrder order) {
    for (const OfdLayer &layer : layers) {
      if (layer.zOrder == order)
        renderObjects(ctx, layer.objects, layer.drawParamId, painter, 0);
    }
  };

  drawTemplates(OfdZOrder::Background);
  drawLayers(page.layers, OfdZOrder::Background);
  drawTemplates(OfdZOrder::Body);
  drawLayers(page.layers, OfdZOrder::Body);
  drawTemplates(OfdZOrder::Foreground);
  drawLayers(page.layers, OfdZOrder::Foreground);
  for (const OfdLayer &annot : page.annotLayers)
    renderObjects(ctx, annot.objects, annot.drawParamId, painter, 0);

  renderStampAnnotations(doc, page, painter, isPdfDevice);

  painter.restore();
  return true;
}

} // namespace ofd
} // namespace document
} // namespace FFChan
