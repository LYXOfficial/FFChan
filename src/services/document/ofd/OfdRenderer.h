#pragma once

#include "services/document/ofd/OfdModel.h"

class QPainter;

namespace FFChan {
namespace document {
namespace ofd {

// Renders a single parsed OFD page onto an open QPainter in device pixels.
// `pageSizePx` specifies the target canvas dimensions in pixels.
bool renderOfdPageToPainter(const OfdPackageData &pkg, int docIndex, int pageIndex, QPainter &painter,
                            const QSizeF &pageSizePx, bool isPdfDevice = false);

// Renders a single OFD page (0-based global page index across DocBodies) to an opaque white-paper QImage.
QImage renderOfdPageToImage(const OfdPackageData &pkg, int globalPageIndex, int dpi, QString &errorOut);

// Resolves global 0-based page index -> (docIndex, pageIndexInDoc) and returns page size in mm.
bool locateOfdPage(const OfdPackageData &pkg, int globalPageIndex, int &docIndexOut, int &localPageIndexOut,
                   QSizeF &pageSizeMmOut);

// Exports all pages of an OFD file to a searchable vector+raster PDF using QPdfWriter.
bool exportOfdToPdf(const QString &ofdPath, const QString &outPdfPath, QString &errorOut);

// Exports all pages of an OFD file to PNG/JPG/WebP (single stitched long/grid image or per-page files).
bool exportOfdToImages(const QString &ofdPath, const QString &outPath, const QString &imgFormat, int dpi,
                       bool stitchLongImage, QString &errorOut, int stitchCols = 1, int stitchRows = 0,
                       const QString &pageIndexRegex = QString(), const QString &pageIndexReplace = QString(),
                       int stitchMargin = 0, int stitchGap = 16,
                       const QString &stitchPaper = QStringLiteral("auto"),
                       const QString &stitchOrientation = QStringLiteral("auto"));

} // namespace ofd
} // namespace document
} // namespace FFChan
