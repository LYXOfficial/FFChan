#include "services/AudioPreviewEngine.h"

#include <QAudioDevice>
#include <QAudioFormat>
#include <QMediaDevices>
#include <QSysInfo>
#include <QtMath>

namespace FFChan {

namespace {

constexpr int kSampleRate = 48000;
constexpr int kChannels = 2;
constexpr int kStallTimeoutMs = 5000;

// FFmpeg raw-PCM output matching a Qt sample format.  FFmpeg only has explicit
// little/big-endian names, so pick by platform byte order.
QString ffmpegSampleFormat(QAudioFormat::SampleFormat format) {
  const bool bigEndian = QSysInfo::ByteOrder == QSysInfo::BigEndian;
  switch (format) {
  case QAudioFormat::UInt8:
    return QStringLiteral("u8");
  case QAudioFormat::Int16:
    return bigEndian ? QStringLiteral("s16be") : QStringLiteral("s16le");
  case QAudioFormat::Int32:
    return bigEndian ? QStringLiteral("s32be") : QStringLiteral("s32le");
  case QAudioFormat::Float:
    return bigEndian ? QStringLiteral("f32be") : QStringLiteral("f32le");
  default:
    return {};
  }
}

int bytesPerSecondFor(const QAudioFormat &format) {
  const int frameBytes = qMax(1, format.bytesPerFrame());
  return qMax(1, format.sampleRate()) * frameBytes;
}

QString sinkErrorName(QAudio::Error error) {
  switch (error) {
  case QAudio::OpenError:
    return QStringLiteral("open");
  case QAudio::IOError:
    return QStringLiteral("io");
  case QAudio::FatalError:
    return QStringLiteral("fatal");
  default:
    break;
  }
  return QStringLiteral("unknown");
}

} // namespace

AudioPreviewEngine::AudioPreviewEngine(QObject *parent) : QObject(parent) {
  m_pumpTimer.setInterval(15);
  m_pumpTimer.setTimerType(Qt::PreciseTimer);
  connect(&m_pumpTimer, &QTimer::timeout, this, &AudioPreviewEngine::pumpAudio);
}

AudioPreviewEngine::~AudioPreviewEngine() { stop(); }

void AudioPreviewEngine::setActive(bool active) {
  if (m_active == active)
    return;
  m_active = active;
  emit activeChanged();
}

void AudioPreviewEngine::cleanupResources() {
  m_stopping = true;
  m_pumpTimer.stop();
  m_pendingPcm.clear();
  m_eofReached = false;
  m_writtenTotal = 0;
  m_lastWritten = 0;
  m_stallMs = 0;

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
  m_stopping = false;
}

void AudioPreviewEngine::fail(const QString &message) {
  cleanupResources();
  setActive(false);
  emit errorOccurred(message);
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

bool AudioPreviewEngine::configureFormat(const QAudioDevice &device, QAudioFormat *format) const {
  if (!format || device.isNull())
    return false;

  // 1) Preferred pipeline format: 48 kHz / stereo / Int16, which is what the
  //    FFmpeg mixer graph is tuned for.
  QAudioFormat mixFormat;
  mixFormat.setSampleRate(kSampleRate);
  mixFormat.setChannelCount(kChannels);
  mixFormat.setSampleFormat(QAudioFormat::Int16);
  if (device.isFormatSupported(mixFormat) && !ffmpegSampleFormat(mixFormat.sampleFormat()).isEmpty()) {
    *format = mixFormat;
    return true;
  }

  // 2) Device-preferred geometry/format.  The old code took preferredFormat()
  //    and then forced Int16 on it without re-validating, which produced an
  //    unsupported format and a silent QAudioSink::start() failure.
  const QAudioFormat preferred = device.preferredFormat();
  const bool preferredUsable = preferred.isValid() && preferred.sampleFormat() != QAudioFormat::Unknown &&
                               preferred.sampleRate() > 0 && preferred.channelCount() > 0;
  if (preferredUsable && device.isFormatSupported(preferred) &&
      !ffmpegSampleFormat(preferred.sampleFormat()).isEmpty()) {
    *format = preferred;
    return true;
  }

  // 3) Systematic fallback: keep the device's geometry, try every sample format
  //    FFmpeg can emit.
  if (preferredUsable) {
    for (const QAudioFormat::SampleFormat sampleFormat :
         {preferred.sampleFormat(), QAudioFormat::Int16, QAudioFormat::Int32, QAudioFormat::Float,
          QAudioFormat::UInt8}) {
      if (sampleFormat == QAudioFormat::Unknown)
        continue;
      QAudioFormat fallback = preferred;
      fallback.setSampleFormat(sampleFormat);
      if (device.isFormatSupported(fallback) && !ffmpegSampleFormat(fallback.sampleFormat()).isEmpty()) {
        *format = fallback;
        return true;
      }
    }
  }

  // 4) Last resort: keep 48 kHz stereo, try the remaining sample formats.
  for (const QAudioFormat::SampleFormat sampleFormat :
       {QAudioFormat::Int32, QAudioFormat::Float, QAudioFormat::UInt8}) {
    QAudioFormat fallback = mixFormat;
    fallback.setSampleFormat(sampleFormat);
    if (device.isFormatSupported(fallback) && !ffmpegSampleFormat(fallback.sampleFormat()).isEmpty()) {
      *format = fallback;
      return true;
    }
  }
  return false;
}

void AudioPreviewEngine::start(const QString &ffmpegBin, const QString &inputPath, const QStringList &audioFilters,
                               double startSec, double volume, double audioSpeed) {
  cleanupResources();
  m_volume = qBound(0.0, volume, 1.0);
  setActive(false);

  if (ffmpegBin.isEmpty() || inputPath.isEmpty()) {
    emit errorOccurred(QStringLiteral("live mix needs an FFmpeg binary and an input file"));
    return;
  }

  const QAudioDevice dev = QMediaDevices::defaultAudioOutput();
  if (dev.isNull()) {
    emit errorOccurred(QStringLiteral("no audio output device"));
    return;
  }

  if (!configureFormat(dev, &m_format)) {
    emit errorOccurred(QStringLiteral("audio output device has no supported PCM format"));
    return;
  }

  const QString sampleFormat = ffmpegSampleFormat(m_format.sampleFormat());
  if (sampleFormat.isEmpty() || m_format.sampleRate() <= 0 || m_format.channelCount() <= 0) {
    emit errorOccurred(QStringLiteral("audio output device has no supported PCM format"));
    return;
  }

  m_sink = new QAudioSink(dev, m_format, this);
  m_sink->setBufferSize(qMax(4096, bytesPerSecondFor(m_format) / 5)); // ~200 ms ring
  m_sink->setVolume(static_cast<qreal>(m_volume));
  connect(m_sink, &QAudioSink::stateChanged, this, &AudioPreviewEngine::handleSinkStateChanged);
  m_sinkIo = m_sink->start();
  if (!m_sinkIo) {
    // start() returning null is the only signal for an unusable device; the
    // old code just went quiet here.
    const QString reason = QStringLiteral("audio output could not start (%1)")
                               .arg(sinkErrorName(m_sink ? m_sink->error() : QAudio::FatalError));
    cleanupResources();
    setActive(false);
    emit errorOccurred(reason);
    return;
  }

  QStringList args;
  args << QStringLiteral("-hide_banner") << QStringLiteral("-loglevel") << QStringLiteral("error");
  // -re throttles input reading to 1.0x real-time, which starves >1x speed
  // filters and drifts <1x filters; when speed != 1.0 let QAudioSink + pipe
  // backpressure pace the already speed-adjusted PCM stream naturally.
  if (qAbs(audioSpeed - 1.0) <= 0.001) {
    args << QStringLiteral("-re");
  }
  if (startSec > 0.01) {
    args << QStringLiteral("-ss") << QString::number(startSec, 'f', 3);
  }
  args << QStringLiteral("-i") << inputPath << QStringLiteral("-vn");
  if (!audioFilters.isEmpty()) {
    args << QStringLiteral("-af") << audioFilters.join(',');
  }
  args << QStringLiteral("-f") << sampleFormat << QStringLiteral("-ar") << QString::number(m_format.sampleRate())
       << QStringLiteral("-ac") << QString::number(m_format.channelCount()) << QStringLiteral("pipe:1");

  m_proc = new QProcess(this);
  connect(m_proc, &QProcess::readyReadStandardOutput, this, &AudioPreviewEngine::pumpAudio);
  connect(m_proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
          [this](int exitCode, QProcess::ExitStatus status) {
            m_eofReached = true;
            if (status != QProcess::NormalExit || exitCode != 0) {
              const QString err = m_proc ? QString::fromUtf8(m_proc->readAllStandardError()).trimmed() : QString();
              if (!err.isEmpty()) {
                emit errorOccurred(err);
              }
            }
            pumpAudio();
          });
  connect(m_proc, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
    m_eofReached = true;
    if (error == QProcess::FailedToStart) {
      // No finished() will follow: tear down and tell the UI instead of
      // spinning the 15 ms pump timer against a dead pipeline.
      const QString reason = m_proc ? m_proc->errorString() : QString();
      fail(reason.trimmed().isEmpty() ? QStringLiteral("FFmpeg could not start for live mix") : reason.trimmed());
      return;
    }
    pumpAudio();
  });

  m_proc->start(ffmpegBin, args);
  m_writtenTotal = 0;
  m_lastWritten = 0;
  m_stallMs = 0;
  m_stallTimer.start();
  setActive(true);
  m_pumpTimer.start();
}

void AudioPreviewEngine::handleSinkStateChanged(QAudio::State state) {
  if (state != QAudio::StoppedState || !m_active || m_stopping)
    return;
  // A Stopped sink means the device was removed/suspended or the backend hit
  // an error.  Keeping m_active true left the mixer indicator stuck and the
  // 15 ms pump timer spinning forever on a sink that never accepts bytes.
  const QAudio::Error error = m_sink ? m_sink->error() : QAudio::NoError;
  if (error == QAudio::NoError && m_eofReached) {
    stop(); // normal end of the stream
    return;
  }
  fail(QStringLiteral("audio output stopped (%1)").arg(sinkErrorName(error)));
}

void AudioPreviewEngine::pumpAudio() {
  if (!m_sink || !m_sinkIo)
    return;

  const int maxPending = qMax(4096, bytesPerSecondFor(m_format) / 2);

  // Pull bounded PCM chunks from FFmpeg stdout
  if (m_proc && m_pendingPcm.size() < maxPending) {
    const qint64 avail = m_proc->bytesAvailable();
    if (avail > 0) {
      const qint64 want = qMin<qint64>(avail, maxPending - m_pendingPcm.size());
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
          m_writtenTotal += written;
        }
      }
    }
  }

  if (m_eofReached && m_pendingPcm.isEmpty() && (!m_proc || m_proc->bytesAvailable() == 0)) {
    if (m_sink->state() == QAudio::IdleState) {
      stop();
    }
    return;
  }

  // Watchdog: a suspended/removed device stops draining bytesFree(), which
  // would otherwise leave the pump timer running forever without progress.
  if (m_stallTimer.elapsed() >= 1000) {
    m_stallTimer.restart();
    const bool progressed = m_writtenTotal != m_lastWritten;
    m_lastWritten = m_writtenTotal;
    if (!progressed && !m_pendingPcm.isEmpty() && !m_eofReached) {
      m_stallMs += 1000;
      if (m_stallMs >= kStallTimeoutMs) {
        fail(QStringLiteral("audio output stalled"));
      }
    } else {
      m_stallMs = 0;
    }
  }
}

} // namespace FFChan
