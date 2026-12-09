// Shared helpers for the multi-input compose pipelines: image -> PDF
// (DocumentImageToPdf.cpp) and the matrix handout exporter
// (DocumentMatrixHandout.cpp).
//
// Both pipelines decode images / render document pages, place them on standard
// paper and write one PDF through QPdfWriter, so option parsing, page geometry,
// image preparation and the PDF page source live here.
#pragma once

#include <QImage>
#include <QList>
#include <QPageSize>
#include <QRectF>
#include <QSizeF>
#include <QString>
#include <QStringList>
#include <QVariantMap>

#include <memory>

class QPainter;
class QPdfDocument;
class QPdfWriter;
class QTemporaryDir;

namespace FFChan {
namespace document {

// Decoding a 160 MP bitmap costs ~640 MB as ARGB32, so refuse before allocating.
constexpr qint64 kComposeMaxSourcePixels = 160LL * 1000 * 1000;
// Placed (already scaled) bitmaps are capped so one page/sheet cannot blow up.
constexpr qint64 kComposeMaxPlacedPixels = 24LL * 1000 * 1000;
constexpr int kComposeMaxInputs = 2000;
constexpr int kComposeMaxCells = 5000;

// One payload for both pipelines. Unknown / out-of-range values are clamped in
// parseComposeOptions(), so QML can never make the writer produce a 0 mm page.
struct ComposeOptions {
  // "a3" / "a4" / "a5" / "a6" / "b4" / "b5" / "letter" / "legal" / "tabloid" /
  // "custom" / "image" (page follows every image; image -> PDF only).
  QString paperId = QStringLiteral("a4");
  double customWidthMm = 210.0;
  double customHeightMm = 297.0;
  // "auto" (page follows the content) | "portrait" | "landscape".
  QString orientation = QStringLiteral("auto");
  double marginMm = 10.0;
  // "contain" (fit, letterbox) | "cover" (fill + crop) | "stretch" | "actual".
  QString fit = QStringLiteral("contain");
  bool upscale = true;
  // One scale factor for every image (relative sizes preserved) instead of
  // fitting each image on its own.
  bool uniformScale = false;
  int rotation = 0;
  bool autoRotate = false;
  bool trimWhite = false;
  int trimThreshold = 245;
  // Natural size of an image pixel (px -> physical) and the render DPI of
  // document pages.
  double dpi = 300.0;
  // Upper bound for the resolution actually placed on paper (0 = unlimited).
  double maxDpi = 300.0;
  bool pageNumbers = false;
  QString headerText;
  // Matrix handout only.
  int cols = 2;
  int rows = 2;
  QString order = QStringLiteral("row"); // "row" | "column"
  double gapMm = 4.0;
  bool cellBorder = false;
  QString labels = QStringLiteral("none"); // "none" | "index" | "name"
  // Per-input manual rotation (degrees, aligned with the input list).
  QList<int> rotations;
};

ComposeOptions parseComposeOptions(const QVariantMap &opts);
// Global rotation plus the per-input rotation of |index| (0 when unset).
int composeRotationForInput(const ComposeOptions &opts, int index);
// Orientation-corrected pixel size without decoding the bitmap (falls back to a
// full decode for formats whose header Qt cannot read).
QSize composeDeclaredImageSize(const QString &path);

double composeMmToPt(double mm);
// True for extensions decoded as a bitmap (everything else is treated as a
// document and converted to PDF pages first).
bool isComposeImageExt(const QString &ext);
QStringList composeImageExtensions();

QPageSize composePageSize(const ComposeOptions &opts, QString &errorOut);
QSizeF composePagePt(const QPageSize &size, bool landscape);

// Decodes the first frame with EXIF orientation applied; formats Qt cannot read
// (AVIF / HEIC / EXR / QOI / JP2 ...) fall back to FFmpeg.
bool decodeComposeImage(const QString &path, QImage &out, QString &errorOut);
// True when |outputPath| resolves to one of |inputPaths|. Both compose pipelines
// refuse such an output: publishing it would overwrite a source file.
bool composeOutputCollidesWithInput(const QStringList &inputPaths, const QString &outputPath);
// Transparent pixels become paper white (PDF viewers render nothing there).
QImage composeFlattenOnWhite(const QImage &img);
QImage composeRotate(const QImage &img, int degrees);
// Bounding box of everything that is not near-white (plus a 2 px safety pad).
QRect composeTrimRect(const QImage &img, int threshold);
QImage composeDownscale(const QImage &img, const QSize &maxPx);
bool composeRotateFitsBetter(const QSizeF &naturalPt, const QSizeF &boxPt);
QRectF composeFitRect(const QRectF &box, const QSizeF &naturalPt, const QString &fit, bool upscale);
// Pixel size a placed rect needs at |dpi|, clamped to the placed-pixel budget.
QSize composePlacedPixels(const QSizeF &placedPt, double dpi);
// Draws |text| centred inside a reserved header / footer / caption band.
void composeDrawBandText(QPainter *painter, const QRectF &band, const QString &text, double pointSize,
                         const QColor &color);

// Writes one PDF; the page size may change between pages (image -> PDF with
// "auto" orientation), so the layout is always set before a page is created.
class ComposePdfWriter {
public:
  ComposePdfWriter();
  ~ComposePdfWriter();
  ComposePdfWriter(const ComposePdfWriter &) = delete;
  ComposePdfWriter &operator=(const ComposePdfWriter &) = delete;

  void setPath(const QString &path) { m_path = path; }
  void setTitle(const QString &title) { m_title = title; }
  bool startPage(const QPageSize &size, bool landscape, QString &errorOut);
  QPainter *painter() const { return m_painter.get(); }
  bool finish(QString &errorOut);

private:
  std::unique_ptr<QPdfWriter> m_writer;
  std::unique_ptr<QPainter> m_painter;
  QString m_path;
  QString m_title;
};

// Page source for document inputs: Qt PDF when built in, pdftoppm otherwise.
class ComposePdfSource {
public:
  ComposePdfSource();
  ~ComposePdfSource();
  ComposePdfSource(const ComposePdfSource &) = delete;
  ComposePdfSource &operator=(const ComposePdfSource &) = delete;

  bool open(const QString &pdfPath, const QString &pdftoppmPath, QString &errorOut);
  int pageCount() const { return m_pageCount; }
  QSizeF pagePointSize(int page) const;
  QImage renderPage(int page, const QSize &pxSize, QString &errorOut);

private:
  bool ensurePpmPages(double dpi, QString &errorOut);

  QString m_path;
  QString m_ppmBin;
  int m_pageCount = 0;
  QSizeF m_ppmPagePt;
  QStringList m_ppmFiles;
  std::unique_ptr<QTemporaryDir> m_tmpDir;
#ifdef FFCHAN_HAS_QT_PDF
  std::unique_ptr<QPdfDocument> m_doc;
#endif
};

} // namespace document
} // namespace FFChan
