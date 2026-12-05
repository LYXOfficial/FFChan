#pragma once

#include <QColor>
#include <QImage>
#include <QList>
#include <QMap>
#include <QPainterPath>
#include <QPointF>
#include <QRectF>
#include <QString>
#include <QTransform>

#include "services/document/DocumentInternals.h"

namespace FFChan {
namespace document {
namespace ofd {

inline constexpr double kMmToPt = 72.0 / 25.4;
inline constexpr double kPtToMm = 25.4 / 72.0;

struct OfdBox {
  double x = 0.0;
  double y = 0.0;
  double w = 0.0;
  double h = 0.0;
  bool valid = false;

  QRectF toRectF() const { return QRectF(x, y, w, h); }
};

struct OfdPageArea {
  OfdBox physicalBox;
  OfdBox applicationBox;
  OfdBox contentBox;
  OfdBox bleedBox;

  OfdBox effectiveBox() const {
    if (physicalBox.valid && physicalBox.w > 0.0 && physicalBox.h > 0.0)
      return physicalBox;
    if (applicationBox.valid && applicationBox.w > 0.0 && applicationBox.h > 0.0)
      return applicationBox;
    if (contentBox.valid && contentBox.w > 0.0 && contentBox.h > 0.0)
      return contentBox;
    return OfdBox{0.0, 0.0, 210.0, 297.0, true};
  }
};

struct OfdShadingStop {
  double position = 0.0;
  QColor color;
};

struct OfdColor {
  bool valid = false;
  QColor color = Qt::black;
  int alpha = 255;
  int colorSpaceId = -1;
  int paletteIndex = -1;
  QString rawValue;

  enum class ShadingKind { None, Axial, Radial };
  ShadingKind shading = ShadingKind::None;
  QPointF startPoint;
  QPointF endPoint;
  double startRadius = 0.0;
  double endRadius = 0.0;
  QString mapType; // Direct, Repeat, Reflect
  QList<OfdShadingStop> stops;
};

struct OfdColorSpace {
  int id = -1;
  QString type = QStringLiteral("RGB"); // RGB, CMYK, Gray
  int bitsPerComponent = 8;
  QList<QColor> palette;
};

struct OfdDrawParam {
  int id = -1;
  int relativeId = -1;
  bool hasLineWidth = false;
  double lineWidth = 0.353; // ~1pt in mm
  QString join;             // Miter, Round, Bevel
  QString cap;              // Butt, Round, Square
  double dashOffset = 0.0;
  bool hasDashOffset = false;
  QList<double> dashPattern;
  double miterLimit = 4.234;
  bool hasMiterLimit = false;
  OfdColor fillColor;
  OfdColor strokeColor;
};

struct OfdFont {
  int id = -1;
  QString fontName;
  QString familyName;
  QString charset = QStringLiteral("unicode");
  bool italic = false;
  bool bold = false;
  bool serif = false;
  bool fixedWidth = false;
  QString fontFile; // resolved ZIP entry path
};

struct OfdMultiMedia {
  int id = -1;
  QString type = QStringLiteral("Image");
  QString format;
  QString mediaFile; // resolved ZIP entry path
};

struct OfdClip {
  bool hasCtm = false;
  QTransform ctm;
  QPainterPath path;
  bool valid = false;
};

struct OfdTextCode {
  double x = 0.0;
  double y = 0.0;
  bool hasX = false;
  bool hasY = false;
  QList<double> deltaX;
  QList<double> deltaY;
  QString text;
};

struct OfdCgTransform {
  int codePosition = 0;
  int codeCount = 0;
  int glyphCount = 0;
  QList<int> glyphs;
};

struct OfdObject;

struct OfdCompositeUnit {
  int id = -1;
  double width = 0.0;
  double height = 0.0;
  QList<OfdObject> objects;
};

struct OfdObject {
  enum class Kind { Text, Path, Image, Composite, PageBlock };
  Kind kind = Kind::PageBlock;
  int id = -1;
  OfdBox boundary;
  bool hasCtm = false;
  QTransform ctm;
  int alpha = 255;
  bool visible = true;
  int drawParamId = -1;
  QList<OfdClip> clips;

