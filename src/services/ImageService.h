#pragma once

#include <QColor>
#include <QImage>
#include <QObject>
#include <QPointF>
#include <QQuickImageProvider>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <QVector>

namespace FFChan {

struct MattingStroke {
  bool keep = true; // true = Keep (foreground), false = Remove (background)
  double radiusNorm = 0.03;
  QVector<QPointF> points;
};

class ImageService : public QObject {
  Q_OBJECT
  Q_PROPERTY(QString sourcePath READ sourcePath NOTIFY sourceChanged)
  Q_PROPERTY(int sourceWidth READ sourceWidth NOTIFY sourceChanged)
  Q_PROPERTY(int sourceHeight READ sourceHeight NOTIFY sourceChanged)
  Q_PROPERTY(int frameCount READ frameCount NOTIFY sourceChanged)
  Q_PROPERTY(bool isAnimated READ isAnimated NOTIFY sourceChanged)
  Q_PROPERTY(int currentFrame READ currentFrame NOTIFY currentFrameChanged)
  Q_PROPERTY(bool animPlaying READ animPlaying NOTIFY animPlayingChanged)
  Q_PROPERTY(int previewRevision READ previewRevision NOTIFY previewChanged)
  Q_PROPERTY(int strokeCount READ strokeCount NOTIFY strokesChanged)
  Q_PROPERTY(QString lastMessage READ lastMessage NOTIFY statusChanged)
  Q_PROPERTY(bool lastSuccess READ lastSuccess NOTIFY statusChanged)
  // Non-fatal notice for the last successful load (e.g. an animation that was
  // truncated by the frame memory budget). Empty when nothing is wrong.
  Q_PROPERTY(QString loadWarning READ loadWarning NOTIFY sourceChanged)

public:
  explicit ImageService(QObject *parent = nullptr);

  QString sourcePath() const { return m_sourcePath; }
  int sourceWidth() const { return m_sourceImage.width(); }
  int sourceHeight() const { return m_sourceImage.height(); }
  int frameCount() const { return qMax(1, static_cast<int>(m_animFrames.size())); }
  bool isAnimated() const { return m_animFrames.size() > 1; }
  int currentFrame() const { return m_animIndex; }
  bool animPlaying() const { return m_animPlaying; }
  int previewRevision() const { return m_previewRevision; }
  int strokeCount() const { return m_strokes.size(); }
  QString lastMessage() const { return m_lastMessage; }
  bool lastSuccess() const { return m_lastSuccess; }
  QString loadWarning() const { return m_loadWarning; }

  Q_INVOKABLE QStringList availableFormats() const;

  // FFmpeg command that the current export options would run. Empty when the
  // chosen format is encoded natively by Qt (no external command exists).
  Q_INVOKABLE QString previewExportCommand(const QVariantMap &opts) const;
  Q_INVOKABLE QVariantMap sourceInfo() const;
  Q_INVOKABLE bool loadImage(const QString &filePath);
  Q_INVOKABLE void clearImage();
  Q_INVOKABLE void setCurrentFrame(int frameIndex);
  Q_INVOKABLE void setAnimPlaying(bool playing);
  Q_INVOKABLE void updatePreview(const QVariantMap &opts);
  Q_INVOKABLE QColor pickColorAt(double normX, double normY) const;

  // PPT-style interactive matting brush API
  Q_INVOKABLE void beginStroke(bool keep, double normX, double normY, double radiusNorm);
  Q_INVOKABLE void addStrokePoint(double normX, double normY);
  Q_INVOKABLE void undoStroke();
  Q_INVOKABLE void clearStrokes();

  Q_INVOKABLE bool exportImage(const QVariantMap &opts);

  struct ExportSnapshot {
    QString sourcePath;
    QImage sourceImage;
    QVector<QImage> animFrames;
    QVector<int> animDelaysMs;
    int animIndex = 0;
    QVector<MattingStroke> strokes;
  };
  ExportSnapshot captureExportSnapshot() const;
  QVariantMap exportImageWithSnapshot(const QVariantMap &opts, const ExportSnapshot &snap) const;

  QImage currentPreview(bool original = false) const;

signals:
  void sourceChanged();
  void currentFrameChanged();
  void animPlayingChanged();
  void previewChanged();
  void strokesChanged();
  void statusChanged();

private:
  bool decodeImageFile(const QString &filePath,
                       QImage &outStatic,
                       QVector<QImage> &outAnimFrames,
                       QVector<int> &outAnimDelays,
                       QVector<QImage> *outPreviewFrames = nullptr,
                       QString *outError = nullptr,
                       bool *outFramesTruncated = nullptr,
                       int *outTotalFrameCount = nullptr) const;
  QImage processImage(const QImage &src,
                      const QVariantMap &opts,
                      bool forPreview,
                      const QVector<MattingStroke> *strokesOverride = nullptr) const;
  QImage applyCrop(const QImage &src, const QVariantMap &opts) const;
  QImage applyTransform(const QImage &src, double rotateDeg, bool flipH, bool flipV, bool fast) const;
  QImage applyMatting(const QImage &src,
                      const QVariantMap &opts,
                      const QVector<MattingStroke> *strokesOverride = nullptr) const;
  QImage applyColorAdjust(const QImage &src,
                          int brightness,
                          int contrast,
                          int saturation,
                          int hueShift) const;
  QImage applyFilters(const QImage &src, const QVariantMap &opts) const;
  QImage applyBoxBlur(const QImage &src, int radius) const;
  QImage applyRoundedCorners(const QImage &src, int radiusPercent) const;
  QImage applyAlphaReplacement(const QImage &src, const QString &mode, const QColor &fillColor) const;
  QImage scaleWithAlgorithm(const QImage &src,
                            int targetW,
                            int targetH,
                            const QString &algo) const;
  bool writeIcoFile(const QImage &baseImage,
                    const QString &outputPath,
                    const QList<int> &sizes,
                    const QString &algo,
                    QString *outError = nullptr) const;

  QString m_sourcePath;
  QImage m_sourceImage;
  int m_origDepth = 0;
  bool m_origHasAlpha = false;
  QImage m_previewBase;
  QImage m_previewProcessed;
  QVector<QImage> m_animFrames;
  QVector<QImage> m_animPreviewFrames;
  QVector<int> m_animDelaysMs;
  int m_animIndex = 0;
  bool m_animPlaying = false;
  int m_animTotalFrameCount = 0;
  bool m_animFramesTruncated = false;
  QVariantMap m_lastPreviewOpts;
  QTimer m_animTimer;
  QVector<MattingStroke> m_strokes;
  int m_previewRevision = 0;
  QString m_lastMessage;
  QString m_loadWarning;
  bool m_lastSuccess = true;
};

class ImagePreviewProvider : public QQuickImageProvider {
public:
  explicit ImagePreviewProvider(ImageService *service)
      : QQuickImageProvider(QQuickImageProvider::Image), m_service(service) {}

  QImage requestImage(const QString &id, QSize *size, const QSize &requestedSize) override;

private:
  ImageService *m_service = nullptr;
};

} // namespace FFChan
