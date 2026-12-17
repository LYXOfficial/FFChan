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
  bool keep = true;         // true = Keep (foreground), false = Remove (background)
  bool smart = true;        // true = edge-aware smart expansion, false = exact manual paint
  double sensitivity = 0.5; // 0.05..1.0 smart expansion sensitivity
  double radiusNorm = 0.03;
  QVector<QPointF> points;
};

class ImageService : public QObject {
  Q_OBJECT
  Q_PROPERTY(QString sourcePath READ sourcePath NOTIFY sourceChanged)
  Q_PROPERTY(int sourceWidth READ sourceWidth NOTIFY sourceChanged)
  Q_PROPERTY(int sourceHeight READ sourceHeight NOTIFY sourceChanged)
  // Sources above the editable pixel budget (>144 MP) are loaded in a
  // conversion-only mode: the UI exposes format conversion and output-size
  // adjustment, exports run through FFmpeg, and no full-resolution QImage is
  // retained in the process.
  Q_PROPERTY(bool largeSource READ largeSource NOTIFY sourceChanged)
  Q_PROPERTY(qint64 sourcePixels READ sourcePixels NOTIFY sourceChanged)
  Q_PROPERTY(int frameCount READ frameCount NOTIFY sourceChanged)
  Q_PROPERTY(bool isAnimated READ isAnimated NOTIFY sourceChanged)
  Q_PROPERTY(int currentFrame READ currentFrame NOTIFY currentFrameChanged)
  Q_PROPERTY(bool animPlaying READ animPlaying NOTIFY animPlayingChanged)
  Q_PROPERTY(int previewRevision READ previewRevision NOTIFY previewChanged)
  Q_PROPERTY(int strokeCount READ strokeCount NOTIFY strokesChanged)
  Q_PROPERTY(QString lastMessage READ lastMessage NOTIFY statusChanged)
  Q_PROPERTY(bool lastSuccess READ lastSuccess NOTIFY statusChanged)
  // Non-fatal notice for the last successful load (e.g. an animation that was
  // truncated by the frame memory budget). Empty when nothing is wrong. The
  // key/args pair lets the QML layer render the notice in the active language;
  // `loadWarning` stays the composed diagnostic string used in logs/stdout.
  Q_PROPERTY(QString loadWarning READ loadWarning NOTIFY sourceChanged)
  Q_PROPERTY(QString loadWarningKey READ loadWarningKey NOTIFY sourceChanged)
  Q_PROPERTY(QVariantList loadWarningArgs READ loadWarningArgs NOTIFY sourceChanged)
  // True when the loaded frame actually contains non-opaque pixels (a format
  // may carry an alpha channel while every pixel is still fully opaque).
  Q_PROPERTY(bool sourceHasAlphaPixels READ sourceHasAlphaPixels NOTIFY sourceChanged)
  Q_PROPERTY(QVariantMap exifInfo READ exifInfo NOTIFY exifChanged)

public:
  explicit ImageService(QObject *parent = nullptr);

  QString sourcePath() const { return m_sourcePath; }
  int sourceWidth() const { return m_sourceWidth; }
  int sourceHeight() const { return m_sourceHeight; }
  qint64 sourcePixels() const { return static_cast<qint64>(m_sourceWidth) * m_sourceHeight; }
  bool largeSource() const { return m_largeSource; }
  int frameCount() const { return qMax(1, static_cast<int>(m_animFrames.size())); }
  bool isAnimated() const { return m_animFrames.size() > 1; }
  int currentFrame() const { return m_animIndex; }
  bool animPlaying() const { return m_animPlaying; }
  int previewRevision() const { return m_previewRevision; }
  int strokeCount() const { return m_strokes.size(); }
  QString lastMessage() const { return m_lastMessage; }
  bool lastSuccess() const { return m_lastSuccess; }
  QString loadWarning() const { return m_loadWarning; }
  QString loadWarningKey() const { return m_loadWarningKey; }
  QVariantList loadWarningArgs() const { return m_loadWarningArgs; }
  bool sourceHasAlphaPixels() const { return m_sourceHasAlphaPixels; }
  QVariantMap exifInfo() const { return m_exifInfo; }

