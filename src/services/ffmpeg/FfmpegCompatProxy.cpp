#include "services/FFmpegService.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QStringList>
#include <QVariantMap>

namespace FFChan {

bool FFmpegService::needsCompatProxy(const QString &filePath, const QVariantMap &info) const {
  if (!info.value("valid").toBool())
    return false;
  const QString ext = QFileInfo(filePath).suffix().toLower();

  // Exotic / broadcast / legacy containers where Qt MediaPlayer often fails to decode or seek
  static const QStringList exoticContainers = {
      QStringLiteral("rmvb"), QStringLiteral("rm"),   QStringLiteral("mxf"), QStringLiteral("vob"),
      QStringLiteral("mts"),  QStringLiteral("m2ts"), QStringLiteral("ts"),  QStringLiteral("asf"),
      QStringLiteral("wmv"),  QStringLiteral("nut"),  QStringLiteral("y4m"), QStringLiteral("wtv"),
      QStringLiteral("dav"),  QStringLiteral("flv"),  QStringLiteral("f4v"), QStringLiteral("divx"),
      QStringLiteral("mpg"),  QStringLiteral("mpeg"), QStringLiteral("m1v"), QStringLiteral("m2v"),
      QStringLiteral("ogv"),  QStringLiteral("3gp"),  QStringLiteral("3g2"), QStringLiteral("ape"),
      QStringLiteral("wv"),   QStringLiteral("tak"),  QStringLiteral("tta"), QStringLiteral("mpc"),
      QStringLiteral("dsf"),  QStringLiteral("dff"),  QStringLiteral("amr"), QStringLiteral("dts"),
      QStringLiteral("thd"),  QStringLiteral("mlp"),  QStringLiteral("au"),  QStringLiteral("caf"),
      QStringLiteral("wma"),  QStringLiteral("ra"),   QStringLiteral("voc"), QStringLiteral("gsm"),
      QStringLiteral("ac3"),  QStringLiteral("eac3"), QStringLiteral("gif"), QStringLiteral("apv"),
      QStringLiteral("m3u"),  QStringLiteral("m3u8")};
  if (exoticContainers.contains(ext))
    return true;

  if (info.value("hasVideo").toBool()) {
    const QString vc = info.value("videoCodec").toString().toLower();
    static const QStringList universalVideoCodecs = {QStringLiteral("h264"), QStringLiteral("hevc"),
                                                     QStringLiteral("vp8"), QStringLiteral("vp9"),
                                                     QStringLiteral("av1")};
    if (!vc.isEmpty() && !universalVideoCodecs.contains(vc)) {
      return true;
    }
    const QString pf = info.value("pixFmt").toString().toLower();
    if (!pf.isEmpty() && pf != QStringLiteral("yuv420p") && pf != QStringLiteral("yuvj420p") &&
        pf != QStringLiteral("nv12") && pf != QStringLiteral("yuv420p10le")) {
      return true;
    }
  }

  if (info.value("hasAudio").toBool()) {
    const QString ac = info.value("audioCodec").toString().toLower();
    static const QStringList exoticAudioCodecs = {QStringLiteral("ac3"),
                                                  QStringLiteral("eac3"),
                                                  QStringLiteral("dts"),
                                                  QStringLiteral("truehd"),
                                                  QStringLiteral("mlp"),
                                                  QStringLiteral("wmav1"),
                                                  QStringLiteral("wmav2"),
                                                  QStringLiteral("wmapro"),
                                                  QStringLiteral("wmalossless"),
                                                  QStringLiteral("ape"),
                                                  QStringLiteral("wavpack"),
                                                  QStringLiteral("tak"),
                                                  QStringLiteral("tta"),
                                                  QStringLiteral("amr_nb"),
                                                  QStringLiteral("amr_wb"),
                                                  QStringLiteral("cook"),
                                                  QStringLiteral("sipr"),
                                                  QStringLiteral("ra_144"),
                                                  QStringLiteral("ra_288"),
                                                  QStringLiteral("dsd_lsbf"),
                                                  QStringLiteral("dsd_msbf"),
                                                  QStringLiteral("dsd_lsbf_planar"),
                                                  QStringLiteral("dsd_msbf_planar")};
    if (exoticAudioCodecs.contains(ac))
      return true;
  }

  return false;
}

void FFmpegService::cancelCompatProxy() {
  if (m_posterProc) {
    m_posterProc->disconnect(this);
    if (m_posterProc->state() != QProcess::NotRunning) {
      m_posterProc->kill();
      m_posterProc->waitForFinished(300);
    }
    m_posterProc->deleteLater();
    m_posterProc = nullptr;
  }
  if (m_proxyProc) {
    m_proxyProc->disconnect(this);
    if (m_proxyProc->state() != QProcess::NotRunning) {
      m_proxyProc->kill();
      m_proxyProc->waitForFinished(500);
    }
    m_proxyProc->deleteLater();
    m_proxyProc = nullptr;
  }
  m_proxyStdoutBuf.clear();
  m_proxyStderrBuf.clear();
  if (m_compatProxyBusy) {
    m_compatProxyBusy = false;
    emit compatProxyBusyChanged();
  }
  if (!qFuzzyIsNull(m_compatProxyProgress)) {
    m_compatProxyProgress = 0.0;
    emit compatProxyProgressChanged();
  }
}

void FFmpegService::prepareCompatProxy(const QString &filePath, const QVariantMap &info) {
  if (filePath.isEmpty() || !QFileInfo::exists(filePath))
    return;
  cancelCompatProxy();
  cleanupTempFiles();

  const qint64 pid = QCoreApplication::applicationPid();
  const bool hasVideo = info.value("hasVideo").toBool();
  const bool hasAudio = info.value("hasAudio").toBool();
  const QString vc = info.value("videoCodec").toString().toLower();
  const QString pf = info.value("pixFmt").toString().toLower();
  const QString ac = info.value("audioCodec").toString().toLower();
  m_proxyDurationSec = qMax(0.0, info.value("duration").toDouble());

  // 1. Instant poster frame (<120ms) for niche videos so user sees frame 0 immediately
  if (hasVideo) {
    const QString posterPath =
        QDir::temp().filePath(QStringLiteral("ffchan_poster_%1_%2.jpg").arg(pid).arg(++m_previewSeq));
    m_tempFiles << posterPath;
    m_posterProc = new QProcess(this);
    connect(m_posterProc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [this, posterPath](int exitCode, QProcess::ExitStatus status) {
              if (m_posterProc) {
                m_posterProc->deleteLater();
                m_posterProc = nullptr;
              }
              if (status == QProcess::NormalExit && exitCode == 0 && QFileInfo::exists(posterPath)) {
                emit compatProxyPosterReady(posterPath);
              }
            });
    m_posterProc->start(ffmpegPath(), QStringList() << QStringLiteral("-y") << QStringLiteral("-hide_banner")
                                                    << QStringLiteral("-loglevel") << QStringLiteral("error")
                                                    << QStringLiteral("-i") << filePath << QStringLiteral("-frames:v")
                                                    << QStringLiteral("1") << QStringLiteral("-vf")
                                                    << QStringLiteral("scale='min(1280,iw)':-2")
                                                    << QStringLiteral("-q:v") << QStringLiteral("4") << posterPath);
    // start() failures only emit errorOccurred(FailedToStart) and never
    // finished(); without this the poster process would leak its slot forever.
    connect(m_posterProc, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
      if (error != QProcess::FailedToStart)
        return; // finished() handles crashes
      if (m_posterProc) {
        m_posterProc->deleteLater();
        m_posterProc = nullptr;
      }
    });
  }