  // TextObject fields
  int fontId = -1;
  double fontSize = 3.5; // mm
  int weight = 400;
  bool italic = false;
  double hScale = 1.0;
  int readingDirection = 0;
  int charDirection = 0;
  bool textFill = true;
  bool textStroke = false;
  QList<OfdTextCode> textCodes;
  QList<OfdCgTransform> cgTransforms;

  // PathObject fields
  QString abbreviatedData;
  bool pathStroke = true;
  bool pathFill = false;
  QString fillRule = QStringLiteral("NonZero"); // NonZero or EvenOdd
  double lineWidth = -1.0;                      // <0 means inherit DrawParam / default
  QString cap;
  QString join;
  double miterLimit = -1.0;
  double dashOffset = 0.0;
  bool hasDashOffset = false;
  QList<double> dashPattern;

  // Shared colors (Text & Path)
  OfdColor fillColor;
  OfdColor strokeColor;

  // ImageObject / CompositeObject fields
  int resourceId = -1;
  int imageMaskId = -1;

  // PageBlock children
  QList<OfdObject> children;
};

enum class OfdZOrder { Background, Body, Foreground };

struct OfdLayer {
  int id = -1;
  OfdZOrder zOrder = OfdZOrder::Body;
  int drawParamId = -1;
  QList<OfdObject> objects;
};

struct OfdTemplateRef {
  int templateId = -1;
  OfdZOrder zOrder = OfdZOrder::Background;
};

struct OfdPageContent {
  int id = -1;
  QString partPath;
  OfdPageArea area;
  bool hasArea = false;
  QList<OfdTemplateRef> templates;
  QList<OfdLayer> layers;
  QList<OfdLayer> annotLayers;
};

struct OfdStampAnnot {
  int pageRef = -1;
  OfdBox boundary;
  OfdBox clip;
  QByteArray sealImageBytes; // PNG/JPG/BMP/GIF/SVG or nested OFD ZIP bytes
  bool isOfdSeal = false;
};

struct OfdDocInfo {
  QString docId;
  QString title;
  QString author;
  QString subject;
  QString creator;
  QString creatorVersion;
  QString creationDate;
  QString modDate;
};

struct OfdDoc {
  QString docRootPath;
  OfdDocInfo info;
  OfdPageArea defaultArea;
  int defaultColorSpaceId = -1;
  QMap<int, OfdColorSpace> colorSpaces;
  QMap<int, OfdDrawParam> drawParams;
  QMap<int, OfdFont> fonts;
  QMap<int, OfdMultiMedia> multiMedias;
  QMap<int, OfdCompositeUnit> compositeUnits;
  QMap<int, OfdPageContent> templatePages;
  QList<OfdPageContent> pages;
  QList<OfdStampAnnot> stamps;
};

struct OfdPackageData {
  OfdReadResult status = OfdReadResult::NotOfd;
  QString errorDetail;
  QMap<QString, QByteArray> entries;
  QList<OfdDoc> docs;

  int totalPages() const {
    int n = 0;
    for (const OfdDoc &d : docs)
      n += d.pages.size();
    return n;
  }
};

// Path, matrix, delta & DER seal parsing helpers (implemented in OfdPathUtil.cpp)
QList<double> parseOfdDoubleList(const QString &str);
OfdBox parseOfdBox(const QString &str);
bool parseOfdCtm(const QString &str, QTransform &out);
QList<double> parseOfdDeltaArray(const QString &str);
OfdColor resolveOfdColor(const OfdColor &raw, const QMap<int, OfdColorSpace> &colorSpaces, int defaultCsId);
QPainterPath parseOfdAbbreviatedData(const QString &data);
QList<uint> utf8ToCodePoints(const QString &text);
QByteArray extractSealMediaFromSignedValue(const QByteArray &bytes, bool &isOfdSealOut);

} // namespace ofd
} // namespace document
} // namespace FFChan
