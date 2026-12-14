#include "services/FFmpegService.h"
#include "services/ffmpeg/FfmpegSubtitleStyle.h"
#include "services/ffmpeg/FfmpegTranscodeInternal.h"

#include <QDir>
#include <QFileInfo>
#include <QPair>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

namespace FFChan {
namespace ffmpeg {

namespace {

QString nativeEncoderMetadataKey(const QString &container, bool &outNeedsMovTags) {
  if (container == QLatin1String("mp4") || container == QLatin1String("m4a") ||
      container == QLatin1String("m4v") || container == QLatin1String("3gp") ||
      container == QLatin1String("3g2")) {
    // Maps directly to standard iTunes/MP4 `©too` atom (read back as `encoder`)
    // without being stripped by `-fflags +bitexact`.
    return QStringLiteral("encoding_tool");
  }
  if (container == QLatin1String("mov")) {
    outNeedsMovTags = true;
    return QStringLiteral("com.apple.quicktime.software");
  }
  if (container == QLatin1String("mp3") || container == QLatin1String("aiff") ||
      container == QLatin1String("aif")) {
    // Maps directly to standard ID3v2 `TSSE` frame (read back as `encoder`).
    return QStringLiteral("TSSE");
  }
  if (container == QLatin1String("avi") || container == QLatin1String("wav")) {
    // Maps directly to standard RIFF INFO `ISFT` chunk.
    return QStringLiteral("ISFT");
  }
  if (container == QLatin1String("ogg") || container == QLatin1String("opus") ||
      container == QLatin1String("oga") || container == QLatin1String("ogv")) {
    return QStringLiteral("ENCODER");
  }
  // MKV / WebM / FLAC / WMA / FLV: preserved cleanly as `encoded_by`.
  return QStringLiteral("encoded_by");
}

QString ffmpegEncoderTagSuffix(const QVariantMap &opts) {
  const QString vc = opts.value(QStringLiteral("videoCodec")).toString().trimmed();
  const QString ac = opts.value(QStringLiteral("audioCodec")).toString().trimmed();
  const bool hasVideo = opts.value(QStringLiteral("hasVideo"), true).toBool();
  QStringList codecs;
  if (hasVideo && !vc.isEmpty() && vc != QLatin1String("copy") && vc != QLatin1String("none"))
    codecs << vc;
  if (!ac.isEmpty() && ac != QLatin1String("copy") && ac != QLatin1String("none"))
    codecs << ac;
  if (codecs.isEmpty())
    return QStringLiteral("FFChan " FFCHAN_VERSION_STRING " with FFmpeg");
  return QStringLiteral("FFChan " FFCHAN_VERSION_STRING " with %1").arg(codecs.join(QLatin1Char('+')));
}

void appendMetadataAndMovFlags(QStringList &args, const QVariantMap &opts, const QString &container,
                               bool allowFaststart) {
  const bool stripMeta = opts.value(QStringLiteral("stripMetadata"), false).toBool();
  const QString metaMode = opts.value(QStringLiteral("metadataMode"), QStringLiteral("preserve")).toString();
  const bool oggStreamMeta = (container == QLatin1String("ogg") || container == QLatin1String("opus") ||
                              container == QLatin1String("oga") || container == QLatin1String("ogv"));
  const bool rawOrPlaylist = (container == QLatin1String("m3u8") || container == QLatin1String("y4m"));
  const QString primaryMetaFlag = oggStreamMeta ? QStringLiteral("-metadata:s:a:0") : QStringLiteral("-metadata");

  if (stripMeta || metaMode == QLatin1String("clear")) {
    args << QStringLiteral("-map_metadata") << QStringLiteral("-1");
  }

  // Always suppress libavformat's automatic `encoder=Lavf...` stamp:
  // - clear/strip leaves no encoder/software tag at all
  // - edit writes whatever the user configured via each container's native key
  // - preserve stamps `FFChan <version> with <codec(s)>` via each container's native key
  args << QStringLiteral("-fflags") << QStringLiteral("+bitexact");

  bool needMovMetadataTags = false;
  bool encoderNeedsMovTags = false;
  const QString nativeEncKey = nativeEncoderMetadataKey(container, encoderNeedsMovTags);
  const QString defaultEncoderTag = ffmpegEncoderTagSuffix(opts);

  if (!stripMeta && metaMode == QLatin1String("preserve") && !rawOrPlaylist) {
    args << primaryMetaFlag << QStringLiteral("%1=%2").arg(nativeEncKey, defaultEncoderTag);
    if (encoderNeedsMovTags)
      needMovMetadataTags = true;
  } else if (metaMode == QLatin1String("edit")) {
    struct MetaKeySpec {
      QString field;
      QString writeKey;
      QStringList clearAliases;
      bool needsMovTags = false;
    };
    const QList<MetaKeySpec> metaKeySpecs = {
        {QStringLiteral("title"), QStringLiteral("title"), {QStringLiteral("title")}, false},
        {QStringLiteral("artist"), QStringLiteral("artist"), {QStringLiteral("artist"), QStringLiteral("author")}, false},
        {QStringLiteral("album"), QStringLiteral("album"), {QStringLiteral("album")}, false},
        {QStringLiteral("albumArtist"), QStringLiteral("album_artist"), {QStringLiteral("album_artist")}, false},
        {QStringLiteral("date"), QStringLiteral("date"),
         {QStringLiteral("date"), QStringLiteral("year"), QStringLiteral("creation_time")}, false},
        {QStringLiteral("genre"), QStringLiteral("genre"), {QStringLiteral("genre")}, false},
        {QStringLiteral("track"), QStringLiteral("track"), {QStringLiteral("track")}, false},
        {QStringLiteral("copyright"), QStringLiteral("copyright"), {QStringLiteral("copyright")}, false},
        {QStringLiteral("comment"), QStringLiteral("comment"), {QStringLiteral("comment")}, false},
        {QStringLiteral("description"), QStringLiteral("description"),
         {QStringLiteral("description"), QStringLiteral("synopsis")}, false},
        {QStringLiteral("encoder"), nativeEncKey,
         {QStringLiteral("encoder"), QStringLiteral("encoding_tool"), QStringLiteral("TSSE"), QStringLiteral("ISFT"),
          QStringLiteral("software"), QStringLiteral("encoded_by"), QStringLiteral("com.apple.quicktime.software")},
         encoderNeedsMovTags},
        {QStringLiteral("location"), QStringLiteral("location"),
         {QStringLiteral("location"), QStringLiteral("com.apple.quicktime.location.iso6709")}, true},
        {QStringLiteral("make"), QStringLiteral("make"),
         {QStringLiteral("make"), QStringLiteral("com.apple.quicktime.make")}, true},
        {QStringLiteral("model"), QStringLiteral("model"),
         {QStringLiteral("model"), QStringLiteral("com.apple.quicktime.model")}, true},
    };
    const QVariantMap fields = opts.value(QStringLiteral("metadataFields")).toMap();
    const QStringList cleared = opts.value(QStringLiteral("metadataClearedKeys")).toStringList();
    const QString vc = opts.value(QStringLiteral("videoCodec")).toString();
    const QString ac = opts.value(QStringLiteral("audioCodec")).toString();
    const bool hasVideo = opts.value(QStringLiteral("hasVideo"), true).toBool();
    const bool didEncode = (hasVideo && !vc.isEmpty() && vc != QLatin1String("copy") && vc != QLatin1String("none")) ||
                           (!ac.isEmpty() && ac != QLatin1String("copy") && ac != QLatin1String("none"));
    for (const auto &spec : metaKeySpecs) {
      QString val = fields.value(spec.field).toString().trimmed();
      if (spec.field == QLatin1String("encoder") && val.isEmpty() && !stripMeta && !cleared.contains(spec.field) &&
          didEncode && !rawOrPlaylist) {
        val = defaultEncoderTag;
      }
      if (!val.isEmpty()) {
        args << primaryMetaFlag << QStringLiteral("%1=%2").arg(spec.writeKey, val);
        if (spec.needsMovTags)
          needMovMetadataTags = true;
      } else if (!stripMeta && cleared.contains(spec.field)) {
        for (const QString &alias : spec.clearAliases) {
          args << primaryMetaFlag << QStringLiteral("%1=").arg(alias);
        }
      }
    }
    const QVariantList rawEdits = opts.value(QStringLiteral("metadataRawEdits")).toList();
    for (const QVariant &itemVar : rawEdits) {
      const QVariantMap item = itemVar.toMap();
      const QString key = item.value(QStringLiteral("key")).toString().trimmed();
      if (key.isEmpty() || key.contains(QLatin1Char('=')))
        continue;
      const int streamIdx = item.value(QStringLiteral("streamIndex"), -1).toInt();
      const QString flag =
          streamIdx >= 0 ? QStringLiteral("-metadata:s:%1").arg(streamIdx) : primaryMetaFlag;
      const bool removed = item.value(QStringLiteral("removed"), false).toBool();
      const QString val = item.value(QStringLiteral("value")).toString().trimmed();
      if (removed || val.isEmpty()) {
        if (!stripMeta)
          args << flag << QStringLiteral("%1=").arg(key);
      } else {
        // Container-level `encoder` is stripped by libavformat when bitexact is
        // active; redirect to the container's native encoder key so raw edits work.
        if (streamIdx < 0 && key.compare(QLatin1String("encoder"), Qt::CaseInsensitive) == 0) {
          args << flag << QStringLiteral("%1=%2").arg(nativeEncKey, val);
          if (encoderNeedsMovTags)
            needMovMetadataTags = true;
        } else {
          args << flag << QStringLiteral("%1=%2").arg(key, val);
          needMovMetadataTags = true;
        }
      }
    }
  }

  QStringList movFlags;
  if (allowFaststart && opts.value(QStringLiteral("faststart"), true).toBool() &&
      (container == QLatin1String("mp4") || container == QLatin1String("mov") || container == QLatin1String("m4a"))) {
    movFlags << QStringLiteral("+faststart");
  }
  if (needMovMetadataTags && (container == QLatin1String("mp4") || container == QLatin1String("mov") ||
                              container == QLatin1String("m4a") || container == QLatin1String("m4v"))) {
    movFlags << QStringLiteral("+use_metadata_tags");
  }
  if (!movFlags.isEmpty()) {
    args << QStringLiteral("-movflags") << movFlags.join(QString());
  }
}

} // namespace

// Extracted verbatim from the original FFmpegService::buildTranscodeArgs()
// soft-subtitle metadata + container/HLS flag block.  `finalOutputPathOut` is
// the caller's final-output slot (HLS with subtitles rewrites it).
void appendMuxArguments(QStringList &args, const TranscodeContext &ctx, QString &finalOutputPathOut) {
  const QVariantMap &opts = ctx.opts;
  const QString &outputPath = ctx.outputPath;
  const QString &container = ctx.container;
  const QVariantList &softTracks = ctx.softTracks;
  const bool softSub = ctx.softSub;
  const bool keepAudio = ctx.keepAudio;

  // Subtitle stream codec/metadata (soft subtitles only; burn-in is a filter).
  if (softSub) {
    QString softCodec = softSubtitleCodecFor(container);
    // DEC-04: Matroska carries ASS/SSA natively; stream-copying preserves the
    // file's own fonts and styling instead of flattening everything to SRT.
    const bool mkvLike = (container == "mkv" || container == "mka" || container == "nut");
    if (mkvLike && !softTracks.isEmpty()) {
      bool allAss = true;
      for (const QVariant &entry : softTracks) {
        const QVariantMap track = entry.toMap();
        if (track.value(QStringLiteral("source")).toString() != QStringLiteral("external")) {
          allAss = false;
          break;
        }
        const QString suffix = QFileInfo(track.value(QStringLiteral("path")).toString()).suffix().toLower();
        if (suffix != QStringLiteral("ass") && suffix != QStringLiteral("ssa")) {
          allAss = false;
          break;
        }
      }
      if (allAss)
        softCodec = QStringLiteral("copy");
    }
    args << QStringLiteral("-c:s") << softCodec;
    for (int i = 0; i < softTracks.size(); ++i) {
      const QVariantMap track = softTracks.at(i).toMap();
      const QString spec = QStringLiteral("s:s:%1").arg(i);
      const QString dispositionSpec = QStringLiteral("s:%1").arg(i);
      const QString language = track.value(QStringLiteral("language")).toString().trimmed();
      if (!language.isEmpty())
        args << QStringLiteral("-metadata:%1").arg(spec) << QStringLiteral("language=%1").arg(language);
      const QString title = track.value(QStringLiteral("title")).toString().trimmed();
      if (!title.isEmpty())
        args << QStringLiteral("-metadata:%1").arg(spec) << QStringLiteral("title=%1").arg(title);
      QStringList dispositions;
      if (track.value(QStringLiteral("default")).toBool())
        dispositions << QStringLiteral("default");
      if (track.value(QStringLiteral("forced")).toBool())
        dispositions << QStringLiteral("forced");
      // Always write a disposition: otherwise the MP4/Matroska muxers mark the
      // first subtitle stream as default on their own.
      args << QStringLiteral("-disposition:%1").arg(dispositionSpec)
           << (dispositions.isEmpty() ? QStringLiteral("0") : dispositions.join(QLatin1Char('+')));
    }
  }

  // Container & metadata flags
  appendMetadataAndMovFlags(args, opts, container, true);
  if (container == "rmvb") {
    // FFmpeg has no .rmvb extension mapping, but the RealMedia muxer accepts it.
    args << QStringLiteral("-f") << QStringLiteral("rm");
  }
  if (container == "m3u8" || container == "m3u") {
    // HLS: one playlist + segments next to it. VOD keeps the full list;
    // -hls_list_size is accepted but FFmpeg's VOD/EVENT playlists still list
    // every segment (it only slides for live playlists).
    const QFileInfo outputInfo(outputPath);
    const QString base = outputInfo.dir().filePath(outputInfo.completeBaseName());
    const int hlsTime = qBound(1, opts.value("hlsTime", 2).toInt(), 60);
    const int hlsListSize = qBound(0, opts.value("hlsListSize", 0).toInt(), 1000);
    const bool fmp4 = opts.value("hlsSegmentType", QStringLiteral("mpegts")).toString() == QStringLiteral("fmp4");
    QString segmentTemplate = base + (fmp4 ? QStringLiteral("_%03d.m4s") : QStringLiteral("_%03d.ts"));
    if (softSub) {
      // Subtitles require a master playlist + a WebVTT rendition; a single
      // variant playlist cannot reference a subtitle group.
      segmentTemplate =
          base + QStringLiteral("_%v") + (fmp4 ? QStringLiteral("_%03d.m4s") : QStringLiteral("_%03d.ts"));
      finalOutputPathOut = base + QStringLiteral("_%v.m3u8");
      args << QStringLiteral("-master_pl_name") << outputInfo.fileName() << QStringLiteral("-var_stream_map")
           << (keepAudio ? QStringLiteral("v:0,a:0,s:0,sgroup:subs") : QStringLiteral("v:0,s:0,sgroup:subs"));
    }
    if (fmp4) {
      // The HLS muxer resolves this relative to the playlist directory; an
      // absolute path is concatenated twice and fails to open.
      args << QStringLiteral("-hls_segment_type") << QStringLiteral("fmp4") << QStringLiteral("-hls_fmp4_init_filename")
           << (outputInfo.completeBaseName() +
               (softSub ? QStringLiteral("_%v_init.mp4") : QStringLiteral("_init.mp4")));
    }
    args << QStringLiteral("-f") << QStringLiteral("hls") << QStringLiteral("-hls_time") << QString::number(hlsTime)
         << QStringLiteral("-hls_list_size") << QString::number(hlsListSize) << QStringLiteral("-hls_playlist_type")
         << QStringLiteral("vod") << QStringLiteral("-hls_segment_filename") << segmentTemplate;
    const QString videoCodec = opts.value("videoCodec").toString();
    if (videoCodec != QStringLiteral("copy") && videoCodec != QStringLiteral("none")) {
      // Without forced keyframes the segmenter can only cut at the encoder's
      // sparse IDR frames, so a 1 s request may produce one huge segment.
      args << QStringLiteral("-force_key_frames") << QStringLiteral("expr:gte(t,n_forced*%1)").arg(hlsTime);
    }
  }

  const QString extra = opts.value("extraArgs").toString().trimmed();
  if (!extra.isEmpty()) {
    args << QProcess::splitCommand(extra);
  }
}

} // namespace ffmpeg
} // namespace FFChan