  // 2. Build universal seek-friendly preview proxy (fast remux if already H.264/yuv420p, else ultrafast transcode)
  const QString ext = hasVideo ? QStringLiteral("mp4") : QStringLiteral("m4a");
  const QString outPath =
      QDir::temp().filePath(QStringLiteral("ffchan_compat_%1_%2.%3").arg(pid).arg(++m_previewSeq).arg(ext));
  m_tempFiles << outPath;

  QStringList args;
  args << QStringLiteral("-y") << QStringLiteral("-hide_banner") << QStringLiteral("-loglevel")
       << QStringLiteral("error") << QStringLiteral("-progress") << QStringLiteral("pipe:1")
       << QStringLiteral("-nostats") << QStringLiteral("-i") << filePath;

  if (hasVideo) {
    const QString srcExt = QFileInfo(filePath).suffix().toLower();
    const bool canRemuxVideo = (vc == QStringLiteral("h264")) &&
                               (pf == QStringLiteral("yuv420p") || pf == QStringLiteral("yuvj420p")) &&
                               srcExt != QStringLiteral("gif");
    if (canRemuxVideo) {
      args << QStringLiteral("-c:v") << QStringLiteral("copy");
    } else {
      args << QStringLiteral("-c:v") << QStringLiteral("libx264") << QStringLiteral("-preset")
           << QStringLiteral("ultrafast") << QStringLiteral("-crf") << QStringLiteral("26")
           << QStringLiteral("-pix_fmt") << QStringLiteral("yuv420p") << QStringLiteral("-vf")
           << QStringLiteral("scale='max(2,min(960,trunc(iw/2)*2))':-2:flags=bilinear");
    }
  } else {
    args << QStringLiteral("-vn");
  }

