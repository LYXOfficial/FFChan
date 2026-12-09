// Page rasterization for the scanned-PDF image exporters.
//
// Split out of DocumentPdfExport.cpp so that translation unit keeps only the
// HTML/DOCX/ODT/RTF writers and the dispatch (both sides well under the
// file-length budget). A scanned PDF has no text layer; these helpers render
// every page to an encoded JPEG/PNG and hand it to the container writers.
#pragma once

#include <QByteArray>
#include <QSize>
#include <QSizeF>
#include <QString>

#include <functional>

namespace FFChan {
namespace document {

struct PdfImageEmbedOptions;

struct RenderedPdfPage {
  int pageNumber = 1;
  QSizeF ptSize;
  QSize pxSize;
  QByteArray imageBytes;
  bool isJpeg = true;
};

// Fit a page image (px) into the printable page area (pt), preserving aspect.
QSizeF fitImageOnPagePt(const QSizeF &pagePt, const QSize &imgPx, double marginXPt, double marginYPt);

// Render every PDF page and feed each encoded page to `onPage`. QtPdf is used
// when built in, pdftoppm otherwise; the byte budget, per-page pixel clamp,
// cancellation and DPI bookkeeping live here so every writer behaves alike.
bool forEachRenderedPdfPage(const QString &pdfPath, PdfImageEmbedOptions &options, qint64 maxMediaBytes,
                            const std::function<bool(const RenderedPdfPage &, QString &)> &onPage, QString &errorOut);

} // namespace document
} // namespace FFChan
