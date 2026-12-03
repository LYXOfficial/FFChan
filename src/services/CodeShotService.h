#pragma once

#include <QImage>
#include <QObject>
#include <QQuickImageProvider>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

namespace FFChan {

// Zero-dependency code screenshot renderer.
//
// The service owns a small regex-free lexer (comments/strings/numbers/
// keywords/functions plus dedicated markup and Markdown modes) and paints a
// styled card with QPainter. No syntax-highlighting library or web engine is
// involved, so the feature stays inside the existing Qt footprint.
class CodeShotService : public QObject {
  Q_OBJECT
  Q_PROPERTY(int previewRevision READ previewRevision NOTIFY previewChanged)
  Q_PROPERTY(int previewWidth READ previewWidth NOTIFY previewChanged)
  Q_PROPERTY(int previewHeight READ previewHeight NOTIFY previewChanged)
  Q_PROPERTY(int naturalWidth READ naturalWidth NOTIFY previewChanged)
  Q_PROPERTY(int naturalHeight READ naturalHeight NOTIFY previewChanged)
  Q_PROPERTY(QString lastMessage READ lastMessage NOTIFY statusChanged)
  // Non-fatal notice produced by the last updatePreview(), e.g. an auto canvas
  // that could not keep the requested 5120 px cap without shrinking the code to
  // an unreadable size. Empty when the preview is unconstrained.
  Q_PROPERTY(QString previewWarning READ previewWarning NOTIFY previewChanged)
  // Stable tokens for the same notice, so the QML layer can localise the copy
  // instead of showing the Chinese diagnostic string from C++.
  Q_PROPERTY(QStringList previewWarningCodes READ previewWarningCodes NOTIFY previewChanged)

public:
  explicit CodeShotService(QObject *parent = nullptr);

  int previewRevision() const { return m_previewRevision; }
  int previewWidth() const { return m_outputWidth; }
  int previewHeight() const { return m_outputHeight; }
  int naturalWidth() const { return m_naturalWidth; }
  int naturalHeight() const { return m_naturalHeight; }
  QString lastMessage() const { return m_lastMessage; }
  QString previewWarning() const { return m_previewWarning; }
  QStringList previewWarningCodes() const { return m_previewWarningCodes; }

  // Metadata consumed by the QML pickers.
  Q_INVOKABLE QVariantList languages() const;
  Q_INVOKABLE QVariantList themes() const;
  Q_INVOKABLE QVariantList frames() const;
  Q_INVOKABLE QStringList fontFamilies() const;
  Q_INVOKABLE QString defaultFontFamily() const;

  // Live editor highlighting. Returns rich text (one <span> per token), or an
  // empty string when the document is too large for the inline overlay.
  Q_INVOKABLE QString highlightHtml(const QString &code, const QString &languageId, const QString &themeId,
                                    bool highlight = true, int tabSize = 4) const;

  // Local code file helpers used by the "Open Code File" button and drag-and-drop routing.
  Q_INVOKABLE QString languageForPath(const QString &path) const;
  Q_INVOKABLE bool isCodeFile(const QString &path) const;
  Q_INVOKABLE QVariantMap readCodeFile(const QString &path) const;

  // Rendering entry points.
  Q_INVOKABLE void updatePreview(const QVariantMap &options);
  Q_INVOKABLE bool exportImage(const QVariantMap &options, const QString &path);
  Q_INVOKABLE bool copyToClipboard(const QVariantMap &options);
  Q_INVOKABLE void clearStatus();

  // Full-resolution render used by exportImage(), copyToClipboard() and the
  // unit tests. Never returns a null image for non-empty input.
  QImage renderImage(const QVariantMap &options) const;

  // Current preview bitmap for CodeShotPreviewProvider (max 1600 px long edge).
  QImage previewImage() const { return m_preview; }

signals:
  void previewChanged();
  void statusChanged();

private:
  void setStatus(const QString &message);

  QImage m_preview;
  int m_previewRevision = 0;
  int m_outputWidth = 0;
  int m_outputHeight = 0;
  int m_naturalWidth = 0;
  int m_naturalHeight = 0;
  QString m_previewWarning;
  QStringList m_previewWarningCodes;
  QString m_lastMessage;
};

class CodeShotPreviewProvider : public QQuickImageProvider {
public:
  explicit CodeShotPreviewProvider(CodeShotService *service)
      : QQuickImageProvider(QQuickImageProvider::Image), m_service(service) {}

  QImage requestImage(const QString &id, QSize *size, const QSize &requestedSize) override;

private:
  CodeShotService *m_service = nullptr;
};

} // namespace FFChan