  if (hasAudio) {
    if (ac == QStringLiteral("aac") || ac == QStringLiteral("mp3")) {
      args << QStringLiteral("-c:a") << QStringLiteral("copy");
    } else {
      args << QStringLiteral("-c:a") << QStringLiteral("aac") << QStringLiteral("-b:a") << QStringLiteral("128k");
    }
  } else {
    args << QStringLiteral("-an");
  }

  args << QStringLiteral("-movflags") << QStringLiteral("+faststart") << outPath;

  m_compatProxyBusy = true;
  m_compatProxyProgress = 0.0;
  m_proxyStdoutBuf.clear();
  m_proxyStderrBuf.clear();
  emit compatProxyBusyChanged();
  emit compatProxyProgressChanged();

  m_proxyProc = new QProcess(this);
  connect(m_proxyProc, &QProcess::readyReadStandardOutput, this, [this]() {
    if (!m_proxyProc)
      return;
    m_proxyStdoutBuf += QString::fromUtf8(m_proxyProc->readAllStandardOutput());
    int idx = -1;
    while ((idx = m_proxyStdoutBuf.indexOf('\n')) != -1) {
      const QString line = m_proxyStdoutBuf.left(idx).trimmed();
      m_proxyStdoutBuf.remove(0, idx + 1);
      if (line.startsWith(QStringLiteral("out_time_us=")) && m_proxyDurationSec > 0.0) {
        bool ok = false;
        const qint64 us = line.mid(12).toLongLong(&ok);
        if (ok && us >= 0) {
          const double p = qBound(0.0, static_cast<double>(us) / (m_proxyDurationSec * 1000000.0), 0.99);
          if (p > m_compatProxyProgress + 0.005) {
            m_compatProxyProgress = p;
            emit compatProxyProgressChanged();
          }
        }
      }
    }
  });
  // Drain stderr while the proxy runs: a corrupt/truncated source can flood
  // `-loglevel error` output, and leaving it buffered in QProcess would grow
  // without bound while hiding the reason from the failure signal.
  connect(m_proxyProc, &QProcess::readyReadStandardError, this, [this]() {
    if (!m_proxyProc)
      return;
    m_proxyStderrBuf += QString::fromUtf8(m_proxyProc->readAllStandardError());
    if (m_proxyStderrBuf.size() > 4096)
      m_proxyStderrBuf = m_proxyStderrBuf.right(4096);
  });
  connect(m_proxyProc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
          [this, outPath](int exitCode, QProcess::ExitStatus status) {
            QString err = m_proxyStderrBuf.trimmed();
            if (m_proxyProc) {
              err += QString::fromUtf8(m_proxyProc->readAllStandardError()).trimmed();
              m_proxyProc->deleteLater();
              m_proxyProc = nullptr;
            }
            m_proxyStderrBuf.clear();
            m_compatProxyBusy = false;
            const bool ok = (status == QProcess::NormalExit && exitCode == 0 && QFileInfo::exists(outPath));
            m_compatProxyProgress = ok ? 1.0 : 0.0;
            emit compatProxyProgressChanged();
            emit compatProxyBusyChanged();
            if (ok) {
              emit compatProxyReady(outPath, true, QString());
            } else {
              QFile::remove(outPath);
              emit compatProxyReady(QString(), false,
                                    err.isEmpty() ? QStringLiteral("Compat preview generation failed") : err);
            }
          });
  // FailedToStart never emits finished(), which used to leave m_compatProxyBusy
  // stuck at true forever (endless spinner, no error).  Handle it explicitly.
  connect(m_proxyProc, &QProcess::errorOccurred, this, [this, outPath](QProcess::ProcessError error) {
    if (error != QProcess::FailedToStart)
      return; // crashes are followed by finished()
    QString reason = m_proxyProc ? m_proxyProc->errorString() : QString();
    if (m_proxyProc) {
      m_proxyProc->deleteLater();
      m_proxyProc = nullptr;
    }
    m_proxyStdoutBuf.clear();
    m_proxyStderrBuf.clear();
    QFile::remove(outPath);
    m_compatProxyBusy = false;
    m_compatProxyProgress = 0.0;
    emit compatProxyProgressChanged();
    emit compatProxyBusyChanged();
    if (reason.trimmed().isEmpty())
      reason = QStringLiteral("compat proxy could not start");
    emit compatProxyReady(QString(), false, reason.trimmed());
  });
  m_proxyProc->start(ffmpegPath(), args);
}

} // namespace FFChan
