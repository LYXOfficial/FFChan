#pragma once

#include "services/document/ofd/OfdModel.h"

namespace FFChan {
namespace document {
namespace ofd {

// Parses an OFD package (GB/T 33190-2016) from a local file path or already-extracted ZIP entries.
OfdPackageData loadOfdPackage(const QString &ofdPath);
OfdPackageData loadOfdPackageFromEntries(QMap<QString, QByteArray> entries);

// Shared ZIP entry resolution helpers used by the package reader and renderer.
QString findOfdEntry(const QMap<QString, QByteArray> &entries, const QString &name);
QString resolveOfdPart(const QString &baseFile, const QString &loc);
QString resolveOfdFromDir(const QString &baseDir, const QString &loc);

} // namespace ofd
} // namespace document
} // namespace FFChan
