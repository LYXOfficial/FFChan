#pragma once

#include <QHash>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QSet>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

namespace FFChan {

class AudioPreviewEngine;

/**
 * @brief Backend service managing FFmpeg/FFprobe execution, codec compatibility,
 *        pro transcoding, video frame extraction, GIF export, and progress parsing.
 */
class FFmpegService : public QObject {
  Q_OBJECT
  Q_PROPERTY(bool running READ running NOTIFY runningChanged)
  Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
  Q_PROPERTY(QString status READ status NOTIFY statusChanged)
  Q_PROPERTY(QString ffmpegVersion READ ffmpegVersion NOTIFY ffmpegVersionChanged)
  Q_PROPERTY(QStringList gpuVendors READ gpuVendors NOTIFY hwEncodersChanged)
  Q_PROPERTY(QStringList hwEncoders READ hwEncoders NOTIFY hwEncodersChanged)
  // Hardware decoders FFmpeg was built with (h264_cuvid, hevc_qsv, vp9_vaapi,
  // ...), and hardware encoders that exist but failed the real encode probe.
  Q_PROPERTY(QStringList hwDecoders READ hwDecoders NOTIFY hwEncodersChanged)
  Q_PROPERTY(QStringList hwUnverifiedEncoders READ hwUnverifiedEncoders NOTIFY hwEncodersChanged)
  // One "encoder · FFmpeg error" line per compiled-but-rejected hardware
  // encoder, so the settings page can explain *why* the probe failed instead of
  // only listing the names (see docs/arch/media.md).
  Q_PROPERTY(QString hwEncoderProbeErrors READ hwEncoderProbeErrors NOTIFY hwEncodersChanged)
  Q_PROPERTY(bool hwAccelAvailable READ hwAccelAvailable NOTIFY hwEncodersChanged)
  Q_PROPERTY(bool previewBusy READ previewBusy NOTIFY previewBusyChanged)
  Q_PROPERTY(bool liveMixActive READ liveMixActive NOTIFY liveMixActiveChanged)
  Q_PROPERTY(bool compatProxyBusy READ compatProxyBusy NOTIFY compatProxyBusyChanged)
  Q_PROPERTY(double compatProxyProgress READ compatProxyProgress NOTIFY compatProxyProgressChanged)
  Q_PROPERTY(bool subtitleBurnAvailable READ subtitleBurnAvailable NOTIFY hwEncodersChanged)
  Q_PROPERTY(bool apvOutputAvailable READ apvOutputAvailable NOTIFY hwEncodersChanged)
  Q_PROPERTY(QString logs READ logs NOTIFY logsChanged)
  Q_PROPERTY(bool bundledFfmpegAvailable READ bundledFfmpegAvailable CONSTANT)
  Q_PROPERTY(QString bundledFfmpegPath READ bundledFfmpegPath CONSTANT)

public:
  explicit FFmpegService(QObject *parent = nullptr);
  ~FFmpegService() override;

  bool running() const { return m_running; }
  double progress() const { return m_progress; }
  QString status() const { return m_status; }
  QString ffmpegVersion() const { return m_ffmpegVersion; }
  QStringList gpuVendors() const { return m_gpuVendors; }
  QStringList hwEncoders() const { return m_hwEncoders; }
  QStringList hwDecoders() const { return m_hwDecoders; }
  QStringList hwUnverifiedEncoders() const { return m_hwUnverifiedEncoders; }
  QString hwEncoderProbeErrors() const { return m_hwEncoderProbeErrors; }
  // Input pixel format the hardware probe found working for this encoder
  // (MediaFoundation MFTs differ per driver: NV12, yuv420p, P010, ...).
  QString hwEncoderPixFmt(const QString &encoderId) const { return m_hwEncoderPixFmts.value(encoderId); }
  bool hwAccelAvailable() const { return !m_hwEncoders.isEmpty() || !m_availableHwApis.isEmpty(); }
  bool previewBusy() const { return m_previewBusy; }
  bool liveMixActive() const;
  bool compatProxyBusy() const { return m_compatProxyBusy; }
  double compatProxyProgress() const { return m_compatProxyProgress; }
  // True when the local FFmpeg build ships the libass-backed `subtitles` filter.
  bool subtitleBurnAvailable() const { return m_subtitlesFilterAvailable; }
  // True when the local FFmpeg exposes a working apv_vulkan encoder; controls
  // whether the raw .apv container / APV codec options are offered at all.
  bool apvOutputAvailable() const { return m_apvOutputAvailable; }
  QString logs() const { return m_logs; }

