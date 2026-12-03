#pragma once

#include <QAudio>
#include <QAudioDevice>
#include <QAudioFormat>
#include <QAudioSink>
#include <QByteArray>
#include <QElapsedTimer>
#include <QIODevice>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <QTimer>

namespace FFChan {

/**
 * @brief Real-time FFmpeg-to-QAudioSink PCM streaming engine.
 *
 * Streams exact FFmpeg audio filter graphs (-af eq/reverb/compressor/limiter/loudnorm)
 * straight into Qt6's native audio output in sync with the video player without ever
 * replacing or interrupting MediaPlayer.source.
 */
class AudioPreviewEngine : public QObject {
  Q_OBJECT
  Q_PROPERTY(bool active READ active NOTIFY activeChanged)

public:
  explicit AudioPreviewEngine(QObject *parent = nullptr);
  ~AudioPreviewEngine() override;

  bool active() const { return m_active; }

  void start(const QString &ffmpegBin,
             const QString &inputPath,
             const QStringList &audioFilters,
             double startSec,
             double volume);
  void stop();
  void setVolume(double volume);

signals:
  void activeChanged();
  void errorOccurred(const QString &message);

private slots:
  void pumpAudio();

private:
  void setActive(bool active);
  void cleanupResources();
  // Picks a format the device actually accepts.  Int16/48 kHz stereo is tried
  // first, but PipeWire/WASAPI may advertise F32/Int32 as preferred; forcing
  // Int16 after the fallback used to produce an unsupported format and a silent
  // QAudioSink::start() failure.
  bool configureFormat(const QAudioDevice &device, QAudioFormat *format) const;
  void handleSinkStateChanged(QAudio::State state);
  void fail(const QString &message);

  QProcess *m_proc = nullptr;
  QAudioSink *m_sink = nullptr;
  QIODevice *m_sinkIo = nullptr;
  QTimer m_pumpTimer;
  QByteArray m_pendingPcm;
  QAudioFormat m_format;
  QElapsedTimer m_stallTimer;
  qint64 m_writtenTotal = 0;
  qint64 m_lastWritten = 0;
  int m_stallMs = 0;
  double m_volume = 0.8;
  bool m_active = false;
  bool m_eofReached = false;
  bool m_stopping = false;
};

} // namespace FFChan
