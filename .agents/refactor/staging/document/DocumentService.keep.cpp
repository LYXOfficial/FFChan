#include "services/DocumentService.h"
#include "app/Settings.h"
#include "core/AppPaths.h"
#include "core/ToolOutputCleanup.h"
#include "core/ZipMini.h"

#include <QBuffer>
#include <QClipboard>
#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPageLayout>
#include <QPageSize>
#include <QPointer>
#include <QStringConverter>
#include <QPainter>
#include <QPdfWriter>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QSysInfo>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QTextDocument>
#include <QTextStream>
#include <QThreadPool>
#include <QTimer>
#include <QUrl>
#include <QXmlStreamReader>
#include <QtMath>
#include <algorithm>
#include <atomic>
#include <utility>
#include <yaml-cpp/yaml.h>

#ifdef FFCHAN_HAS_QT_PDF
#include <QPdfDocument>
#include <QPdfSelection>
#endif

namespace FFChan {

namespace {

bool isExcelOoxml(const QString &ext);
bool isOdfExcel(const QString &ext);


// Quotes one argument for POSIX sh so paths containing quotes/backslashes cannot break out of
// `sh -c` scripts (docs review D19).

// XML 1.0 forbids most C0 control characters; strip them before escaping so a TXT/CSV payload
// can never produce an unreadable OOXML part (docs review D24).


// Whitelist-ish HTML sanitizer for untrusted EPUB/XHTML bodies that are written straight to a
// user-visible .html file: drop active content (scripts, event handlers, javascript: URLs,
// iframes/objects/embeds/meta refresh). Plain tags/styles are kept so formatting survives
// (docs review D13).

// Namespace/local-name aware attribute lookup. QXmlStreamAttributes::value("val") matches the
// *qualified* name only, so <w:val> would never be found (docs review R3-P1-02/DOCE3-18).


// Expands {n} / {n:0Nd} tokens in a page-index replacement template (same syntax as
// Sysfetch::formatIndexedStem) with the given 1-based page index.

// Builds the per-page stem from the user's indexed-naming rule. Returns an empty string when the
// rule is empty/invalid (or collapses to nothing), so the caller keeps the legacy "<base>_pNN"
// naming. Path separators are stripped so a replacement can never escape the target directory.




// Validates a staged engine output before it is allowed to replace the user's target file.
// This is the "exists() means success" fix: stale/empty/garbage/truncated outputs are rejected
// (docs review R3-P1-04, D16, DOCE3-01).

// Publishes a fully written/validated staging file over the final target. The previous target is
// only touched after the new content passed validation, so a failed conversion can never leave
// the user's existing file truncated or deleted (docs review D6/D16).














// ===== Pure C++ Native OOXML / ODF / PDF Parsers & Writers (Zero LibreOffice Required!) =====


















// Resolves xl/workbook.xml + xl/_rels/workbook.xml.rels into sheet names/paths in workbook
// order; falls back to the sheetN.xml naming convention when the workbook part is missing.



// Reads every worksheet in workbook order (docs review D11/DOC3-04): multi-sheet xlsx exports
// used to silently keep the first sheet only.













} // namespace
































} // namespace FFChan
