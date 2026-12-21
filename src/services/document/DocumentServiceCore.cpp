#include "services/DocumentService.h"
#include "services/document/DocumentPdfMetadata.h"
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
#include <QStandardPaths>
#include <QSysInfo>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QTextDocument>
#include <QTextStream>
#include <QThreadPool>
#include <QUuid>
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
#include "services/document/DocumentInternals.h"

namespace FFChan {

using namespace document;

DocumentService::DocumentService(QObject *parent) : QObject(parent) {
  // Stamped on every engine child's environment so a timeout/cancel can reap
  // the whole process tree (see killEngineTree()).
  m_engineToken = QStringLiteral("ffchan-eng-%1-%2")
                      .arg(QCoreApplication::applicationPid())
                      .arg(QUuid::createUuid().toString(QUuid::Id128));
  const QString savedPrio = getSetting("doc/engine-priority");
  if (!savedPrio.isEmpty())
    m_enginePriority = savedPrio;
  m_conversionTimeoutSec.store(qBound(0, getSetting("doc/conversion-timeout").toInt(), 3600));
  // Session-scoped preview scratch dir: every PDF preview page bitmap and cached office PDF is
  // released when the service goes away (docs review D14).
  m_previewTempDir = std::make_unique<QTemporaryDir>(QDir::tempPath() + QStringLiteral("/ffchan_docprev_XXXXXX"));
  m_previewPool = new QThreadPool(this);
  m_previewPool->setMaxThreadCount(1);
  m_previewPool->setObjectName(QStringLiteral("ffchan-doc-preview"));
  m_installLogTimer = new QTimer(this);
  m_installLogTimer->setSingleShot(true);
  m_installLogTimer->setInterval(100);
  connect(m_installLogTimer, &QTimer::timeout, this, [this]() {
    if (!m_installLogDirty)
      return;
    m_installLogDirty = false;
    emit installLogChanged();
  });
  // Keep startup light: only LibreOffice/Pandoc are probed synchronously; the expensive Wine
  // prefix / pywpsrpc scans run on the next event-loop turn (docs review D18).
  detectEnginesInternal(false);
  QTimer::singleShot(0, this, [this]() {
    if (!m_shuttingDown.load())
      detectEnginesInternal(true);
  });
}
void DocumentService::setEnginePriority(const QString &priority) {
  const QString p = priority.isEmpty() ? QStringLiteral("auto") : priority;
  if (p == m_enginePriority)
    return;
  m_enginePriority = p;
  setSetting("doc/engine-priority", m_enginePriority);
  emit enginePriorityChanged();
}
void DocumentService::setConversionTimeoutSec(int seconds) {
  const int clamped = qBound(0, seconds, 3600);
  if (clamped == m_conversionTimeoutSec.load())
    return;
  m_conversionTimeoutSec.store(clamped);
  setSetting("doc/conversion-timeout", QString::number(clamped));
  emit conversionTimeoutChanged();
}

void DocumentService::setManualEnginePath(const QString &engineId, const QString &path) {
  const QString trimmed = path.trimmed();
  if (engineId == QLatin1String("libreoffice")) {
    setSetting("doc/libreoffice-path", trimmed);
  } else if (engineId == QLatin1String("pandoc")) {
    setSetting("doc/pandoc-path", trimmed);
  } else if (engineId == QLatin1String("wine-prefix")) {
    setSetting("doc/wine-prefix", trimmed);
  } else if (engineId == QLatin1String("wine-bin")) {
    setSetting("doc/wine-bin", trimmed);
  } else if (engineId == QLatin1String("linux-wps")) {
    setSetting("doc/linux-wps-path", trimmed);
  } else {
    return;
  }
  detectEngines();
}
DocumentService::~DocumentService() {
  m_shuttingDown.store(true);
  ++m_previewReqId; // invalidate any in-flight rich preview request
  // Wait for the dedicated rich-preview pool: its tasks call back into this object, so tearing
  // the object down while one is running was a use-after-free (docs review D5/R3-P1-09).
  if (m_previewPool) {
    // P2-6: drop queued previews first, then give running ones a short grace
    // period. Engine waits poll m_shuttingDown and kill their child process, so
    // the common path returns in ~100 ms instead of blocking up to two minutes.
    m_previewPool->clear();
    if (!m_previewPool->waitForDone(15000))
      qWarning("DocumentService: preview worker did not stop within 15 s");
  }
  for (const QString &p : m_previewTempPdfs) {
    QFile::remove(p);
  }
  m_previewTempPdfs.clear();
  if (m_installProc) {
    m_installProc->disconnect(this);
    if (m_installProc->state() != QProcess::NotRunning) {
      m_installProc->kill();
      m_installProc->waitForFinished(500);
    }
    m_installProc->deleteLater();
    m_installProc = nullptr;
  }
}
bool DocumentService::hasPdfRender() const {
#ifdef FFCHAN_HAS_QT_PDF
  return true;
#else
  QMutexLocker locker(&m_engineMutex);
  return !m_pdftoppmPath.isEmpty();
#endif
}

bool DocumentService::isLargeInput(const QString &filePath) const {
  const QFileInfo fi(filePath);
  if (filePath.isEmpty() || !fi.isFile())
    return false;
  // Zip-based formats: only the parsed body costs time; a 100 MB PPTX that is
  // all pictures/video converts quickly and must not be flagged. Legacy
  // .doc/.ppt/.xls have no readable body size, so fall back to the file size.
  const qint64 body = documentBodyBytes(filePath);
  if (body > 0)
    return body >= kLargeBodyBytes;
  return fi.size() >= kLegacyLargeInputBytes;
}

bool DocumentService::isPreviewTooLarge(const QString &filePath) const {
  const QFileInfo fi(filePath);
  if (filePath.isEmpty() || !fi.isFile())
    return false;
  const qint64 body = documentBodyBytes(filePath);
  if (body > 0)
    return body >= kPreviewSkipBytes;
  return fi.size() >= kLegacyLargeInputBytes;
}
void DocumentService::detectEngines() { detectEnginesInternal(true); }
QString DocumentService::pandocPathSnapshot() const {
  QMutexLocker locker(&m_engineMutex);
  return m_pandocPath;
}

QString DocumentService::libreOfficePathSnapshot() const {
  QMutexLocker locker(&m_engineMutex);
  return m_libreOfficePath;
}
void DocumentService::clearInstallLog() {
  if (m_installLogTimer)
    m_installLogTimer->stop();
  m_installLogDirty = false;
  if (!m_installLog.isEmpty()) {
    m_installLog.clear();
    emit installLogChanged();
  }
}

void DocumentService::appendInstallLog(const QString &chunk) {
  if (chunk.isEmpty())
    return;
  QString text = chunk;
  text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
  if (text.contains(QLatin1Char('\r'))) {
    const QStringList lines = text.split(QLatin1Char('\n'));
    QStringList cleaned;
    cleaned.reserve(lines.size());
    for (const QString &line : lines) {
      const int lastCr = line.lastIndexOf(QLatin1Char('\r'));
      cleaned << (lastCr >= 0 ? line.mid(lastCr + 1) : line);
    }
    text = cleaned.join(QLatin1Char('\n'));
  }
  m_installLog += text;
  if (m_installLog.size() > 32768)
    m_installLog = m_installLog.right(32768);
  m_installLogDirty = true;
  if (m_installLogTimer) {
    if (!m_installLogTimer->isActive())
      m_installLogTimer->start();
  } else {
    m_installLogDirty = false;
    emit installLogChanged();
  }
}

void DocumentService::flushInstallLog() {
  if (m_installLogTimer)
    m_installLogTimer->stop();
  if (m_installLogDirty) {
    m_installLogDirty = false;
    emit installLogChanged();
  }
}
void DocumentService::copyToClipboard(const QString &text) const {
  if (QClipboard *cb = QGuiApplication::clipboard()) {
    cb->setText(text);
  }
}
void DocumentService::openUrl(const QString &url) const {
  if (!url.isEmpty()) {
    QDesktopServices::openUrl(QUrl(url));
  }
}

QVariantMap DocumentService::readPdfMetadata(const QString &filePath) const {
  return document::readPdfMetadata(filePath);
}

} // namespace FFChan
