#pragma once

#include <QObject>
#include <QProcess>
#include <QMutex>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <atomic>
#include <memory>

class QThreadPool;
class QTemporaryDir;
class QTimer;

namespace FFChan {

namespace document {
struct ConvertEnginePhase;
}

class DocumentService : public QObject {
  Q_OBJECT
  Q_PROPERTY(QString libreOfficePath READ libreOfficePath NOTIFY enginesChanged)
  Q_PROPERTY(QString pandocPath READ pandocPath NOTIFY enginesChanged)
  Q_PROPERTY(bool hasLibreOffice READ hasLibreOffice NOTIFY enginesChanged)
  Q_PROPERTY(bool hasPandoc READ hasPandoc NOTIFY enginesChanged)
  Q_PROPERTY(bool hasPdfRender READ hasPdfRender NOTIFY enginesChanged)
  Q_PROPERTY(bool hasOfficeCom READ hasOfficeCom NOTIFY enginesChanged)
  Q_PROPERTY(QString officeComName READ officeComName NOTIFY enginesChanged)
  Q_PROPERTY(bool hasWineOffice READ hasWineOffice NOTIFY enginesChanged)
  // Installed inside a Wine prefix vs. actually automatable: a broken Office
  // repair leaves the ProgID keys but drops their CLSID, which yields a silent
  // CreateObject 424 for every conversion.
  Q_PROPERTY(bool wineOfficeInstalled READ wineOfficeInstalled NOTIFY enginesChanged)
  Q_PROPERTY(bool wineOfficeComRegistered READ wineOfficeComRegistered NOTIFY enginesChanged)
  Q_PROPERTY(QString wineOfficeName READ wineOfficeName NOTIFY enginesChanged)
  Q_PROPERTY(QString winePrefix READ winePrefix NOTIFY enginesChanged)
  Q_PROPERTY(bool hasLinuxWps READ hasLinuxWps NOTIFY enginesChanged)
  Q_PROPERTY(bool hasLinuxWpsBinary READ hasLinuxWpsBinary NOTIFY enginesChanged)
  Q_PROPERTY(QString linuxWpsPath READ linuxWpsPath NOTIFY enginesChanged)
  Q_PROPERTY(bool hasAnyOfficeEngine READ hasAnyOfficeEngine NOTIFY enginesChanged)
  // True when some engine can read/write the WPS private formats (.wps/.wpt,
  // .et/.ett, .dps/.dpt): Linux WPS, a registered Wine WPS, or a WPS COM entry.
  Q_PROPERTY(bool hasWpsEngine READ hasWpsEngine NOTIFY enginesChanged)
  Q_PROPERTY(bool previewLoading READ previewLoading NOTIFY previewLoadingChanged)
  Q_PROPERTY(bool installing READ installing NOTIFY installingChanged)
  Q_PROPERTY(QString installLog READ installLog NOTIFY installLogChanged)
  Q_PROPERTY(QString enginePriority READ enginePriority WRITE setEnginePriority NOTIFY enginePriorityChanged)
  // 0 = auto (size-scaled); otherwise a fixed per-engine timeout in seconds.
  Q_PROPERTY(
      int conversionTimeoutSec READ conversionTimeoutSec WRITE setConversionTimeoutSec NOTIFY conversionTimeoutChanged)

public:
  explicit DocumentService(QObject *parent = nullptr);
  ~DocumentService() override;

