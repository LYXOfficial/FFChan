#pragma once

#include "services/document/ofd/OfdPackage.h"

class QXmlStreamReader;

namespace FFChan {
namespace document {
namespace ofd {
namespace detail {

bool parseBoolAttr(const QXmlStreamReader &xml, const char *name, bool defaultVal);
double parseDoubleAttr(const QXmlStreamReader &xml, const char *name, double defaultVal);
int parseIntAttr(const QXmlStreamReader &xml, const char *name, int defaultVal);
OfdColor parseColorElement(QXmlStreamReader &xml);
void parseObjectContainerChildren(QXmlStreamReader &xml, const QString &containerTag, QList<OfdObject> &out, int depth);

bool parseResourceXml(const QMap<QString, QByteArray> &entries, const QString &resPath, OfdDoc &doc);
void parseAnnotationsForDoc(const QMap<QString, QByteArray> &entries, const QString &annotsPath, OfdDoc &doc);
void parseSignaturesForDoc(const QMap<QString, QByteArray> &entries, const QString &signsPath, OfdDoc &doc);

} // namespace detail
} // namespace ofd
} // namespace document
} // namespace FFChan
