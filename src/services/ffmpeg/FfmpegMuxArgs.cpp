#include "services/ffmpeg/FfmpegSubtitleStyle.h"
#include "services/ffmpeg/FfmpegTranscodeInternal.h"

#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

namespace FFChan {
namespace ffmpeg {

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
  if (opts.value("faststart", true).toBool() && (container == "mp4" || container == "mov" || container == "m4a")) {
    args << QStringLiteral("-movflags") << QStringLiteral("+faststart");
  }
  if (opts.value("stripMetadata", false).toBool()) {
    args << QStringLiteral("-map_metadata") << QStringLiteral("-1");
  }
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