  QString libreOfficePath() const {
    QMutexLocker locker(&m_engineMutex);
    return m_libreOfficePath;
  }
  QString pandocPath() const {
    QMutexLocker locker(&m_engineMutex);
    return m_pandocPath;
  }
  bool hasLibreOffice() const {
    QMutexLocker locker(&m_engineMutex);
    return !m_libreOfficePath.isEmpty();
  }
  bool hasPandoc() const {
    QMutexLocker locker(&m_engineMutex);
    return !m_pandocPath.isEmpty();
  }
  bool hasPdfRender() const;
  bool hasOfficeCom() const {
    QMutexLocker locker(&m_engineMutex);
    return !m_officeComName.isEmpty();
  }
  QString officeComName() const {
    QMutexLocker locker(&m_engineMutex);
    return m_officeComName;
  }
  bool wineOfficeInstalled() const {
    QMutexLocker locker(&m_engineMutex);
    return !m_wineOfficeName.isEmpty() && !m_wineBin.isEmpty() && !m_winePrefix.isEmpty();
  }
  bool wineOfficeComRegistered() const {
    QMutexLocker locker(&m_engineMutex);
    return m_wineOfficeComOk;
  }
  bool hasWineOffice() const {
    QMutexLocker locker(&m_engineMutex);
    return !m_wineOfficeName.isEmpty() && !m_wineBin.isEmpty() && !m_winePrefix.isEmpty() && m_wineOfficeComOk;
  }
  QString wineOfficeName() const {
    QMutexLocker locker(&m_engineMutex);
    return m_wineOfficeName;
  }
  QString winePrefix() const {
    QMutexLocker locker(&m_engineMutex);
    return m_winePrefix;
  }
  bool hasLinuxWpsBinary() const {
    QMutexLocker locker(&m_engineMutex);
    return !m_linuxWpsPath.isEmpty();
  }
  bool hasLinuxWps() const {
    QMutexLocker locker(&m_engineMutex);
    return !m_linuxWpsPath.isEmpty() && m_hasLinuxWpsPyRpc;
  }
  QString linuxWpsPath() const {
    QMutexLocker locker(&m_engineMutex);
    return m_linuxWpsPath;
  }
  bool hasAnyOfficeEngine() const { return hasLibreOffice() || hasOfficeCom() || hasWineOffice() || hasLinuxWps(); }
  bool hasWpsEngine() const {
    QMutexLocker locker(&m_engineMutex);
    const bool linuxWps = !m_linuxWpsPath.isEmpty() && m_hasLinuxWpsPyRpc;
    const bool wineWps = m_wineOfficeComOk && m_wineOfficeName.contains(QStringLiteral("WPS"), Qt::CaseInsensitive);
    const bool comWps = m_officeComName.contains(QStringLiteral("WPS"), Qt::CaseInsensitive);
    return linuxWps || wineWps || comWps;
  }
  bool previewLoading() const { return m_previewLoading; }
  bool installing() const { return m_installProc != nullptr; }
  QString installLog() const {
    QMutexLocker locker(&m_engineMutex);
    return m_installLog;
  }
  QString enginePriority() const {
    QMutexLocker locker(&m_engineMutex);
    return m_enginePriority;
  }
  void setEnginePriority(const QString &priority);
  int conversionTimeoutSec() const { return m_conversionTimeoutSec.load(); }
  void setConversionTimeoutSec(int seconds);

  Q_INVOKABLE void detectEngines();
  Q_INVOKABLE void setManualEnginePath(const QString &engineId, const QString &path);
  Q_INVOKABLE QVariantMap inspectInstallOptions() const;
  Q_INVOKABLE void installEngine(const QString &engineId, bool useChinaMirror = false);
  Q_INVOKABLE void installBinaryEngine(const QString &engineId, bool useChinaMirror = false);
  Q_INVOKABLE void installBinaryEngineFrom(const QString &engineId, const QString &source);
  Q_INVOKABLE void cancelInstall();
  Q_INVOKABLE void clearInstallLog();
  Q_INVOKABLE void copyToClipboard(const QString &text) const;
  Q_INVOKABLE void openUrl(const QString &url) const;

