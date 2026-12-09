#include "services/document/DocumentInternals.h"

#include "services/document/ofd/OfdPackage.h"
#include "services/document/ofd/OfdRenderer.h"
#include "services/document/ofd/OfdTextExtractor.h"
#include "services/document/ofd/OfdWriter.h"

#include <QtMath>

namespace FFChan {
namespace document {

OfdReadResult extractOfdToHtmlAndText(const QString &ofdPath, QString &htmlOut, QString &plainOut) {
  const ofd::OfdPackageData pkg = ofd::loadOfdPackage(ofdPath);
  if (pkg.status != OfdReadResult::Ok)
    return pkg.status;
  QStringList pageTexts;
  return ofd::extractTextFromPackage(pkg, pageTexts, htmlOut, plainOut);
}

bool tryOfdToPdf(const QString &ofdPath, const QString &outPdfPath, QString &errorOut) {
  return ofd::exportOfdToPdf(ofdPath, outPdfPath, errorOut);
}

bool tryRenderOfdToImages(const QString &ofdPath, const QString &outPath, const QString &imgFormat, int dpi,
                          bool stitchLongImage, QString &errorOut, int stitchCols, int stitchRows,
                          const QString &pageIndexRegex, const QString &pageIndexReplace, int stitchMargin,
                          int stitchGap, const QString &stitchPaper, const QString &stitchOrientation) {
  return ofd::exportOfdToImages(ofdPath, outPath, imgFormat, dpi, stitchLongImage, errorOut, stitchCols, stitchRows,
                                pageIndexRegex, pageIndexReplace, stitchMargin, stitchGap, stitchPaper,
                                stitchOrientation);
}

bool renderOfdPreviewPage(const QString &ofdPath, int pageIndex, const QString &outPngPath, int &pageCountOut,
                          int &pageIndexOut, QString &pageTextOut, QString &allPlainOut) {
  pageCountOut = 0;
  pageIndexOut = 0;
  pageTextOut.clear();
  allPlainOut.clear();

  const ofd::OfdPackageData pkg = ofd::loadOfdPackage(ofdPath);
  if (pkg.status != OfdReadResult::Ok)
    return false;
  const int count = pkg.totalPages();
  if (count <= 0)
    return false;

  const int idx = qBound(0, pageIndex, count - 1);
  int docIdx = 0;
  int localIdx = 0;
  QSizeF pageMm;
  if (!ofd::locateOfdPage(pkg, idx, docIdx, localIdx, pageMm))
    return false;

  QStringList pageTexts;
  QString html;
  QString plain;
  (void)ofd::extractTextFromPackage(pkg, pageTexts, html, plain);

  const double maxMm = qMax(1.0, qMax(pageMm.width(), pageMm.height()));
  const int dpi = qBound(96, qRound((1800.0 * 25.4) / maxMm), 240);
  QString err;
  const QImage img = ofd::renderOfdPageToImage(pkg, idx, dpi, err);
  if (img.isNull() || !img.save(outPngPath, "PNG"))
    return false;

  pageCountOut = count;
  pageIndexOut = idx;
  if (idx < pageTexts.size())
    pageTextOut = pageTexts.at(idx).trimmed();
  allPlainOut = plain.trimmed();
  return true;
}

bool writePdfToOfd(const QString &pdfPath, const QString &outOfdPath, QString &errorOut) {
  return ofd::writePdfToOfd(pdfPath, outOfdPath, errorOut);
}

bool writeTextDocToOfd(const QTextDocument &doc, const QString &title, const QString &outOfdPath, QString &errorOut) {
  return ofd::writeTextDocToOfd(doc, title, outOfdPath, errorOut);
}

} // namespace document
} // namespace FFChan
