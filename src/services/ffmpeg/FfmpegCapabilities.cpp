#include "services/FFmpegService.h"
#include "services/ffmpeg/FfmpegSubtitleStyle.h"
#include "services/ffmpeg/FfmpegUtils.h"

#include <QSet>
#include <QStringList>
#include <QThread>
#include <QVariantList>

namespace FFChan {

using namespace ffmpeg;

QStringList FFmpegService::availableContainers() const {
  QStringList list = {
      // Video containers (ordered by everyday popularity: mainstream -> broadcast/niche)
      QStringLiteral("mp4"), QStringLiteral("mkv"), QStringLiteral("mov"), QStringLiteral("webm"),
      QStringLiteral("avi"), QStringLiteral("flv"), QStringLiteral("ts"), QStringLiteral("m4v"), QStringLiteral("wmv"),
      QStringLiteral("mpg"), QStringLiteral("3gp"), QStringLiteral("ogv"), QStringLiteral("vob"), QStringLiteral("asf"),
      QStringLiteral("mxf"), QStringLiteral("f4v"), QStringLiteral("nut"), QStringLiteral("rm"), QStringLiteral("rmvb"),
      QStringLiteral("amv"), QStringLiteral("m1v"), QStringLiteral("m3u8"), QStringLiteral("m3u"),
      // Audio containers (ordered by everyday popularity: mainstream -> lossless/niche)
      QStringLiteral("mp3"), QStringLiteral("m4a"), QStringLiteral("flac"), QStringLiteral("wav"),
      QStringLiteral("opus"), QStringLiteral("aac"), QStringLiteral("ogg"), QStringLiteral("ac3"),
      QStringLiteral("aiff"), QStringLiteral("wma"), QStringLiteral("mka"), QStringLiteral("wv"), QStringLiteral("caf"),
      QStringLiteral("amr"), QStringLiteral("au"), QStringLiteral("mp2"), QStringLiteral("spx"), QStringLiteral("dts")};

  // Do not advertise output containers we cannot encode. AMR is hidden on
  // distro FFmpeg builds without libopencore_amrnb (e.g. Ubuntu 24.04); APV
  // raw output only appears when a working apv_vulkan encoder was probed.
  if (!m_availableEncoders.contains(QStringLiteral("libopencore_amrnb"))) {
    list.removeAll(QStringLiteral("amr"));
  }
  if (m_apvOutputAvailable)
    list << QStringLiteral("apv");
  return list;
}

bool FFmpegService::softSubtitleSupported(const QString &container) const {
  return !softSubtitleCodecFor(container).isEmpty();
}

bool FFmpegService::isUncommonContainer(const QString &container) const {
  static const QSet<QString> uncommon{
      QStringLiteral("rm"),   QStringLiteral("rmvb"), QStringLiteral("amv"), QStringLiteral("m1v"),
      QStringLiteral("mp2"),  QStringLiteral("spx"),  QStringLiteral("dts"), QStringLiteral("nut"),
      QStringLiteral("f4v"),  QStringLiteral("ogv"),  QStringLiteral("vob"), QStringLiteral("mxf"),
      QStringLiteral("au"),   QStringLiteral("caf"),  QStringLiteral("wv"),  QStringLiteral("amr"),
      QStringLiteral("wmv"),  QStringLiteral("asf"),  QStringLiteral("wma"), QStringLiteral("ac3"),
      QStringLiteral("aiff"), QStringLiteral("mka"),  QStringLiteral("flv"), QStringLiteral("m4v"),
      QStringLiteral("3gp"),  QStringLiteral("apv")};
  return uncommon.contains(container.trimmed().toLower());
}

bool FFmpegService::isAudioOnlyContainer(const QString &container) const {
  static const QStringList audioOnly = {QStringLiteral("mp3"),  QStringLiteral("mp2"), QStringLiteral("m4a"),
                                        QStringLiteral("flac"), QStringLiteral("wav"), QStringLiteral("ogg"),
                                        QStringLiteral("opus"), QStringLiteral("aac"), QStringLiteral("ac3"),
                                        QStringLiteral("aiff"), QStringLiteral("wma"), QStringLiteral("amr"),
                                        QStringLiteral("wv"),   QStringLiteral("mka"), QStringLiteral("caf"),
                                        QStringLiteral("au"),   QStringLiteral("spx"), QStringLiteral("dts")};
  return audioOnly.contains(container.toLower());
}

QVariantList FFmpegService::filterAvailableCodecs(const QVariantList &list) const {
  QVariantList out;
  out.reserve(list.size());
  const bool probeSucceeded = !m_availableEncoders.isEmpty();
  // An empty encoder cache means the capability probe never ran or failed.
  // Falling back to "everything is allowed" contradicted the rule that the UI
  // must never advertise an encoder the local FFmpeg did not compile in, so
  // only container-neutral choices (copy / no stream) survive in that state.
  for (const QVariant &item : list) {
    const QString id = item.toMap().value(QStringLiteral("id")).toString();
    // Container-neutral choices are always safe; real encoders need a
    // successful capability probe first.
    if (id.isEmpty() || id == QStringLiteral("copy") || id == QStringLiteral("none") ||
        (probeSucceeded && m_availableEncoders.contains(id))) {
      out << item;
    }
  }
  return out;
}

int FFmpegService::cpuCoreCount() const { return qMax(1, QThread::idealThreadCount()); }

QVariantList FFmpegService::scalingAlgorithms() const {
  return {makeOption("lanczos", "Lanczos · sharp"),
          makeOption("bicubic", "Bicubic · cubic"),
          makeOption("bilinear", "Bilinear · linear"),
          makeOption("single_pixel", "Point sample · single pixel"),
          makeOption("box_average", "Box average · block mean"),
          makeOption("neighbor", "Nearest · crisp pixels"),
          makeOption("spline", "Spline · spline"),
          makeOption("area", "Area · anti-aliased")};
}

} // namespace FFChan