  Q_INVOKABLE QStringList allTargetFormats() const;
  Q_INVOKABLE QStringList supportedInputExtensions() const;
  Q_INVOKABLE QStringList compatibleTargets(const QString &inputPathOrExt) const;
  Q_INVOKABLE QString missingEngineFor(const QString &inputPathOrExt, const QString &targetExt) const;
  Q_INVOKABLE bool isImageTarget(const QString &targetExt) const;
  // "This may take a while" hint. Keyed on the *parsed* content, not the
  // archive: media entries (images/video) and WPS bloat never make a conversion
  // slow, only the slide/paragraph XML does. A 100 MB PPTX that is all pictures
  // must not be treated as huge.
  static constexpr qint64 kLargeBodyBytes = 16LL * 1024 * 1024; // zip formats: body
  // Legacy .doc/.ppt/.xls keep text and media in one OLE blob we cannot split
  // cheaply, and a 100 MB legacy PPT of pictures converts fast, so they only
  // count as large at an absurd size.
  static constexpr qint64 kLegacyLargeInputBytes = 128LL * 1024 * 1024;
  Q_INVOKABLE bool isLargeInput(const QString &filePath) const;
  // Only clearly huge bodies default to skipping the engine -> PDF preview.
  static constexpr qint64 kPreviewSkipBytes = 64LL * 1024 * 1024;
  Q_INVOKABLE bool isPreviewTooLarge(const QString &filePath) const;
  Q_INVOKABLE QString readTextPreview(const QString &filePath, int maxChars = 6000) const;
  Q_INVOKABLE QVariantMap previewDocument(const QString &filePath, int pageIndex = 0, int maxChars = 16000) const;
  // |force| skips the large-input guard: the user explicitly asked for the
  // slow Office → PDF render of a big document.
  Q_INVOKABLE void requestRichPreview(const QString &filePath, int pageIndex = 0, bool force = false);
  // P2-10: parse a preview page off the GUI thread; emits textPreviewReady.
  Q_INVOKABLE void requestTextPreview(const QString &filePath, int pageIndex = 0, int maxChars = 16000);
  Q_INVOKABLE QString suggestOutputPath(const QString &inputPath, const QString &targetExt) const;
  Q_INVOKABLE QVariantMap readPdfMetadata(const QString &filePath) const;
  Q_INVOKABLE QVariantMap convertDocument(const QString &inputPath, const QString &outputPath,
                                          const QVariantMap &opts = {}) const;

  // Multi-input compose pipelines (run on the queue worker thread exactly like
  // convertDocument()). Option keys are documented in
  // src/services/document/DocumentCompose.h.
  // One image per page: rotation, white-border trimming, margins, paper size and
  // fit mode come from |opts|.
  Q_INVOKABLE QVariantMap imagesToPdf(const QStringList &inputPaths, const QString &outputPath,
                                      const QVariantMap &opts = {}) const;
  // Matrix handout: every input (image, or document rendered page by page) is
  // placed into a fixed rows x cols grid on standard paper.
  Q_INVOKABLE QVariantMap exportMatrixHandout(const QStringList &inputPaths, const QString &outputPath,
                                             const QVariantMap &opts = {}) const;
  // Async WYSIWYG preview of one composed sheet for the left-pane previewer
  // (images -> PDF and matrix handout); emits composePreviewReady().
  Q_INVOKABLE void requestComposePreview(const QString &mode, const QStringList &inputPaths,
                                         const QVariantMap &opts = {}, int sheetIndex = 0,
                                         double zoomHint = 1.0, int viewportPx = 0);
  // Extensions decoded as bitmaps by the compose pipelines (everything else is
  // converted to PDF pages first).
  Q_INVOKABLE QStringList composeImageExtensions() const;

  // Cancelling a queued conversion cannot interrupt the worker thread, but it
  // must stop the CPU it is burning: the engine child process (LibreOffice,
  // Pandoc, Office COM, WPS) is killed from its wait loop within ~100 ms.
  // The queue sets this on cancel and clears it before the next dispatch.
  void requestConversionAbort() { m_abortConversion.store(true); }
  void resetConversionAbort() { m_abortConversion.store(false); }

signals:
  void enginesChanged();
  void enginePriorityChanged();
  void conversionTimeoutChanged();
  void previewLoadingChanged();
  void richPreviewReady(const QString &filePath, const QVariantMap &preview);
  // The Office → PDF round trip was skipped because the input is large; QML
  // shows the "preview anyway" affordance instead of the rendering pill.
  void richPreviewSkipped(const QString &filePath);
  void textPreviewReady(const QString &filePath, int pageIndex, const QVariantMap &preview);
  void composePreviewReady(const QString &mode, const QVariantMap &preview);
  void installingChanged();
  void installLogChanged();
  void installFinished(bool success, const QString &message);

private:
  void detectEnginesInternal(bool heavyProbe);
  QString pandocPathSnapshot() const;
  QString libreOfficePathSnapshot() const;
  void appendInstallLog(const QString &chunk);
  void flushInstallLog();

