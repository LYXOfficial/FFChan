#pragma once

#include "services/document/ofd/OfdModel.h"

#include <QPair>
#include <QSizeF>

class QTextDocument;

namespace FFChan {
namespace document {
namespace ofd {

// Writes rendered page images (size in mm + QImage) into a GB/T 33190-2016 OFD archive.
bool writeImagesToOfd(const QList<QPair<QSizeF, QImage>> &pages, const OfdDocInfo &info, const QString &outOfdPath,
                      QString &errorOut);

// Renders a PDF file into a fixed-layout OFD archive (via Qt6::Pdf or pdftoppm).
bool writePdfToOfd(const QString &pdfPath, const QString &outOfdPath, QString &errorOut);

// Lays out a QTextDocument onto A4 pages as native vector Unicode TextObjects in an OFD archive.
bool writeTextDocToOfd(const QTextDocument &doc, const QString &title, const QString &outOfdPath, QString &errorOut);

} // namespace ofd
} // namespace document
} // namespace FFChan
