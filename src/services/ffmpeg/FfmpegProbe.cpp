#include "services/FFmpegService.h"
#include "services/ffmpeg/FfmpegUtils.h"

#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QVariantMap>

namespace FFChan {

using namespace ffmpeg;

bool FFmpegService::isImageFile(const QString &filePath) const {
  static const QStringList imageExts = {
      QStringLiteral("png"),  QStringLiteral("jpg"),  QStringLiteral("jpeg"), QStringLiteral("jfif"),
      QStringLiteral("webp"), QStringLiteral("avif"), QStringLiteral("gif"),  QStringLiteral("bmp"),
      QStringLiteral("ico"),  QStringLiteral("tiff"), QStringLiteral("tif"),  QStringLiteral("tga"),
      QStringLiteral("ppm"),  QStringLiteral("pgm"),  QStringLiteral("pbm"),  QStringLiteral("pnm"),
      QStringLiteral("jp2"),  QStringLiteral("j2k"),  QStringLiteral("qoi"),  QStringLiteral("hdr"),
      QStringLiteral("exr"),  QStringLiteral("heic"), QStringLiteral("heif"), QStringLiteral("hif"),
      QStringLiteral("livp"), QStringLiteral("pvt"),  QStringLiteral("svg"),  QStringLiteral("dds"),
      QStringLiteral("pcx"),  QStringLiteral("xbm"),  QStringLiteral("xpm")};
  return imageExts.contains(QFileInfo(filePath).suffix().toLower());
}

bool FFmpegService::isDocumentFile(const QString &filePath) const {
  static const QStringList docExts = {
      QStringLiteral("pdf"),  QStringLiteral("doc"),  QStringLiteral("docx"),     QStringLiteral("docm"),
      QStringLiteral("dotx"), QStringLiteral("dotm"), QStringLiteral("dot"),      QStringLiteral("wps"),
      QStringLiteral("wpt"),  QStringLiteral("ofd"),  QStringLiteral("odt"),      QStringLiteral("ott"),
      QStringLiteral("fodt"), QStringLiteral("rtf"),  QStringLiteral("ppt"),      QStringLiteral("pptx"),
      QStringLiteral("pptm"), QStringLiteral("ppsx"), QStringLiteral("ppsm"),     QStringLiteral("pps"),
      QStringLiteral("potx"), QStringLiteral("potm"), QStringLiteral("pot"),      QStringLiteral("ppam"),
      QStringLiteral("sldx"), QStringLiteral("sldm"), QStringLiteral("odp"),      QStringLiteral("otp"),
      QStringLiteral("fodp"), QStringLiteral("dps"),  QStringLiteral("dpt"),      QStringLiteral("xls"),
      QStringLiteral("xlsx"), QStringLiteral("xlsm"), QStringLiteral("xlsb"),     QStringLiteral("xltx"),
      QStringLiteral("xltm"), QStringLiteral("xlam"), QStringLiteral("xlt"),      QStringLiteral("ods"),
      QStringLiteral("ots"),  QStringLiteral("fods"), QStringLiteral("et"),       QStringLiteral("ett"),
      QStringLiteral("xps"),  QStringLiteral("oxps"), QStringLiteral("csv"),      QStringLiteral("tsv"),
      QStringLiteral("txt"),  QStringLiteral("md"),   QStringLiteral("markdown"), QStringLiteral("html"),
      QStringLiteral("htm"),  QStringLiteral("epub"), QStringLiteral("mobi"),     QStringLiteral("azw"),
      QStringLiteral("azw3"), QStringLiteral("rst"),  QStringLiteral("tex"),      QStringLiteral("org"),
      QStringLiteral("adoc"), QStringLiteral("json"), QStringLiteral("yaml"),     QStringLiteral("yml"),
      QStringLiteral("xml")};
  return docExts.contains(QFileInfo(filePath).suffix().toLower());
}

bool FFmpegService::isSubtitleFile(const QString &filePath) const {
  static const QStringList subtitleExts = {QStringLiteral("srt"), QStringLiteral("ass"), QStringLiteral("ssa"),
                                           QStringLiteral("vtt"), QStringLiteral("sub"), QStringLiteral("webvtt")};
  return subtitleExts.contains(QFileInfo(filePath).suffix().toLower());
}

bool FFmpegService::isMediaFile(const QString &filePath) const {
  const QString ext = QFileInfo(filePath).suffix().toLower();
  if (ext.isEmpty())
    return false;
  // Explicitly reject static images, documents, subtitles, and MIDI scores:
  // Linux FFmpeg builds with libmodplug probe .mid as synthetic PCM without
  // soundfonts, which should never enter the media converter or Qt MediaPlayer.
  if (isImageFile(filePath) && ext != QStringLiteral("gif"))
    return false;
  if (isDocumentFile(filePath))
    return false;
  if (isSubtitleFile(filePath))
    return false;
  if (ext == QStringLiteral("mid") || ext == QStringLiteral("midi") || ext == QStringLiteral("kar") ||
      ext == QStringLiteral("rmi")) {
    return false;
  }

  static const QStringList mediaExts = {
      QStringLiteral("mp4"),  QStringLiteral("mkv"),  QStringLiteral("webm"), QStringLiteral("mov"),
      QStringLiteral("flv"),  QStringLiteral("avi"),  QStringLiteral("ts"),   QStringLiteral("m2ts"),
      QStringLiteral("mts"),  QStringLiteral("m4v"),  QStringLiteral("3gp"),  QStringLiteral("3g2"),
      QStringLiteral("ogv"),  QStringLiteral("wmv"),  QStringLiteral("asf"),  QStringLiteral("mpg"),
      QStringLiteral("mpeg"), QStringLiteral("vob"),  QStringLiteral("m1v"),  QStringLiteral("m2v"),
      QStringLiteral("mxf"),  QStringLiteral("f4v"),  QStringLiteral("nut"),  QStringLiteral("rm"),
      QStringLiteral("rmvb"), QStringLiteral("divx"), QStringLiteral("y4m"),  QStringLiteral("wtv"),
      QStringLiteral("dav"),  QStringLiteral("gif"),  QStringLiteral("mp3"),  QStringLiteral("m4a"),
      QStringLiteral("m4b"),  QStringLiteral("flac"), QStringLiteral("wav"),  QStringLiteral("ogg"),
      QStringLiteral("oga"),  QStringLiteral("opus"), QStringLiteral("aac"),  QStringLiteral("ac3"),
      QStringLiteral("eac3"), QStringLiteral("aiff"), QStringLiteral("aif"),  QStringLiteral("wma"),
      QStringLiteral("amr"),  QStringLiteral("wv"),   QStringLiteral("mka"),  QStringLiteral("caf"),
      QStringLiteral("au"),   QStringLiteral("ape"),  QStringLiteral("mpc"),  QStringLiteral("dts"),
      QStringLiteral("spx"),  QStringLiteral("alac"), QStringLiteral("tak"),  QStringLiteral("tta"),
      QStringLiteral("dsf"),  QStringLiteral("dff"),  QStringLiteral("mlp"),  QStringLiteral("thd"),
      QStringLiteral("mp2"),  QStringLiteral("ra"),   QStringLiteral("voc"),  QStringLiteral("gsm"),
      QStringLiteral("m3u"),  QStringLiteral("m3u8")};
  if (mediaExts.contains(ext))
    return true;
  if (ext == QStringLiteral("apv"))
    return m_apvInputAvailable;

  // Fallback for uncommon extensions: probe and verify there's audio or multi-frame video
  const QVariantMap info = probeMedia(filePath);
  return info.value("valid").toBool() &&
         (info.value("hasAudio").toBool() ||
          (info.value("hasVideo").toBool() && info.value("duration").toDouble() > 0.05));
}

QVariantMap FFmpegService::probeMedia(const QString &filePath) const {
  QVariantMap result;
  result["valid"] = false;
  result["hasVideo"] = false;
  result["hasAudio"] = false;
  result["duration"] = 0.0;

  if (filePath.isEmpty() || !QFileInfo::exists(filePath)) {
    return result;
  }

  QProcess proc;
  proc.start(ffprobePath(), QStringList()
                                << QStringLiteral("-v") << QStringLiteral("quiet") << QStringLiteral("-print_format")
                                << QStringLiteral("json") << QStringLiteral("-show_format")
                                << QStringLiteral("-show_streams") << filePath);
  if (!proc.waitForFinished(3000) || proc.exitCode() != 0) {
    return result;
  }

  const QJsonDocument doc = QJsonDocument::fromJson(proc.readAllStandardOutput());
  if (!doc.isObject()) {
    return result;
  }

  const QJsonObject root = doc.object();
  const QJsonObject format = root.value("format").toObject();
  result["valid"] = true;
  double duration = format.value("duration").toString().toDouble();
  result["formatName"] = format.value("format_name").toString();
  result["size"] = format.value("size").toString().toLongLong();
  result["bitRate"] = format.value("bit_rate").toString().toLongLong();

  QVariantList metadataTags;
  QVariantMap rawFormatMeta;
  QVariantMap rawStreamMeta;
  const QJsonObject formatTags = format.value("tags").toObject();
  for (auto it = formatTags.begin(); it != formatTags.end(); ++it) {
    const QString val = it.value().toVariant().toString().trimmed();
    if (val.isEmpty())
      continue;
    rawFormatMeta.insert(it.key().toLower(), val);
    metadataTags.append(QVariantMap{{QStringLiteral("scope"), QStringLiteral("Container")},
                                    {QStringLiteral("streamIndex"), -1},
                                    {QStringLiteral("key"), it.key()},
                                    {QStringLiteral("value"), val}});
  }

  auto parseTagDur = [](const QString &s) -> double {
    const QStringList p = s.trimmed().split(':');
    if (p.size() != 3)
      return 0.0;
    return p[0].toDouble() * 3600.0 + p[1].toDouble() * 60.0 + p[2].toDouble();
  };

  const QJsonArray streams = root.value("streams").toArray();
  for (const auto &val : streams) {
    const QJsonObject stream = val.toObject();
    const QString codecType = stream.value("codec_type").toString();
    const QJsonObject disp = stream.value("disposition").toObject();
    const bool isAttachedPic = disp.value("attached_pic").toInt() == 1;

    const QJsonObject streamTags = stream.value("tags").toObject();
    if (!streamTags.isEmpty()) {
      const int sIdx = stream.value("index").toInt(-1);
      const QString scopeLabel =
          QStringLiteral("%1 #%2")
              .arg(codecType.isEmpty() ? QStringLiteral("Stream")
                                       : codecType.at(0).toUpper() + codecType.mid(1))
              .arg(sIdx);
      for (auto it = streamTags.begin(); it != streamTags.end(); ++it) {
        const QString val = it.value().toVariant().toString().trimmed();
        if (val.isEmpty())
          continue;
        const QString lowerKey = it.key().toLower();
        if (!rawStreamMeta.contains(lowerKey) && (codecType == QLatin1String("audio") || codecType == QLatin1String("video"))) {
          rawStreamMeta.insert(lowerKey, val);
        }
        metadataTags.append(QVariantMap{{QStringLiteral("scope"), scopeLabel},
                                        {QStringLiteral("streamIndex"), sIdx},
                                        {QStringLiteral("key"), it.key()},
                                        {QStringLiteral("value"), val}});
      }
    }

    // Fallback duration extraction for WebM / AVI / MKV files missing format.duration
    if (duration <= 0.0) {
      const double sd = stream.value("duration").toString().toDouble();
      if (sd > 0.0)
        duration = sd;
    }
    if (duration <= 0.0) {
      const QJsonObject tags = stream.value("tags").toObject();
      for (const QString &k : {QStringLiteral("DURATION"), QStringLiteral("duration")}) {
        if (tags.contains(k)) {
          const double td = parseTagDur(tags.value(k).toString());
          if (td > 0.0) {
            duration = td;
            break;
          }
        }
      }
    }

    if (codecType == "video" && !isAttachedPic && !result["hasVideo"].toBool()) {
      result["hasVideo"] = true;
      result["videoCodec"] = stream.value("codec_name").toString();
      result["videoBitRate"] = stream.value("bit_rate").toString().toLongLong();
      const int rawW = stream.value("width").toInt();
      const int rawH = stream.value("height").toInt();
      result["width"] = rawW;
      result["height"] = rawH;
      const QString pixFmt = stream.value("pix_fmt").toString();
      result["pixFmt"] = pixFmt;

      const QString colorSpace = stream.value("color_space").toString().toLower();
      const QString colorTransfer = stream.value("color_transfer").toString().toLower();
      const QString colorPrimaries = stream.value("color_primaries").toString().toLower();
      result["colorSpace"] = colorSpace;
      result["colorTransfer"] = colorTransfer;
      result["colorPrimaries"] = colorPrimaries;

      const QJsonArray sideDataAll = stream.value("side_data_list").toArray();
      bool hasDovi = false;
      bool hasHdr10Plus = false;
      for (const auto &sdVal : sideDataAll) {
        const QString sdType = sdVal.toObject().value("side_data_type").toString();
        if (sdType.contains(QStringLiteral("DOVI"), Qt::CaseInsensitive) ||
            sdType.contains(QStringLiteral("Dolby Vision"), Qt::CaseInsensitive))
          hasDovi = true;
        if (sdType.contains(QStringLiteral("2094-40"), Qt::CaseInsensitive) ||
            sdType.contains(QStringLiteral("HDR10+"), Qt::CaseInsensitive))
          hasHdr10Plus = true;
      }
      const bool is10Bit = pixFmt.contains(QStringLiteral("10le")) || pixFmt.contains(QStringLiteral("10be")) ||
                           pixFmt.contains(QStringLiteral("p010")) || pixFmt.contains(QStringLiteral("12le")) ||
                           pixFmt.contains(QStringLiteral("12be"));
      const bool isHdr = hasDovi || hasHdr10Plus || colorTransfer == QLatin1String("smpte2084") ||
                         colorTransfer == QLatin1String("arib-std-b67");
      QString colorSummary;
      if (hasDovi) {
        colorSummary = QStringLiteral("Dolby Vision");
      } else if (hasHdr10Plus) {
        colorSummary = QStringLiteral("HDR10+ · BT.2020 + PQ");
      } else if (colorTransfer == QLatin1String("smpte2084")) {
        colorSummary = QStringLiteral("HDR10 · BT.2020 + PQ");
      } else if (colorTransfer == QLatin1String("arib-std-b67")) {
        colorSummary = QStringLiteral("HLG · BT.2020");
      } else if (colorPrimaries == QLatin1String("smpte432") || colorPrimaries == QLatin1String("smpte431")) {
        colorSummary = QStringLiteral("SDR · Display P3");
      } else if (colorPrimaries == QLatin1String("bt709") || colorSpace == QLatin1String("bt709") ||
                 colorTransfer == QLatin1String("bt709")) {
        colorSummary = QStringLiteral("SDR · BT.709");
      } else if (colorPrimaries == QLatin1String("smpte170m") || colorPrimaries == QLatin1String("bt470bg") ||
                 colorPrimaries == QLatin1String("bt470m") || colorSpace == QLatin1String("smpte170m") ||
                 colorSpace == QLatin1String("bt470bg")) {
        colorSummary = QStringLiteral("SDR · BT.601");
      } else if (colorPrimaries == QLatin1String("bt2020") || colorSpace.startsWith(QLatin1String("bt2020"))) {
        colorSummary = QStringLiteral("BT.2020");
      } else {
        colorSummary = QStringLiteral("SDR");
      }
      if (is10Bit)
        colorSummary += QStringLiteral(" · 10-bit");
      result["isHdr"] = isHdr;
      result["colorSummary"] = colorSummary;

      // Detect display-matrix / tag rotation (e.g. vertical smartphone videos)
      int displayRot = 0;
      const QJsonObject vTags = stream.value("tags").toObject();
      if (vTags.contains("rotate")) {
        displayRot = vTags.value("rotate").toString().toInt();
      }
      if (displayRot == 0) {
        const QJsonArray sideData = stream.value("side_data_list").toArray();
        for (const auto &sdVal : sideData) {
          const QJsonObject sd = sdVal.toObject();
          if (sd.contains("rotation")) {
            displayRot = static_cast<int>(qRound(sd.value("rotation").toDouble()));
            break;
          }
        }
      }
      const bool rotSwap = (qAbs(displayRot) % 180) == 90;
      result["displayRotation"] = displayRot;
      result["displayWidth"] = rotSwap ? rawH : rawW;
      result["displayHeight"] = rotSwap ? rawW : rawH;

      double fps = parseRationalFps(stream.value("avg_frame_rate").toString());
      if (fps <= 0.0) {
        fps = parseRationalFps(stream.value("r_frame_rate").toString());
      }
      result["fps"] = fps;
      if (duration <= 0.0 && fps > 0.0) {
        const double nbFrames = stream.value("nb_frames").toString().toDouble();
        if (nbFrames > 0.0)
          duration = nbFrames / fps;
      }
    } else if (codecType == "audio" && !result["hasAudio"].toBool()) {
      result["hasAudio"] = true;
      result["audioCodec"] = stream.value("codec_name").toString();
      result["audioBitRate"] = stream.value("bit_rate").toString().toLongLong();
      result["sampleRate"] = stream.value("sample_rate").toString().toInt();
      result["channels"] = stream.value("channels").toInt();
    }
  }
  result["duration"] = duration;

  auto pickMeta = [&](const QStringList &keys) -> QString {
    for (const QString &k : keys) {
      if (rawFormatMeta.contains(k))
        return rawFormatMeta.value(k).toString();
    }
    for (const QString &k : keys) {
      if (rawStreamMeta.contains(k))
        return rawStreamMeta.value(k).toString();
    }
    return {};
  };
  QVariantMap metadataFields;
  metadataFields[QStringLiteral("title")] = pickMeta({QStringLiteral("title")});
  metadataFields[QStringLiteral("artist")] = pickMeta({QStringLiteral("artist"), QStringLiteral("author")});
  metadataFields[QStringLiteral("album")] = pickMeta({QStringLiteral("album")});
  metadataFields[QStringLiteral("albumArtist")] = pickMeta({QStringLiteral("album_artist")});
  metadataFields[QStringLiteral("date")] =
      pickMeta({QStringLiteral("date"), QStringLiteral("year"), QStringLiteral("creation_time")});
  metadataFields[QStringLiteral("genre")] = pickMeta({QStringLiteral("genre")});
  metadataFields[QStringLiteral("track")] = pickMeta({QStringLiteral("track")});
  metadataFields[QStringLiteral("copyright")] = pickMeta({QStringLiteral("copyright")});
  metadataFields[QStringLiteral("comment")] = pickMeta({QStringLiteral("comment")});
  metadataFields[QStringLiteral("description")] =
      pickMeta({QStringLiteral("description"), QStringLiteral("synopsis")});
  QString encVal = pickMeta({QStringLiteral("encoder")});
  if (encVal.isEmpty() || encVal == QLatin1String("Lavf")) {
    const QString alt = pickMeta({QStringLiteral("com.apple.quicktime.software"), QStringLiteral("software"),
                                  QStringLiteral("encoded_by")});
    if (!alt.isEmpty())
      encVal = alt;
  }
  metadataFields[QStringLiteral("encoder")] = encVal;
  metadataFields[QStringLiteral("location")] =
      pickMeta({QStringLiteral("location"), QStringLiteral("com.apple.quicktime.location.iso6709")});
  metadataFields[QStringLiteral("make")] = pickMeta({QStringLiteral("make"), QStringLiteral("com.apple.quicktime.make")});
  metadataFields[QStringLiteral("model")] =
      pickMeta({QStringLiteral("model"), QStringLiteral("com.apple.quicktime.model")});
  result[QStringLiteral("metadataFields")] = metadataFields;
  result[QStringLiteral("metadataTags")] = metadataTags;

  // APV is only exposed when the local FFmpeg has the APV decoder. This also
  // covers APV carried inside MP4/MKV/MOV, not just raw .apv files.
  if (result["videoCodec"].toString().compare(QStringLiteral("apv"), Qt::CaseInsensitive) == 0 &&
      !m_apvInputAvailable) {
    result["valid"] = false;
    result["error"] = QStringLiteral("APV decoder is not available in this FFmpeg build");
  }

  return result;
}

QVariantList FFmpegService::probeSubtitleStreams(const QString &path) const {
  QVariantList streams;
  if (path.isEmpty() || !QFileInfo::exists(path))
    return streams;
  QProcess probe;
  probe.start(ffprobePath(), QStringList()
                                 << QStringLiteral("-v") << QStringLiteral("error") << QStringLiteral("-select_streams")
                                 << QStringLiteral("s") << QStringLiteral("-show_entries")
                                 << QStringLiteral("stream=index,codec_name:stream_tags=language,title:"
                                                   "stream_disposition=default,forced")
                                 << QStringLiteral("-of") << QStringLiteral("json") << path);
  if (!probe.waitForFinished(6000) || probe.exitCode() != 0)
    return streams;
  const QJsonObject root = QJsonDocument::fromJson(probe.readAllStandardOutput()).object();
  const QJsonArray array = root.value(QStringLiteral("streams")).toArray();
  int relativeIndex = 0;
  for (const auto &value : array) {
    const QJsonObject stream = value.toObject();
    const QJsonObject tags = stream.value(QStringLiteral("tags")).toObject();
    const QJsonObject disposition = stream.value(QStringLiteral("disposition")).toObject();
    QVariantMap entry;
    // `index` is the N of `-map 0:s:N`; the absolute ffprobe stream index is
    // kept separately so the UI can show the real stream number.
    entry[QStringLiteral("index")] = relativeIndex++;
    entry[QStringLiteral("absoluteIndex")] = stream.value(QStringLiteral("index")).toInt(-1);
    entry[QStringLiteral("codec")] = stream.value(QStringLiteral("codec_name")).toString();
    const QString rawLanguage = tags.value(QStringLiteral("language")).toString().trimmed();
    entry[QStringLiteral("language")] = rawLanguage.isEmpty() ? QString() : normalizeSubtitleLanguageCode(rawLanguage);
    entry[QStringLiteral("title")] = tags.value(QStringLiteral("title")).toString();
    entry[QStringLiteral("default")] = disposition.value(QStringLiteral("default")).toInt() != 0;
    entry[QStringLiteral("forced")] = disposition.value(QStringLiteral("forced")).toInt() != 0;
    streams << entry;
  }
  return streams;
}

} // namespace FFChan