  // Polls in 100 ms slices and kills the child when the app is shutting down or
  // the current conversion was cancelled; false means "did not finish".
  bool waitForProcessCancellable(QProcess &proc, int timeoutMs) const;
  // Flat 60 s for ordinary documents, scaled with the real content size (a
  // 26 MB .docx can carry a 290 MB word/document.xml) so a legitimate
  // conversion is not cancelled mid-flight and cascaded into a slower engine.
  int engineTimeoutMs(const QString &inPath, int minimumMs = 0) const;
  // A timed-out / cancelled engine child must take its whole tree with it:
  // LibreOffice's oosplash forks soffice.bin and the WPS automation server is
  // double-forked, so a plain QProcess::kill() leaves a 100 %-CPU orphan behind
  // (the orphan then starves every later conversion). Every engine child is
  // stamped with a per-run token, which is what the sweep looks for.
  void killEngineTree(QProcess &proc) const;
  QProcessEnvironment engineEnvironment() const;
  QProcessEnvironment engineEnvironment(const QProcessEnvironment &base) const;
  bool tryNativeConvert(const QString &inPath, const QString &inExt, const QString &outPath, const QString &outExt,
                        QString &errorOut) const;
  bool tryRenderPdfToImages(const QString &pdfPath, const QString &outPath, const QString &imgFormat, int dpi,
                            bool stitchLongImage, QString &errorOut, int stitchCols = 1, int stitchRows = 0,
                            const QString &pageIndexRegex = QString(),
                            const QString &pageIndexReplace = QString(), int stitchMargin = 0,
                            int stitchGap = 16, const QString &stitchPaper = QStringLiteral("auto"),
                            const QString &stitchOrientation = QStringLiteral("auto")) const;
  bool tryPandocConvert(const QString &inPath, const QString &outPath, QString &errorOut) const;
  bool tryLibreOfficeConvert(const QString &inPath, const QString &inExt, const QString &outPath, const QString &outExt,
                             QString &errorOut) const;
  bool tryWindowsOfficeComConvert(const QString &inPath, const QString &inExt, const QString &outPath,
                                  const QString &outExt, QString &errorOut) const;
  bool tryWineOfficeConvert(const QString &inPath, const QString &inExt, const QString &outPath, const QString &outExt,
                            QString &errorOut) const;
  bool tryLinuxWpsConvert(const QString &inPath, const QString &inExt, const QString &outPath, const QString &outExt,
                          QString &errorOut) const;

  // Engine/final-format phase of convertDocument(): the OFD/XPS/markup bridges, the
  // engine-priority dispatch and the PDF/OFD/XPS fallbacks. Defined in
  // DocumentConvertEngines.cpp so the dispatcher stays inside the file-length budget.
  QVariantMap convertEnginePhase(const document::ConvertEnginePhase &phase, QVariantMap &res, QString &err,
                                 QStringList &traceLog) const;

  QString m_libreOfficePath;
  QString m_pandocPath;
  QString m_pdftoppmPath;
  QString m_officeComName;
  bool m_hasWordCom = false;
  bool m_hasExcelCom = false;
  bool m_hasPptCom = false;
  QString m_wineBin;
  QString m_winePrefix;
  QString m_wineOfficeName;
  bool m_wineOfficeComOk = false;
  bool m_hasWineWord = false;
  bool m_hasWineExcel = false;
  bool m_hasWinePpt = false;
  QString m_linuxWpsPath;
  QString m_linuxWpsPython;
  bool m_hasLinuxWpsPyRpc = false;
  bool m_previewLoading = false;
  std::atomic<bool> m_shuttingDown{false};
  std::atomic_bool m_abortConversion{false};
  std::atomic<int> m_conversionTimeoutSec{0}; // 0 = size-scaled auto
  // Unique per app run and stamped on every engine child's environment; written
  // once in the constructor, read by killEngineTree() from worker threads.
  QString m_engineToken;
  std::atomic<quint64> m_previewReqId{0};
  std::atomic<quint64> m_composeImagePreviewReqId{0};
  std::atomic<quint64> m_composeMatrixPreviewReqId{0};
  QStringList m_previewTempPdfs;
  QProcess *m_installProc = nullptr;
  bool m_cancelInstallRequested = false;
  QTimer *m_installLogTimer = nullptr;
  bool m_installLogDirty = false;
  QString m_installLog;
  QString m_enginePriority = QStringLiteral("auto");
  // Guards every engine-path member: convertDocument() runs on worker threads while
  // detectEngines() commits results on the GUI thread (review P1-2).
  mutable QMutex m_engineMutex;
  std::unique_ptr<QTemporaryDir> m_previewTempDir;
  QThreadPool *m_previewPool = nullptr;
};

} // namespace FFChan
