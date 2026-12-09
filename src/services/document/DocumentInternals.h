// Internal declarations shared by the DocumentService translation units.
//
// The public API lives in services/DocumentService.h; this header only exposes
// the stateless helpers and native backends that were split out of the single
// 5.8k-line implementation. Every declaration is defined exactly once; only
// the linkage changed (anonymous namespace -> FFChan::document).
#pragma once

#include <QByteArray>
#include <QJsonValue>
#include <QList>
#include <QMap>
#include <QPair>
#include <QString>
#include <QStringList>

#include <functional>

class QImage;
class QTextDocument;
class QXmlStreamReader;

namespace YAML {
class Node;
}

namespace FFChan {

class DocumentService;

namespace document {

// Input/export budgets shared by the native backends.
// Raised from 64 MiB to 128 MiB: the native readers extract the whole main part
// (word/document.xml, content.xml) before parsing it. The zip "total
// uncompressed" budget below still bounds the worst case.
constexpr qint64 kMaxTextInputBytes = 128LL * 1024 * 1024;
constexpr qint64 kMaxXlsxCollectedRows = 200000;
constexpr int kMaxXlsxColumns = 16384;           // XFD is the last usable xlsx column
constexpr qint64 kMaxXlsxDeclaredRows = 1048576; // xlsx row limit
constexpr qint64 kMaxStitchPixels = 200LL * 1000 * 1000;

enum class OfdReadResult { Ok, NotOfd, Encrypted, GlyphOnly, NoText, Corrupt };

// Kindle containers need a distinct "encrypted" answer: unlike a corrupt file,
// the user can act on it (supply a DRM-free copy) instead of re-downloading.
enum class MobiReadResult { Ok, Encrypted, TooLarge, Unsupported, Corrupt };

// Distinguishes a real text layer from an image-only (scanned) PDF before the
// expensive Office/LibreOffice engines are launched.
enum class PdfTextLayerState { HasText, NoText, Encrypted, Unknown };

QString xmlEscapeText(const QString &text);
QString localAttribute(const QXmlStreamReader &xml, const char *localName);
QString stripRtfToPlainText(const QString &rtf);
QString stripMarkdownToPlainText(const QString &md);
QString stripLatexToPlainText(const QString &tex);
QString stripMarkupToPlainText(const QString &text, const QString &ext);
bool renderTextDocToPdf(const QTextDocument &doc, const QString &outputPath);
QList<QStringList> parseDelimited(const QString &text, QChar delim);
QString serializeDelimited(const QList<QStringList> &rows, QChar delim);
QString rowsToHtmlTableFragment(const QList<QStringList> &rows);
QString rowsToHtmlTable(const QList<QStringList> &rows);
QString rowsToMarkdownTable(const QList<QStringList> &rows);
QJsonValue yamlToJson(const YAML::Node &node);
YAML::Node jsonToYaml(const QJsonValue &val);
QString mimeForImagePath(const QString &path);
// Uncompressed size of the parts that dominate a conversion (Word body and
// notes, PPT slides, Excel worksheets, ODF content.xml). Read from the zip
// directory only, so it is cheap even for a huge archive; 0 for non-zip input.
qint64 documentBodyBytes(const QString &filePath);
bool isWordOoxml(const QString &ext);
bool isPptOoxml(const QString &ext);
bool isExcelOoxml(const QString &ext);
bool isOdfWord(const QString &ext);
bool isOdfPpt(const QString &ext);
bool isOdfExcel(const QString &ext);
bool isLegacyOffice(const QString &ext);
bool isMobiExt(const QString &ext);
bool isSpreadsheetExt(const QString &ext);
int wordComFormatId(const QString &outExt);
int excelComFormatId(const QString &outExt);
int pptComFormatId(const QString &outExt);
bool extractDocxToHtmlAndText(const QString &docxPath, QString &htmlOut, QString &plainOut, bool includeImages = true);
bool extractPptxToHtmlAndText(const QString &pptxPath, QString &htmlOut, QString &plainOut);
bool extractXlsxSheets(const QString &xlsxPath, QList<QPair<QString, QList<QStringList>>> &sheetsOut);
bool extractXlsxToRows(const QString &xlsxPath, QList<QStringList> &rowsOut);
bool extractOdfToHtmlAndText(const QString &odfPath, QString &htmlOut, QString &plainOut);
bool extractEpubToHtmlAndText(const QString &epubPath, QString &htmlOut, QString &plainOut, bool includeImages = true);
// .mobi / .azw / .azw3 (PalmDB + MOBI/KF8). DRM-encrypted input is rejected via
// MobiReadResult::Encrypted; errorOut receives an actionable message when set.
MobiReadResult extractMobiToHtmlAndText(const QString &mobiPath, QString &htmlOut, QString &plainOut,
                                        bool includeImages = true, QString *errorOut = nullptr);
// Localized "DRM-protected, cannot read" message shared by the extractor and the
// conversion entry point (which refuses before any engine sees the file).
QString mobiDrmBlockedMessage();
// Header-only DRM check (PDB record 0), cheap enough to run before the engine chain.
// Returns false when the file is not a PalmDB/MOBI container.
bool probeMobiEncryption(const QString &mobiPath, bool &encryptedOut);
bool extractLegacyOfficeText(const QString &filePath, const QString &ext, QString &htmlOut, QString &plainOut);
bool extractXpsToHtmlAndText(const QString &filePath, QString &htmlOut, QString &plainOut);
OfdReadResult extractOfdToHtmlAndText(const QString &ofdPath, QString &htmlOut, QString &plainOut);
bool tryOfdToPdf(const QString &ofdPath, const QString &outPdfPath, QString &errorOut);
bool tryRenderOfdToImages(const QString &ofdPath, const QString &outPath, const QString &imgFormat, int dpi,
                          bool stitchLongImage, QString &errorOut, int stitchCols = 1, int stitchRows = 0,
                          const QString &pageIndexRegex = QString(), const QString &pageIndexReplace = QString(),
                          int stitchMargin = 0, int stitchGap = 16,
                          const QString &stitchPaper = QStringLiteral("auto"),
                          const QString &stitchOrientation = QStringLiteral("auto"));
bool renderOfdPreviewPage(const QString &ofdPath, int pageIndex, const QString &outPngPath, int &pageCountOut,
                          int &pageIndexOut, QString &pageTextOut, QString &allPlainOut);
bool writePdfToOfd(const QString &pdfPath, const QString &outOfdPath, QString &errorOut);
bool writeTextDocToOfd(const QTextDocument &doc, const QString &title, const QString &outOfdPath, QString &errorOut);
QString indexedPageStem(const QString &baseStem, int index, const QString &pattern, const QString &replacement);
QString formatIndexedPageOutputPath(const QString &outPath, const QString &imgFormat, int pageIndex,
                                    const QString &pattern, const QString &replacement);
bool saveImageWithFormat(const QImage &img, const QString &outPath, const QString &fmt);
QImage stitchPagesGrid(const QList<QImage> &pages, int cols, int outerMargin = 0, int innerGap = 16);

struct ImageStitchOptions {
  int cols = 1;
  int rows = 0;
  int margin = 0;
  int gap = 16;
  int dpi = 150;
  QString paperId = QStringLiteral("auto");
  QString orientation = QStringLiteral("auto");
};

bool fitPageOnPaper(const QImage &page, int dpi, const QString &paperId, const QString &orientation, int margin,
                    QImage &outImg, QString &errorOut);
bool exportStitchedImages(const QList<QImage> &pages, const QString &outPath, const QString &imgFormat,
                          const ImageStitchOptions &opts, const QString &pageIndexRegex,
                          const QString &pageIndexReplace, QString &errorOut);
bool writeMinimalDocx(const QString &outPath, const QString &plainText);
bool writeTableDocx(const QString &outPath, const QList<QStringList> &rows);
bool writeTableRtfDoc(const QString &outPath, const QList<QStringList> &rows);
bool writeMinimalXlsx(const QString &outPath, const QList<QStringList> &rows);
bool tryXpsToPdf(const QString &inPath, const QString &outPdfPath, QString &errorOut);
bool writePdfToXps(const QString &pdfPath, const QString &outXpsPath, QString &errorOut);
struct PdfImageEmbedOptions {
  int requestedDpi = 150;
  QString pdftoppmPath;
  QString displayOutputPath;
  std::function<bool()> shouldAbort;
  bool dpiClamped = false;
  int appliedDpi = 150;
  bool pageDownsampled = false;
  int minEffectiveDpi = 0;
};

PdfTextLayerState probePdfTextLayer(const QString &filePath);
bool isPdfImageEmbedTarget(const QString &ext);
bool exportScannedPdfWithImages(const QString &pdfPath, const QString &outPath, const QString &outExt,
                                PdfImageEmbedOptions &options, QString &errorOut);

QString resolvedFFmpegPath();
QString xmlColumnToIndexHelper(const QString &cellRef);
int colLettersToZeroBased(const QString &letters);
QString colZeroBasedToLetters(int idx);
QString sanitizeHtmlFragment(const QString &html);
bool writeMinimalRtfDoc(const QString &outPath, const QString &plainText);

// Staged-output helpers (staging path, magic sniffing, validation, publish).
QString stagingPathForOutput(const QString &finalPath);
QByteArray readFilePrefix(const QString &path, qint64 maxBytes);
QByteArray readFileSuffix(const QString &path, qint64 maxBytes);
bool looksLikeZipArchive(const QByteArray &head, const QByteArray &tail);
bool looksLikePdfDocument(const QByteArray &head, const QByteArray &tail);
bool looksLikeRtfDocument(const QByteArray &head);
bool validateInputDocument(const QString &inputPath, const QString &inExt, QString &errorOut);
bool validateConvertedOutput(const QString &path, const QString &outExt, QString &errorOut);
bool publishStagedOutput(const QString &stagingPath, const QString &finalPath, const QString &outExt,
                         QString &errorOut);
// Replaces the internal staging path with the final target in user-facing text
// (messages and queue logs), so `.ffchan-<pid>-N` names never escape.
QString redactStagingPath(const QString &text, const QString &stagingPath, const QString &finalPath);

// Thread-local cooperative abort & deadline guard for native CPU conversion loops (P2-6).
class ScopedConversionAbort {
public:
  explicit ScopedConversionAbort(std::function<bool()> pred);
  ~ScopedConversionAbort();
  ScopedConversionAbort(const ScopedConversionAbort &) = delete;
  ScopedConversionAbort &operator=(const ScopedConversionAbort &) = delete;

private:
  std::function<bool()> m_prev;
};
bool isConversionAborted();

// Runtime handed to DocumentService::convertEnginePhase(). The phase lives in DocumentConvertEngines.cpp so the
// dispatcher stays inside the file-length budget; the lambdas capture locals
// of convertDocument(), so the phase must run before it returns.
struct ConvertEnginePhase {
  QString inputPath;
  QString outputPath;
  QString inExt;
  QString outExt;
  QString enginePriority;
  QString workPath;
  bool pureDataPair = false;
  const QStringList *pandocFriendly = nullptr;
  std::function<bool()> publish;
  std::function<bool()> runNative;
  std::function<bool()> runAllOffice;
  std::function<bool()> runLinuxWps;
  std::function<bool()> runWineOffice;
  std::function<bool(bool)> runPandoc;
  std::function<bool(bool)> runLibre;
};

} // namespace document
} // namespace FFChan
