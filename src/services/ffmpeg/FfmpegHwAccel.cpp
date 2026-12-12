#include "services/FFmpegService.h"
#include "app/Settings.h"
#include "services/ffmpeg/FfmpegUtils.h"

#include <QHash>
#include <QStringList>
#include <QVariantList>

namespace FFChan {

using namespace ffmpeg;

QVariantList FFmpegService::hwAccelModes() const {
  QVariantList list;
  // Every option carries both the English fallback label and the i18n key the
  // QML shells translate (settings.hwApi.*). Doing it here keeps a single
  // source of truth: a UI that forgets the key map still shows a translated
  // option instead of the raw English fallback.
  const auto option = [](const QString &id, const QString &label, const QString &key) {
    QVariantMap m;
    m[QStringLiteral("id")] = id;
    m[QStringLiteral("label")] = label;
    m[QStringLiteral("labelKey")] = key;
    m[QStringLiteral("uncommon")] = false;
    return m;
  };
  list << option(QStringLiteral("auto"), QStringLiteral("Auto · best available hardware API"),
                 QStringLiteral("settings.hwApi.auto"));
  for (const QString &api : m_availableHwApis) {
    const QString key = QStringLiteral("settings.hwApi.") + api;
    if (api == "vaapi")
      list << option(QStringLiteral("vaapi"), QStringLiteral("VA-API · AMD / Intel"), key);
    else if (api == "amf")
      list << option(QStringLiteral("amf"), QStringLiteral("AMD AMF"), key);
    else if (api == "cuda")
      list << option(QStringLiteral("cuda"), QStringLiteral("NVIDIA CUDA / NVENC"), key);
    else if (api == "qsv")
      list << option(QStringLiteral("qsv"), QStringLiteral("Intel QuickSync · QSV"), key);
    else if (api == "d3d11va")
      list << option(QStringLiteral("d3d11va"), QStringLiteral("Direct3D 11 · Windows"), key);
    else if (api == "mf")
      list << option(QStringLiteral("mf"), QStringLiteral("Media Foundation · Windows"), key);
    else if (api == "videotoolbox")
      list << option(QStringLiteral("videotoolbox"), QStringLiteral("Apple VideoToolbox"), key);
  }
  return list;
}

QString FFmpegService::hwDecoderLabel(const QString &decoderId) const {
  const qsizetype sep = decoderId.lastIndexOf(QLatin1Char('_'));
  if (sep <= 0)
    return decoderId;
  const QString codec = decoderId.left(sep);
  const QString api = decoderId.mid(sep + 1);
  static const QHash<QString, QString> names{
      {QStringLiteral("h264"), QStringLiteral("H.264")},
      {QStringLiteral("hevc"), QStringLiteral("H.265 / HEVC")},
      {QStringLiteral("av1"), QStringLiteral("AV1")},
      {QStringLiteral("vp8"), QStringLiteral("VP8")},
      {QStringLiteral("vp9"), QStringLiteral("VP9")},
      {QStringLiteral("mjpeg"), QStringLiteral("MJPEG")},
      {QStringLiteral("mpeg1"), QStringLiteral("MPEG-1")},
      {QStringLiteral("mpeg2"), QStringLiteral("MPEG-2")},
      {QStringLiteral("mpeg4"), QStringLiteral("MPEG-4")},
      {QStringLiteral("vc1"), QStringLiteral("VC-1")},
      {QStringLiteral("wvc1"), QStringLiteral("VC-1 (WVC1)")},
      {QStringLiteral("wvc"), QStringLiteral("VC-1 (WVC1)")},
      {QStringLiteral("h263"), QStringLiteral("H.263")},
  };
  const QString display = names.value(codec, codec.toUpper());
  return display + QStringLiteral(" · ") + api;
}

QString FFmpegService::activeHwApi() const {
  QString pref = getSetting("ffmpeg/hwaccel", "auto");
  // "none" is an explicit opt-out, not "unset": it must disable hardware
  // encoding entirely instead of falling through to the auto priority list.
  if (pref == QStringLiteral("none"))
    return QString();
  if (!pref.isEmpty() && pref != "auto" && m_availableHwApis.contains(pref)) {
    return pref;
  }
  // Auto-select best working API on this machine
  static const QStringList priority = {
      QStringLiteral("vaapi"),        QStringLiteral("amf"),    QStringLiteral("cuda"),       QStringLiteral("qsv"),
      QStringLiteral("videotoolbox"), QStringLiteral("d3d11va"), QStringLiteral("mf"),        QStringLiteral("vulkan")};
  for (const QString &api : priority) {
    if (m_availableHwApis.contains(api))
      return api;
  }
  return QString();
}

void FFmpegService::applyPlaybackHwDecode(bool enable) {
  if (!enable || !hwAccelAvailable()) {
    // Passing a non-matching token instructs Qt 6's FFmpeg backend to decode in software.
    qputenv("QT_FFMPEG_DECODING_HW_DEVICE_TYPES", "none");
    return;
  }
  const QString api = activeHwApi();
#if defined(Q_OS_WIN)
  if (api == QLatin1String("amf") || api == QLatin1String("mf")) {
    // MediaFoundation is encode-only for us; decode still goes through D3D11.
    qputenv("QT_FFMPEG_DECODING_HW_DEVICE_TYPES", "d3d11va,dxva2");
    return;
  }
#endif
  if (api == QLatin1String("vaapi") || api == QLatin1String("cuda") || api == QLatin1String("qsv") ||
      api == QLatin1String("d3d11va") || api == QLatin1String("videotoolbox") || api == QLatin1String("vulkan")) {
    qputenv("QT_FFMPEG_DECODING_HW_DEVICE_TYPES", api.toUtf8());
  } else {
    qunsetenv("QT_FFMPEG_DECODING_HW_DEVICE_TYPES");
  }
}

QString FFmpegService::resolveHwEncoder(const QString &videoCodec, const QString &apiOverride) const {
  if (videoCodec.isEmpty() || videoCodec == "none" || videoCodec == "copy")
    return videoCodec;
  const QString api = apiOverride.isEmpty() ? activeHwApi() : apiOverride;
  if (api.isEmpty())
    return videoCodec;

  QString family;
  if (videoCodec == "libx264" || videoCodec == "h264")
    family = QStringLiteral("h264");
  else if (videoCodec == "libx265" || videoCodec == "hevc")
    family = QStringLiteral("hevc");
  else if (videoCodec == "libsvtav1" || videoCodec == "libaom-av1" || videoCodec == "av1")
    family = QStringLiteral("av1");
  else if (videoCodec == "libvpx-vp9" || videoCodec == "vp9")
    family = QStringLiteral("vp9");
  else
    return videoCodec;

  QStringList suffixes;
  if (api == "vaapi")
    suffixes << QStringLiteral("_vaapi");
  else if (api == "amf")
    suffixes << QStringLiteral("_amf");
  else if (api == "cuda")
    suffixes << QStringLiteral("_nvenc");
  else if (api == "qsv")
    suffixes << QStringLiteral("_qsv");
  else if (api == "mf")
    suffixes << QStringLiteral("_mf");
  else if (api == "videotoolbox")
    suffixes << QStringLiteral("_videotoolbox");
  else if (api == "d3d11va")
    suffixes << QStringLiteral("_nvenc") << QStringLiteral("_amf") << QStringLiteral("_qsv");
  else
    return videoCodec;

  for (const QString &suf : suffixes) {
    const QString candidate = family + suf;
    if (m_hwEncoders.contains(candidate)) {
      return candidate;
    }
  }
  return videoCodec;
}

} // namespace FFChan
