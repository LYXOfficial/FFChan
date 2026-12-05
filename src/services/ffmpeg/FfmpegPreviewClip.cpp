#include "services/FFmpegService.h"
#include "services/ffmpeg/FfmpegUtils.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QStringList>
#include <QVariantMap>

namespace FFChan {

void FFmpegService::cancelPreview() {
  if (m_previewProc) {
    m_previewProc->disconnect(this);
    if (m_previewProc->state() != QProcess::NotRunning) {
      m_previewProc->kill();
      m_previewProc->waitForFinished(500);
    }
    m_previewProc->deleteLater();
    m_previewProc = nullptr;
  }
  m_previewStderrBuf.clear();
  if (m_previewBusy) {
    m_previewBusy = false;
    emit previewBusyChanged();
  }
}

void FFmpegService::renderPreviewClip(const QVariantMap &opts) {
  const QString inputPath = opts.value("inputPath").toString();
  if (inputPath.isEmpty() || !QFileInfo::exists(inputPath))
    return;

  cancelPreview();
  cleanupTempFiles();

  const bool audioOnlyPreview = opts.value("audioOnlyPreview", false).toBool();
  const bool hasVideo = !audioOnlyPreview && opts.value("hasVideo", true).toBool();
  const bool hasAudio = opts.value("hasAudio", true).toBool();
  const double startSec = qMax(0.0, opts.value("previewStartSec", 0.0).toDouble());
  const double durSec = qBound(1.0, opts.value("previewDurationSec", 8.0).toDouble(), 15.0);

  const QString ext = hasVideo ? QStringLiteral("mp4") : QStringLiteral("wav");
  const QString outPath = QDir::temp().filePath(
      QStringLiteral("ffchan_preview_%1_%2.%3").arg(QCoreApplication::applicationPid()).arg(++m_previewSeq).arg(ext));
  m_tempFiles << outPath;

  const double videoSpeed = ffmpeg::resolvedSpeedFactor(opts.value("videoSpeed", 1.0));
  const double audioSpeed = ffmpeg::resolvedSpeedFactor(opts.value("audioSpeed", 1.0));
  const bool hasInputSpeedTrim = ffmpeg::hasSpeedChange(videoSpeed) || ffmpeg::hasSpeedChange(audioSpeed);

  QStringList args;
  args << QStringLiteral("-y") << QStringLiteral("-hide_banner") << QStringLiteral("-loglevel")
       << QStringLiteral("error");
  if (startSec > 0.0) {
    args << QStringLiteral("-ss") << QString::number(startSec, 'f', 3);
  }
  if (hasInputSpeedTrim) {
    args << QStringLiteral("-t") << QString::number(durSec, 'f', 2);
  }
  args << QStringLiteral("-i") << inputPath;
  if (!hasInputSpeedTrim) {
    args << QStringLiteral("-t") << QString::number(durSec, 'f', 2);
  }

  if (hasVideo) {
    args << QStringLiteral("-c:v") << QStringLiteral("libx264") << QStringLiteral("-preset")
         << QStringLiteral("ultrafast") << QStringLiteral("-crf") << QStringLiteral("26") << QStringLiteral("-pix_fmt")
         << QStringLiteral("yuv420p");
    const QStringList vfilters = buildVideoFilters(opts, true, false);
    if (!vfilters.isEmpty()) {
      args << QStringLiteral("-vf") << vfilters.join(',');
    }
  } else {
    args << QStringLiteral("-vn");
  }

  if (hasAudio) {
    args << QStringLiteral("-c:a") << (hasVideo ? QStringLiteral("aac") : QStringLiteral("pcm_s16le"));
    if (hasVideo)
      args << QStringLiteral("-b:a") << QStringLiteral("160k");
    const QStringList afilters = buildAudioFilters(opts, true);
    if (!afilters.isEmpty()) {
      args << QStringLiteral("-af") << afilters.join(',');
    }
  } else {
    args << QStringLiteral("-an");
  }

  if (hasVideo) {
    args << QStringLiteral("-movflags") << QStringLiteral("+faststart");
  }
  args << outPath;

  m_previewBusy = true;
  m_previewStderrBuf.clear();
  emit previewBusyChanged();

  m_previewProc = new QProcess(this);
  connect(m_previewProc, &QProcess::readyReadStandardError, this, [this]() {
    if (!m_previewProc)
      return;
    m_previewStderrBuf += QString::fromUtf8(m_previewProc->readAllStandardError());
    if (m_previewStderrBuf.size() > 4096)
      m_previewStderrBuf = m_previewStderrBuf.right(4096);
  });
  connect(m_previewProc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
          [this, outPath](int exitCode, QProcess::ExitStatus status) {
            QString err = m_previewStderrBuf.trimmed();
            if (m_previewProc) {
              err += QString::fromUtf8(m_previewProc->readAllStandardError()).trimmed();
              m_previewProc->deleteLater();
              m_previewProc = nullptr;
            }
            m_previewStderrBuf.clear();
            m_previewBusy = false;
            emit previewBusyChanged();
            const bool ok = (status == QProcess::NormalExit && exitCode == 0 && QFileInfo::exists(outPath));
            if (ok) {
              emit previewReady(outPath, true, QString());
            } else {
              QFile::remove(outPath);
              emit previewReady(QString(), false, err.isEmpty() ? QStringLiteral("Preview render failed") : err);
            }
          });
  // Same FailedToStart trap as the proxy: no finished() signal, so busy would
  // latch forever and the UI would never learn why the preview is missing.
  connect(m_previewProc, &QProcess::errorOccurred, this, [this, outPath](QProcess::ProcessError error) {
    if (error != QProcess::FailedToStart)
      return; // crashes are followed by finished()
    QString reason = m_previewProc ? m_previewProc->errorString() : QString();
    if (m_previewProc) {
      m_previewProc->deleteLater();
      m_previewProc = nullptr;
    }
    m_previewStderrBuf.clear();
    QFile::remove(outPath);
    m_previewBusy = false;
    emit previewBusyChanged();
    if (reason.trimmed().isEmpty())
      reason = QStringLiteral("preview could not start");
    emit previewReady(QString(), false, reason.trimmed());
  });
  m_previewProc->start(ffmpegPath(), args);
}

} // namespace FFChan