  // Bundled FFmpeg shipped next to the executable (e.g. <app>/ffmpeg/ffmpeg.exe).
  // When present it wins over PATH/system unless the user explicitly picked
  // another binary (ffmpeg/user-choice).
  bool bundledFfmpegAvailable() const { return !bundledFfmpegPath().isEmpty(); }
  QString bundledFfmpegPath() const;
  Q_INVOKABLE QString ffmpegPath() const;
  Q_INVOKABLE QString ffprobePath() const;
  Q_INVOKABLE void refreshVersion();
  Q_INVOKABLE QVariantList hwAccelModes() const;
  // "H.264 · qsv" for hwDecoders chips: codec name first, raw FFmpeg id after,
  // so a decoder list reads like the encoder list instead of bare ids.
  Q_INVOKABLE QString hwDecoderLabel(const QString &decoderId) const;
  Q_INVOKABLE QString activeHwApi() const;
  Q_INVOKABLE QString resolveHwEncoder(const QString &videoCodec, const QString &api = QString()) const;
  Q_INVOKABLE void applyPlaybackHwDecode(bool enable);

  // Real-time synced audio mixing engine (keeps VideoOutput untouched & full timeline!)
  Q_INVOKABLE void startLiveMixAudio(const QVariantMap &opts, double startSec, double volume);
  Q_INVOKABLE void stopLiveMixAudio();
  Q_INVOKABLE void setLiveMixVolume(double volume);

  // Automatic niche/exotic format compatible preview proxy
  Q_INVOKABLE bool needsCompatProxy(const QString &filePath, const QVariantMap &info) const;
  Q_INVOKABLE void prepareCompatProxy(const QString &filePath, const QVariantMap &info);
  Q_INVOKABLE void cancelCompatProxy();

  // Optional short clip preview (for non-streamable Reverse Video/Audio audition)
  Q_INVOKABLE void renderPreviewClip(const QVariantMap &opts);
  Q_INVOKABLE void cancelPreview();

  // Probing, validation & compatibility helpers
  Q_INVOKABLE bool isMediaFile(const QString &filePath) const;
  Q_INVOKABLE bool isImageFile(const QString &filePath) const;
  Q_INVOKABLE bool isDocumentFile(const QString &filePath) const;
  // Standalone subtitle files (.srt/.ass/.ssa/.vtt/.sub) are neither media nor
  // documents: dropping one while a video is open appends a subtitle track.
  Q_INVOKABLE bool isSubtitleFile(const QString &filePath) const;
  Q_INVOKABLE QVariantMap probeMedia(const QString &filePath) const;
  Q_INVOKABLE QStringList availableContainers() const;
  Q_INVOKABLE bool isAudioOnlyContainer(const QString &container) const;
  Q_INVOKABLE bool softSubtitleSupported(const QString &container) const;
  Q_INVOKABLE bool isUncommonContainer(const QString &container) const;
  // Subtitle overhaul (multi-track): embedded-track discovery, cue preview and
  // the resolved plan (with fallback reasons) used by both the UI and
  // buildTranscodeArgs().  `streamIndex` is always the 0-based index *within*
  // the subtitle streams (i.e. the `N` of `-map 0:s:N`).
  Q_INVOKABLE QVariantList probeSubtitleStreams(const QString &path) const;
  Q_INVOKABLE QString normalizeSubtitleLanguageCode(const QString &code) const;
  Q_INVOKABLE QString detectSubtitleLanguageFromPath(const QString &path) const;
  Q_INVOKABLE QString defaultSubtitleFontForLanguage(const QString &language) const;
  Q_INVOKABLE QVariantList subtitleCues(const QString &path, int streamIndex = -1, int maxCues = 2000) const;
  // Returns { tracks: [resolved track maps], reasons: [fallback reason tokens] }
  // so the UI can show exactly which tracks will be encoded and why a requested
  // mode was changed/dropped.
  Q_INVOKABLE QVariantMap resolveSubtitlePlan(const QVariantMap &opts) const;
  // Fixed-format encoder metadata; an empty map means "unconstrained".
  Q_INVOKABLE QVariantMap codecSpecConstraints(const QString &container, const QString &videoCodec) const;
  // Returns an empty string for supported combinations, otherwise a readable
  // technical reason (English) for a combination that is guaranteed to fail
  // or silently degrade.
  Q_INVOKABLE QString validateCombination(const QVariantMap &opts) const;
  // Structured variant of validateCombination() for localized UI presentation:
  // each entry carries { code, args, message }.
  Q_INVOKABLE QVariantList validateCombinationItems(const QVariantMap &opts) const;
  Q_INVOKABLE QVariantList compatibleVideoCodecs(const QString &container) const;
  Q_INVOKABLE QVariantList compatibleAudioCodecs(const QString &container) const;
  Q_INVOKABLE QVariantList encoderPresets(const QString &videoCodec) const;
  Q_INVOKABLE QVariantMap videoCodecCapabilities(const QString &videoCodec) const;
  Q_INVOKABLE QVariantMap audioCodecCapabilities(const QString &audioCodec) const;
  Q_INVOKABLE int cpuCoreCount() const;
  Q_INVOKABLE bool canStreamCopy(const QString &container, const QString &sourceCodec, bool isVideo) const;
  Q_INVOKABLE bool requiresEvenDimensions(const QString &videoCodec, const QString &pixFmt) const;
  Q_INVOKABLE QVariantList scalingAlgorithms() const;