  Q_INVOKABLE QVariantMap readExifFromFile(const QString &filePath) const;
  Q_INVOKABLE QVariantMap inspectStreamCopySupport(const QStringList &paths) const;
  Q_INVOKABLE bool saveExifLossless(const QString &targetPath, const QVariantMap &fields, bool clearAll = false);

  Q_INVOKABLE QStringList availableFormats() const;

  // True when the file's header reports more than the editable pixel budget.
  // Used by the batch exporter to pick the FFmpeg conversion path per file.
  Q_INVOKABLE bool isLargeImage(const QString &filePath) const;

  // FFmpeg arguments (without the ffmpeg executable) for converting a large
  // source: format conversion + output-size scaling only. Empty for formats
  // that FFmpeg cannot mux (ICO falls back to Qt).
  Q_INVOKABLE QStringList largeExportArguments(const QVariantMap &opts) const;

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
  Q_INVOKABLE void beginStroke(bool keep, double normX, double normY, double radiusNorm, bool smart = true,
                               double sensitivity = 0.5);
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
    bool largeSource = false;
    QByteArray sourceExifTiff;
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
  void exifChanged();

private:
  bool decodeImageFile(const QString &filePath, QImage &outStatic, QVector<QImage> &outAnimFrames,
                       QVector<int> &outAnimDelays, QVector<QImage> *outPreviewFrames = nullptr,
                       QString *outError = nullptr, bool *outFramesTruncated = nullptr,
                       int *outTotalFrameCount = nullptr) const;
  // Header-only dimension probe (QImageReader, FFprobe fallback). Never decodes
  // the full bitmap, so it is safe for multi-hundred-megapixel inputs.
  QSize probeImageDimensions(const QString &filePath) const;
  // Decode a bounded preview (<=640 px long edge) without retaining the full
  // source. Qt scaled decode first, FFmpeg fallback for formats Qt cannot scale.
  bool decodeLargePreview(const QString &filePath, QImage &outPreview, QString *outError) const;
  QStringList buildLargeExportArgs(const QVariantMap &opts) const;
  bool loadLargeImage(const QString &filePath, const QSize &declaredSize);
  void activateLargeMode(const QString &filePath, const QSize &declaredSize, const QImage &preview);
  QImage processImage(const QImage &src, const QVariantMap &opts, bool forPreview,
                      const QVector<MattingStroke> *strokesOverride = nullptr) const;
  QImage applyCrop(const QImage &src, const QVariantMap &opts) const;
  QImage applyTransform(const QImage &src, double rotateDeg, bool flipH, bool flipV, bool fast,
                        bool rotateScale = false, bool rotateCropOverflow = true,
                        const QString &rotateAlgo = QStringLiteral("supersample")) const;
  QImage applyMatting(const QImage &src, const QVariantMap &opts,
                      const QVector<MattingStroke> *strokesOverride = nullptr) const;
  QImage applyColorAdjust(const QImage &src, int brightness, int contrast, int saturation, int hueShift) const;
  QImage applyFilters(const QImage &src, const QVariantMap &opts) const;
  QImage applyBoxBlur(const QImage &src, int radius) const;
  QImage applyRoundedCorners(const QImage &src, int radiusPercent) const;
  QImage applyAlphaReplacement(const QImage &src, const QString &mode, const QColor &fillColor) const;
  QImage scaleWithAlgorithm(const QImage &src, int targetW, int targetH, const QString &algo) const;
  bool writeIcoFile(const QImage &baseImage, const QString &outputPath, const QList<int> &sizes, const QString &algo,
                    QString *outError = nullptr) const;

  QString m_sourcePath;
  QImage m_sourceImage;
  int m_sourceWidth = 0;
  int m_sourceHeight = 0;
  bool m_largeSource = false;
  int m_origDepth = 0;
  bool m_origHasAlpha = false;
  bool m_sourceHasAlphaPixels = false;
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
  QString m_loadWarningKey;
  QVariantList m_loadWarningArgs;
  bool m_lastSuccess = true;
  QByteArray m_sourceExifTiff;
  QVariantMap m_exifInfo;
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
