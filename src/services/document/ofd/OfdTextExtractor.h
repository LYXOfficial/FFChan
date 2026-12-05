#pragma once

#include "services/document/ofd/OfdModel.h"

namespace FFChan {
namespace document {
namespace ofd {

// Shared helper resolving whether TextCode X/Y are boundary-relative (standard GB/T 33190)
// or page-absolute (seen in some generators), returning the mapped page point in mm.
QPointF resolveOfdTextCodeOrigin(const OfdObject &obj, const OfdTextCode &code, const QTransform &parentTransform);

// Extracts per-page plain text and overall plain/HTML output from a parsed OFD package.
OfdReadResult extractTextFromPackage(const OfdPackageData &pkg, QStringList &pageTextsOut, QString &htmlOut,
                                     QString &plainOut);

} // namespace ofd
} // namespace document
} // namespace FFChan