  // Command builders
  Q_INVOKABLE QStringList buildTranscodeArgs(const QVariantMap &opts) const;
  Q_INVOKABLE QStringList buildExtractFrameArgs(const QString &inputPath, const QString &outputPath,
                                                double timestampSec, int width, int height, const QString &scaleAlgo,
                                                int quality) const;
  Q_INVOKABLE QStringList buildBatchFramesArgs(const QString &inputPath, const QString &outputDir,
                                               const QString &prefix, const QString &format, double fps,
                                               double startSec, double endSec, int width, int height,
                                               const QString &scaleAlgo) const;
  Q_INVOKABLE QStringList buildGifArgs(const QString &inputPath, const QString &outputPath, double startSec,
                                       double endSec, int fps, int width, const QString &scaleAlgo) const;

  Q_INVOKABLE QString formatCommand(const QStringList &arguments) const;
  Q_INVOKABLE QString suggestOutputPath(const QString &inputPath, const QString &extension,
                                        const QString &suffix = QStringLiteral("_out")) const;
  Q_INVOKABLE QString formatTime(double seconds) const;

  // Task execution
  Q_INVOKABLE bool startTask(const QStringList &arguments, double durationSeconds = 0.0);
  Q_INVOKABLE void cancelTask();
  Q_INVOKABLE void clearLogs();
  Q_INVOKABLE void cleanupTempFiles();

signals:
  void runningChanged();
  void progressChanged();
  void statusChanged();
  void ffmpegVersionChanged();
  void hwEncodersChanged();
  void previewBusyChanged();
  void liveMixActiveChanged();
  void compatProxyBusyChanged();
  void compatProxyProgressChanged();
  void logsChanged();
  void taskFinished(bool success, const QString &status);
  void previewReady(const QString &filePath, bool success, const QString &error);
  void compatProxyPosterReady(const QString &imagePath);
  void compatProxyReady(const QString &proxyPath, bool success, const QString &error);
  // Forwarded from AudioPreviewEngine so the live-mix failure is never silent.
  void liveMixError(const QString &message);

private slots:
  void onReadyReadStandardOutput();
  void onReadyReadStandardError();
  void onProcessFinished(int exitCode, QProcess::ExitStatus exitStatus);
  void onProcessError(QProcess::ProcessError error);

private:
  void setRunning(bool running);
  void setProgress(double progress);
  void setStatus(const QString &status);
  void appendLog(const QString &text);
  void parseProgressLine(const QString &line);
  void cleanupStaleTempFiles();
  QStringList buildVideoFilters(const QVariantMap &opts, bool forPreview, bool appendVaapiUpload) const;
  QStringList buildAudioFilters(const QVariantMap &opts, bool forPreview) const;
  // Validates a user-configured ffmpeg path (exists, executable, `-version`
  // succeeds) with a path+mtime cached probe; returns an empty string when the
  // binary is unusable so ffmpegPath() can fall back to bundled/PATH.
  QString validatedConfiguredFfmpeg() const;
  // Burn-in needs a real on-disk path that survives the filtergraph parser.
  // Names with an apostrophe (or control characters) cannot be escaped
  // reliably, so they are copied to a neutral temp path that is reused for the
  // lifetime of the service.
  QString stageBurnSubtitle(const QString &subtitlePath) const;
  // Normalises the `subtitleTracks` option (or the legacy single-subtitle
  // keys) into a list of resolved tracks with an effective `mode` and a
  // fallback `reason` token.  Shared by resolveSubtitlePlan() and
  // buildTranscodeArgs(), so the UI always sees exactly what will be encoded.
  QVariantList planSubtitleTracks(const QVariantMap &opts, const QString &container, bool keepVideo) const;
  void clearCapabilityCache();

