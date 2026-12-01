#include "services/AudioPreviewEngine.h"

#include <QAudioDevice>
#include <QAudioFormat>
#include <QMediaDevices>
#include <QtMath>

namespace FFChan {

namespace {
constexpr int kSampleRate = 48000;
constexpr int kChannels = 2;
constexpr int kBytesPerSecond = kSampleRate * kChannels * 2; // s16le stereo = 192000 B/s
constexpr int kSinkBufferBytes = 38400;                      // 200 ms hardware ring buffer
constexpr int kMaxPendingBytes = kBytesPerSecond / 2;        // 500 ms staging cap
} // namespace

AudioPreviewEngine::AudioPreviewEngine(QObject *parent) : QObject(parent) {
  m_pumpTimer.setInterval(15);
  m_pumpTimer.setTimerType(Qt::PreciseTimer);
  connect(&m_pumpTimer, &QTimer::timeout, this, &AudioPreviewEngine::pumpAudio);
}

AudioPreviewEngine::~AudioPreviewEngine() {
  stop();
}

void AudioPreviewEngine::setActive(bool active) {
  if (m_active == active) return;
  m_active = active;
  emit activeChanged();
}

void AudioPreviewEngine::cleanupResources() {
  m_pumpTimer.stop();
  m_pendingPcm.clear();
  m_eofReached = false;

  if (m_proc) {
    m_proc->disconnect(this);
    if (m_proc->state() != QProcess::NotRunning) {
      m_proc->kill();
      m_proc->waitForFinished(300);
    }
    m_proc->deleteLater();
    m_proc = nullptr;
  }

  m_sinkIo = nullptr;
  if (m_sink) {
    m_sink->stop();
    m_sink->deleteLater();
    m_sink = nullptr;
  }
}

void AudioPreviewEngine::stop() {
  cleanupResources();
  setActive(false);
}

void AudioPreviewEngine::setVolume(double volume) {
  m_volume = qBound(0.0, volume, 1.0);
  if (m_sink) {
    m_sink->setVolume(static_cast<qreal>(m_volume));
  }
}

void AudioPreviewEngine::start(const QString &ffmpegBin,
                               const QString &inputPath,
                               const QStringList &audioFilters,
                               double startSec,
                               double volume) {
  cleanupResources();
  m_volume = qBound(0.0, volume, 1.0);

  if (ffmpegBin.isEmpty() || inputPath.isEmpty()) {
    setActive(false);
    return;
  }

  const QAudioDevice dev = QMediaDevices::defaultAudioOutput();
  if (dev.isNull()) {
    setActive(false);
    return;
  }

  QAudioFormat fmt;
  fmt.setSampleRate(kSampleRate);
  fmt.setChannelCount(kChannels);
  fmt.setSampleFormat(QAudioFormat::Int16);
  if (!dev.isFormatSupported(fmt)) {
    fmt = dev.preferredFormat();
    fmt.setSampleFormat(QAudioFormat::Int16);
    if (fmt.sampleRate() <= 0) fmt.setSampleRate(kSampleRate);
    if (fmt.channelCount() <= 0) fmt.setChannelCount(kChannels);
  }

  m_sink = new QAudioSink(dev, fmt, this);
  m_sink->setBufferSize(kSinkBufferBytes);
  m_sink->setVolume(static_cast<qreal>(m_volume));
  m_sinkIo = m_sink->start();
  if (!m_sinkIo) {
    cleanupResources();
    setActive(false);
    return;
  }

  QStringList args;
  args << QStringLiteral("-hide_banner")
       << QStringLiteral("-loglevel") << QStringLiteral("error")
       << QStringLiteral("-re");
  if (startSec > 0.01) {
    args << QStringLiteral("-ss") << QString::number(startSec, 'f', 3);
  }
  args << QStringLiteral("-i") << inputPath
       << QStringLiteral("-vn");
  if (!audioFilters.isEmpty()) {
    args << QStringLiteral("-af") << audioFilters.join(',');
  }
  args << QStringLiteral("-f") << QStringLiteral("s16le")
       << QStringLiteral("-ar") << QString::number(fmt.sampleRate())
       << QStringLiteral("-ac") << QString::number(fmt.channelCount())
       << QStringLiteral("pipe:1");

  m_proc = new QProcess(this);
  connect(m_proc, &QProcess::readyReadStandardOutput, this, &AudioPreviewEngine::pumpAudio);
  connect(m_proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
          this, [this](int exitCode, QProcess::ExitStatus status) {
            m_eofReached = true;
            if (status != QProcess::NormalExit || exitCode != 0) {
              const QString err = m_proc ? QString::fromUtf8(m_proc->readAllStandardError()).trimmed() : QString();
              if (!err.isEmpty()) {
                emit errorOccurred(err);
              }
            }
            pumpAudio();
          });
  connect(m_proc, &QProcess::errorOccurred, this, [this](QProcess::ProcessError) {
    m_eofReached = true;
    pumpAudio();
  });

  m_proc->start(ffmpegBin, args);
  setActive(true);
  m_pumpTimer.start();
}

void AudioPreviewEngine::pumpAudio() {
  if (!m_sink || !m_sinkIo) return;

  // Pull bounded PCM chunks from FFmpeg stdout
  if (m_proc && m_pendingPcm.size() < kMaxPendingBytes) {
    const qint64 avail = m_proc->bytesAvailable();
    if (avail > 0) {
      const qint64 want = qMin<qint64>(avail, kMaxPendingBytes - m_pendingPcm.size());
      m_pendingPcm.append(m_proc->read(want));
    }
  }

  // Feed available space in QAudioSink without blocking
  if (!m_pendingPcm.isEmpty()) {
    const qint64 freeBytes = m_sink->bytesFree();
    if (freeBytes > 0) {
      const qint64 frameBytes = qMax<qint64>(2, m_sink->format().bytesPerFrame());
      qint64 toWrite = qMin<qint64>(freeBytes, m_pendingPcm.size());
      toWrite -= (toWrite % frameBytes);
      if (toWrite > 0) {
        const qint64 written = m_sinkIo->write(m_pendingPcm.constData(), toWrite);
        if (written > 0) {
          m_pendingPcm.remove(0, static_cast<qsizetype>(written));
        }
      }
    }
  }

  if (m_eofReached && m_pendingPcm.isEmpty() &&
      (!m_proc || m_proc->bytesAvailable() == 0)) {
    if (m_sink->state() == QAudio::IdleState) {
      stop();
    }
  }
}

} // namespace FFChan