  QProcess *m_process = nullptr;
  QProcess *m_previewProc = nullptr;
  QProcess *m_proxyProc = nullptr;
  QProcess *m_posterProc = nullptr;
  AudioPreviewEngine *m_audioEngine = nullptr;
  bool m_running = false;
  bool m_cancelRequested = false;
  bool m_previewBusy = false;
  bool m_compatProxyBusy = false;
  double m_compatProxyProgress = 0.0;
  double m_proxyDurationSec = 0.0;
  QString m_proxyStdoutBuf;
  double m_progress = 0.0;
  double m_durationSeconds = 0.0;
  QString m_status = QStringLiteral("idle");
  QVariantList filterAvailableCodecs(const QVariantList &list) const;
  QString m_ffmpegVersion;
  QStringList m_gpuVendors;
  QStringList m_availableHwApis;
  QStringList m_hwEncoders;
  QStringList m_hwDecoders;
  QStringList m_hwUnverifiedEncoders;
  QString m_hwEncoderProbeErrors;
  QHash<QString, QString> m_hwEncoderPixFmts;
  // Cached probe results per binary identity (path|size|mtime). Switching
  // between two FFmpeg builds used to re-run the whole hardware probe (a dozen
  // subprocesses) on the GUI thread every time, which made the settings page
  // feel frozen.
  struct CapabilitySnapshot {
    QString version;
    QStringList gpuVendors;
    QStringList availableHwApis;
    QStringList hwEncoders;
    QStringList hwDecoders;
    QStringList hwUnverifiedEncoders;
    QString hwEncoderProbeErrors;
    QHash<QString, QString> hwEncoderPixFmts;
    QSet<QString> availableEncoders;
    bool apvInputAvailable = false;
    bool apvOutputAvailable = false;
    bool subtitlesFilterAvailable = false;
  };
  QHash<QString, CapabilitySnapshot> m_capabilitySnapshots;
  QString m_activeProbeKey;
  quint64 m_probeGeneration = 0;
  static QString capabilityKey(const QString &path);
  void applyCapabilitySnapshot(const CapabilitySnapshot &snapshot);
  QSet<QString> m_availableEncoders;
  bool m_apvInputAvailable = false;
  bool m_apvOutputAvailable = false;
  bool m_subtitlesFilterAvailable = false;
  // buildTranscodeArgs() is const but may need to stage a safe subtitle copy.
  mutable QHash<QString, QString> m_burnSubtitleCopies;
  mutable int m_subtitleCopySeq = 0;
  mutable QString m_configuredFfmpegProbeKey;
  mutable bool m_configuredFfmpegProbeOk = false;
  QStringList m_tempFiles;
  QString m_proxyStderrBuf;
  QString m_previewStderrBuf;
  int m_previewSeq = 0;
  QString m_logs;
  QString m_stdoutBuffer;
};

} // namespace FFChan
