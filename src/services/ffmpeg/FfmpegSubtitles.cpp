#include "services/FFmpegService.h"
#include "services/ffmpeg/FfmpegSubtitleStyle.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QStringDecoder>
#include <QVariantList>
#include <QVariantMap>

#include <utility>

namespace FFChan {

using namespace ffmpeg;

QString FFmpegService::stageBurnSubtitle(const QString &subtitlePath) const {
  if (subtitlePath.isEmpty())
    return QString();
  const bool hostile = subtitlePath.contains(QLatin1Char('\'')) || subtitlePath.contains(QLatin1Char('\n')) ||
                       subtitlePath.contains(QLatin1Char('\r'));
  // Ordinary names are escaped in place: no temp copy, no surprises when the
  // user inspects the generated command.
  if (!hostile)
    return subtitlePath;

  const auto cached = m_burnSubtitleCopies.constFind(subtitlePath);
  if (cached != m_burnSubtitleCopies.constEnd() && QFileInfo::exists(cached.value())) {
    return cached.value();
  }

  QString ext = QFileInfo(subtitlePath).suffix().toLower();
  if (ext.isEmpty() || !ext.contains(QRegularExpression(QStringLiteral("^[a-z0-9]+$")))) {
    ext = QStringLiteral("srt");
  }
  QString staged = QDir::temp().filePath(
      QStringLiteral("ffchan_sub_%1_%2.%3").arg(QCoreApplication::applicationPid()).arg(++m_subtitleCopySeq).arg(ext));
  if (!QFile::copy(subtitlePath, staged)) {
    // Last resort: keep the (imperfectly escaped) original path so the user
    // gets a plain "unable to open" error rather than silence.
    return subtitlePath;
  }
  m_burnSubtitleCopies.insert(subtitlePath, staged);
  return staged;
}

namespace {

// SRT/VTT timestamps: [HH:]MM:SS[,.]mmm.  Returns seconds.
double parseSubtitleTimestamp(const QString &raw) {
  QString text = raw.trimmed();
  text.replace(QLatin1Char(','), QLatin1Char('.'));
  const QStringList parts = text.split(QLatin1Char(':'));
  double seconds = 0.0;
  for (const QString &part : parts) {
    bool ok = false;
    const double value = part.toDouble(&ok);
    if (!ok)
      return 0.0;
    seconds = seconds * 60.0 + value;
  }
  return seconds;
}

// Cue text is shown in the live preview, not rendered by libass, so ASS
// override blocks and simple HTML tags are stripped to plain text.
QString stripSubtitleMarkup(QString text) {
  static const QRegularExpression overrideRe(QStringLiteral("\\{\\\\[^}]*\\}"));
  static const QRegularExpression tagRe(QStringLiteral("<[^<>]{1,40}>"));
  text.remove(overrideRe);
  text.remove(tagRe);
  text.replace(QStringLiteral("&nbsp;"), QStringLiteral(" "));
  text.replace(QStringLiteral("&amp;"), QStringLiteral("&"));
  text.replace(QStringLiteral("&lt;"), QStringLiteral("<"));
  text.replace(QStringLiteral("&gt;"), QStringLiteral(">"));
  return text.trimmed();
}

// Parses the SRT / WebVTT text representation shared by external files and
// ffmpeg-extracted embedded tracks.
QVariantList parseSubtitleCueText(const QString &text, int limit) {
  QVariantList cues;
  QString normalized = text;
  normalized.remove(QChar(0xFEFF));
  normalized.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
  normalized.replace(QLatin1Char('\r'), QLatin1Char('\n'));
  const QStringList lines = normalized.split(QLatin1Char('\n'));
  int i = 0;
  while (i < lines.size() && cues.size() < limit) {
    const QString &line = lines.at(i);
    if (!line.contains(QStringLiteral("-->"))) {
      ++i;
      continue;
    }
    const int arrow = line.indexOf(QStringLiteral("-->"));
    const QString startToken = line.left(arrow).trimmed().section(QRegularExpression(QStringLiteral("\\s+")), -1);
    const QString endToken = line.mid(arrow + 3).trimmed().section(QRegularExpression(QStringLiteral("\\s+")), 0, 0);
    double start = parseSubtitleTimestamp(startToken);
    double end = parseSubtitleTimestamp(endToken);
    if (end < start)
      std::swap(start, end);
    ++i;
    QStringList textLines;
    while (i < lines.size()) {
      const QString &body = lines.at(i);
      if (body.trimmed().isEmpty() || body.contains(QStringLiteral("-->")))
        break;
      textLines << body;
      ++i;
    }
    QVariantMap cue;
    cue[QStringLiteral("start")] = start;
    cue[QStringLiteral("end")] = end;
    cue[QStringLiteral("text")] = stripSubtitleMarkup(textLines.join(QLatin1Char('\n')));
    cues << cue;
    ++i; // blank separator between cues
  }
  return cues;
}

} // namespace

namespace {

QString mapSubtitleLanguageToken(const QString &raw, bool allowShortCodes) {
  QString token = raw.trimmed().toLower();
  token.replace(QLatin1Char('_'), QLatin1Char('-'));
  if (token.isEmpty())
    return QString();

  // Unambiguous ISO 639-2/B/T, BCP 47 region tags, and common language names.
  static const QHash<QString, QString> exactMap = {
      {QStringLiteral("zho"), QStringLiteral("zho")},        {QStringLiteral("chi"), QStringLiteral("zho")},
      {QStringLiteral("chs"), QStringLiteral("zho")},        {QStringLiteral("cht"), QStringLiteral("zho")},
      {QStringLiteral("zh-cn"), QStringLiteral("zho")},      {QStringLiteral("zh-tw"), QStringLiteral("zho")},
      {QStringLiteral("zh-hk"), QStringLiteral("zho")},      {QStringLiteral("zh-sg"), QStringLiteral("zho")},
      {QStringLiteral("zh-mo"), QStringLiteral("zho")},      {QStringLiteral("zh-hans"), QStringLiteral("zho")},
      {QStringLiteral("zh-hant"), QStringLiteral("zho")},    {QStringLiteral("chinese"), QStringLiteral("zho")},
      {QStringLiteral("cmn"), QStringLiteral("zho")},        {QStringLiteral("mandarin"), QStringLiteral("zho")},
      {QStringLiteral("中文"), QStringLiteral("zho")},       {QStringLiteral("简中"), QStringLiteral("zho")},
      {QStringLiteral("繁中"), QStringLiteral("zho")},       {QStringLiteral("简体"), QStringLiteral("zho")},
      {QStringLiteral("繁体"), QStringLiteral("zho")},       {QStringLiteral("双语"), QStringLiteral("zho")},
      {QStringLiteral("eng"), QStringLiteral("eng")},        {QStringLiteral("english"), QStringLiteral("eng")},
      {QStringLiteral("en-us"), QStringLiteral("eng")},      {QStringLiteral("en-gb"), QStringLiteral("eng")},
      {QStringLiteral("en-au"), QStringLiteral("eng")},      {QStringLiteral("en-ca"), QStringLiteral("eng")},
      {QStringLiteral("英文"), QStringLiteral("eng")},       {QStringLiteral("英语"), QStringLiteral("eng")},
      {QStringLiteral("jpn"), QStringLiteral("jpn")},        {QStringLiteral("japanese"), QStringLiteral("jpn")},
      {QStringLiteral("ja-jp"), QStringLiteral("jpn")},      {QStringLiteral("日语"), QStringLiteral("jpn")},
      {QStringLiteral("日文"), QStringLiteral("jpn")},       {QStringLiteral("kor"), QStringLiteral("kor")},
      {QStringLiteral("korean"), QStringLiteral("kor")},     {QStringLiteral("ko-kr"), QStringLiteral("kor")},
      {QStringLiteral("韩语"), QStringLiteral("kor")},       {QStringLiteral("韩文"), QStringLiteral("kor")},
      {QStringLiteral("fra"), QStringLiteral("fra")},        {QStringLiteral("fre"), QStringLiteral("fra")},
      {QStringLiteral("french"), QStringLiteral("fra")},     {QStringLiteral("fr-fr"), QStringLiteral("fra")},
      {QStringLiteral("fr-ca"), QStringLiteral("fra")},      {QStringLiteral("法语"), QStringLiteral("fra")},
      {QStringLiteral("deu"), QStringLiteral("deu")},        {QStringLiteral("ger"), QStringLiteral("deu")},
      {QStringLiteral("german"), QStringLiteral("deu")},     {QStringLiteral("de-de"), QStringLiteral("deu")},
      {QStringLiteral("德语"), QStringLiteral("deu")},       {QStringLiteral("spa"), QStringLiteral("spa")},
      {QStringLiteral("spanish"), QStringLiteral("spa")},    {QStringLiteral("es-es"), QStringLiteral("spa")},
      {QStringLiteral("es-419"), QStringLiteral("spa")},     {QStringLiteral("西班牙语"), QStringLiteral("spa")},
      {QStringLiteral("rus"), QStringLiteral("rus")},        {QStringLiteral("russian"), QStringLiteral("rus")},
      {QStringLiteral("ru-ru"), QStringLiteral("rus")},      {QStringLiteral("俄语"), QStringLiteral("rus")},
      {QStringLiteral("por"), QStringLiteral("por")},        {QStringLiteral("portuguese"), QStringLiteral("por")},
      {QStringLiteral("pt-br"), QStringLiteral("por")},      {QStringLiteral("pt-pt"), QStringLiteral("por")},
      {QStringLiteral("葡萄牙语"), QStringLiteral("por")},   {QStringLiteral("ita"), QStringLiteral("ita")},
      {QStringLiteral("italian"), QStringLiteral("ita")},    {QStringLiteral("it-it"), QStringLiteral("ita")},
      {QStringLiteral("意大利语"), QStringLiteral("ita")},   {QStringLiteral("ara"), QStringLiteral("ara")},
      {QStringLiteral("arabic"), QStringLiteral("ara")},     {QStringLiteral("ar-sa"), QStringLiteral("ara")},
      {QStringLiteral("阿拉伯语"), QStringLiteral("ara")},   {QStringLiteral("hin"), QStringLiteral("hin")},
      {QStringLiteral("hindi"), QStringLiteral("hin")},      {QStringLiteral("hi-in"), QStringLiteral("hin")},
      {QStringLiteral("印地语"), QStringLiteral("hin")},     {QStringLiteral("tha"), QStringLiteral("tha")},
      {QStringLiteral("thai"), QStringLiteral("tha")},       {QStringLiteral("th-th"), QStringLiteral("tha")},
      {QStringLiteral("泰语"), QStringLiteral("tha")},       {QStringLiteral("vie"), QStringLiteral("vie")},
      {QStringLiteral("vietnamese"), QStringLiteral("vie")}, {QStringLiteral("vi-vn"), QStringLiteral("vie")},
      {QStringLiteral("越南语"), QStringLiteral("vie")},     {QStringLiteral("und"), QStringLiteral("und")},
  };
  const auto exact = exactMap.constFind(token);
  if (exact != exactMap.constEnd())
    return exact.value();

  if (!allowShortCodes)
    return QString();

  static const QHash<QString, QString> shortMap = {
      {QStringLiteral("zh"), QStringLiteral("zho")}, {QStringLiteral("cn"), QStringLiteral("zho")},
      {QStringLiteral("sc"), QStringLiteral("zho")}, {QStringLiteral("tc"), QStringLiteral("zho")},
      {QStringLiteral("gb"), QStringLiteral("zho")}, {QStringLiteral("big5"), QStringLiteral("zho")},
      {QStringLiteral("en"), QStringLiteral("eng")}, {QStringLiteral("ja"), QStringLiteral("jpn")},
      {QStringLiteral("jp"), QStringLiteral("jpn")}, {QStringLiteral("ko"), QStringLiteral("kor")},
      {QStringLiteral("kr"), QStringLiteral("kor")}, {QStringLiteral("fr"), QStringLiteral("fra")},
      {QStringLiteral("de"), QStringLiteral("deu")}, {QStringLiteral("es"), QStringLiteral("spa")},
      {QStringLiteral("ru"), QStringLiteral("rus")}, {QStringLiteral("pt"), QStringLiteral("por")},
      {QStringLiteral("it"), QStringLiteral("ita")}, {QStringLiteral("ar"), QStringLiteral("ara")},
      {QStringLiteral("hi"), QStringLiteral("hin")}, {QStringLiteral("th"), QStringLiteral("tha")},
      {QStringLiteral("vi"), QStringLiteral("vie")},
  };
  return shortMap.value(token);
}

} // namespace

QString FFmpegService::normalizeSubtitleLanguageCode(const QString &code) const {
  const QString trimmed = code.trimmed();
  if (trimmed.isEmpty())
    return QString();
  QString mapped = mapSubtitleLanguageToken(trimmed, true);
  if (!mapped.isEmpty())
    return mapped;
  return trimmed.toLower();
}

QString FFmpegService::detectSubtitleLanguageFromPath(const QString &path) const {
  const QString stem = QFileInfo(path).completeBaseName().trimmed();
  if (stem.isEmpty())
    return QString();

  // 1) Check bracketed segments like [CHS], [zh-CN], (eng) from right to left.
  static const QRegularExpression bracketRe(QStringLiteral(R"([\[\(\{]([^\]\)\}]+)[\]\)\}])"));
  QStringList bracketContents;
  auto it = bracketRe.globalMatch(stem);
  while (it.hasNext())
    bracketContents << it.next().captured(1);
  for (int i = bracketContents.size() - 1; i >= 0; --i) {
    QString whole = mapSubtitleLanguageToken(bracketContents.at(i), true);
    if (!whole.isEmpty() && whole != QStringLiteral("und"))
      return whole;
    const QStringList inner =
        bracketContents.at(i).split(QRegularExpression(QStringLiteral(R"([\s\._,&/|]+)")), Qt::SkipEmptyParts);
    for (int j = inner.size() - 1; j >= 0; --j) {
      QString found = mapSubtitleLanguageToken(inner.at(j), true);
      if (!found.isEmpty() && found != QStringLiteral("und"))
        return found;
    }
  }

  // 2) Inspect trailing filename tokens separated by '.', '_', ' ', or '-'
  // from right to left.  Compound tags (e.g. zh-CN / en_US) are checked before
  // single tokens, and short 2-letter codes only match on the final token so
  // movie titles like "It.2017.1080p.srt" do not falsely match Italian ("it").
  const QStringList primaryTokens =
      stem.split(QRegularExpression(QStringLiteral(R"([\.\s_\[\]\(\)\{\}]+)")), Qt::SkipEmptyParts);
  if (!primaryTokens.isEmpty()) {
    const int lastIdx = primaryTokens.size() - 1;
    const int startIdx = qMax(0, lastIdx - 2);
    for (int i = lastIdx; i >= startIdx; --i) {
      const bool isLast = (i == lastIdx);
      const QString &tok = primaryTokens.at(i);
      QString direct = mapSubtitleLanguageToken(tok, isLast);
      if (!direct.isEmpty() && direct != QStringLiteral("und"))
        return direct;

      // Also check '-' sub-tokens inside the token (e.g. "movie-zh-cn" or "ep01-eng").
      const QStringList dashParts = tok.split(QLatin1Char('-'), Qt::SkipEmptyParts);
      if (dashParts.size() >= 2) {
        const QString tailPair = dashParts.at(dashParts.size() - 2) + QLatin1Char('-') + dashParts.last();
        QString pairMatch = mapSubtitleLanguageToken(tailPair, true);
        if (!pairMatch.isEmpty() && pairMatch != QStringLiteral("und"))
          return pairMatch;
        QString tailSingle = mapSubtitleLanguageToken(dashParts.last(), isLast);
        if (!tailSingle.isEmpty() && tailSingle != QStringLiteral("und"))
          return tailSingle;
      }
    }
    if (primaryTokens.size() >= 2) {
      const QString compoundTail =
          primaryTokens.at(lastIdx - 1) + QLatin1Char('-') + primaryTokens.at(lastIdx);
      QString compoundMatch = mapSubtitleLanguageToken(compoundTail, true);
      if (!compoundMatch.isEmpty() && compoundMatch != QStringLiteral("und"))
        return compoundMatch;
    }
  }
  return QString();
}

QVariantList FFmpegService::subtitleCues(const QString &path, int streamIndex, int maxCues) const {
  QVariantList cues;
  if (path.isEmpty() || !QFileInfo::exists(path))
    return cues;
  const int limit = qBound(1, maxCues, 5000);
  const QString suffix = QFileInfo(path).suffix().toLower();
  const bool plainText =
      (suffix == QStringLiteral("srt") || suffix == QStringLiteral("vtt") || suffix == QStringLiteral("webvtt"));
  if (plainText) {
    QFile file(path);
    if (file.open(QIODevice::ReadOnly)) {
      const QByteArray data = file.read(8 * 1024 * 1024);
      file.close();
      QStringDecoder decoder(QStringDecoder::Utf8);
      const QString text = decoder.decode(data);
      if (!decoder.hasError()) {
        cues = parseSubtitleCueText(text, limit);
        if (!cues.isEmpty())
          return cues;
      }
    }
  }
  // Embedded tracks (and ASS/SSA or non-UTF-8 external files) are converted to
  // SRT by FFmpeg, which keeps the parser above as the single implementation.
  QProcess extract;
  QStringList args{QStringLiteral("-hide_banner"),
                   QStringLiteral("-v"),
                   QStringLiteral("error"),
                   QStringLiteral("-i"),
                   path,
                   QStringLiteral("-map"),
                   QStringLiteral("0:s:%1").arg(qMax(0, streamIndex)),
                   QStringLiteral("-c:s"),
                   QStringLiteral("srt"),
                   QStringLiteral("-f"),
                   QStringLiteral("srt"),
                   QStringLiteral("-")};
  extract.start(ffmpegPath(), args);
  if (!extract.waitForFinished(20000) || extract.exitCode() != 0)
    return cues;
  QByteArray data = extract.readAllStandardOutput();
  if (data.size() > 8 * 1024 * 1024)
    data.truncate(8 * 1024 * 1024);
  return parseSubtitleCueText(QString::fromUtf8(data), limit);
}

QVariantList FFmpegService::planSubtitleTracks(const QVariantMap &opts, const QString &container,
                                               bool keepVideo) const {
  const QString c = container.trimmed().toLower();
  const QString softCodec = softSubtitleCodecFor(c);
  const bool libass = m_subtitlesFilterAvailable;
  const bool hls = (c == QStringLiteral("m3u8") || c == QStringLiteral("m3u"));

  QVariantList rawTracks;
  const QVariant explicitTracks = opts.value(QStringLiteral("subtitleTracks"));
  if (explicitTracks.isValid() && explicitTracks.canConvert<QVariantList>())
    rawTracks = explicitTracks.toList();
  if (rawTracks.isEmpty()) {
    // Legacy single-subtitle history/rerun compatibility: map the old keys to
    // exactly one external track.  "sidecar" and unknown modes resolve to none.
    const QString legacyPath = opts.value(QStringLiteral("subtitlePath")).toString();
    const QString legacyMode =
        opts.value(QStringLiteral("subtitleMode"), QStringLiteral("none")).toString().trimmed().toLower();
    if (!legacyPath.isEmpty() && (legacyMode == QStringLiteral("soft") || legacyMode == QStringLiteral("burn"))) {
      QVariantMap style;
      style[QStringLiteral("font")] = opts.value(QStringLiteral("subtitleFont"), QString());
      style[QStringLiteral("fontSize")] = opts.value(QStringLiteral("subtitleFontSize"), 24);
      QVariantMap track;
      track[QStringLiteral("source")] = QStringLiteral("external");
      track[QStringLiteral("path")] = legacyPath;
      track[QStringLiteral("language")] = opts.value(QStringLiteral("subtitleLanguage")).toString();
      track[QStringLiteral("title")] = opts.value(QStringLiteral("subtitleTitle")).toString();
      track[QStringLiteral("default")] = false;
      track[QStringLiteral("forced")] = false;
      track[QStringLiteral("mode")] =
          legacyMode == QStringLiteral("soft") ? QStringLiteral("soft") : QStringLiteral("burnMain");
      track[QStringLiteral("style")] = style;
      rawTracks << track;
    }
  }

  QVariantList plan;
  for (const QVariant &entry : std::as_const(rawTracks)) {
    const QVariantMap input = entry.toMap();
    if (input.isEmpty())
      continue;
    QString source = input.value(QStringLiteral("source")).toString().trimmed().toLower();
    const QString path = input.value(QStringLiteral("path")).toString().trimmed();
    const int streamIndex = input.value(QStringLiteral("streamIndex"), -1).toInt();
    if (source != QStringLiteral("external") && source != QStringLiteral("embedded"))
      source = path.isEmpty() ? QStringLiteral("embedded") : QStringLiteral("external");

    const QString modeKey = input.value(QStringLiteral("mode"), QStringLiteral("none")).toString().trimmed().toLower();
    QString requestedMode;
    QString reason;
    if (modeKey.isEmpty() || modeKey == QStringLiteral("none"))
      requestedMode = QStringLiteral("none");
    else if (modeKey == QStringLiteral("soft"))
      requestedMode = QStringLiteral("soft");
    else if (modeKey == QStringLiteral("burnmain") || modeKey == QStringLiteral("burn_main") ||
             modeKey == QStringLiteral("burn"))
      requestedMode = QStringLiteral("burnMain");
    else if (modeKey == QStringLiteral("burnsub") || modeKey == QStringLiteral("burn_sub"))
      requestedMode = QStringLiteral("burnSub");
    else {
      requestedMode = QStringLiteral("none");
      reason = QStringLiteral("unknown-mode");
    }

    QString effectiveMode = requestedMode;
    if (requestedMode != QStringLiteral("none")) {
      if (!keepVideo) {
        effectiveMode = QStringLiteral("none");
        reason = QStringLiteral("no-video-stream");
      } else if (source == QStringLiteral("external") && (path.isEmpty() || !QFileInfo::exists(path))) {
        effectiveMode = QStringLiteral("none");
        reason = QStringLiteral("subtitle-file-missing");
      } else if (source == QStringLiteral("embedded") && streamIndex < 0) {
        effectiveMode = QStringLiteral("none");
        reason = QStringLiteral("invalid-stream-index");
      } else if (requestedMode == QStringLiteral("soft")) {
        if (softCodec.isEmpty()) {
          // No portable soft-subtitle codec for this container: burn-in is the
          // only way to keep the subtitle, and it needs libass.
          if (libass) {
            effectiveMode = QStringLiteral("burnPending");
            reason = QStringLiteral("no-soft-subtitle-codec");
          } else {
            effectiveMode = QStringLiteral("none");
            reason = QStringLiteral("no-soft-subtitle-codec,libass-unavailable");
          }
        }
      } else if (!libass) {
        // Burn-in is libass-only: prefer a soft track, otherwise drop it.
        if (!softCodec.isEmpty()) {
          effectiveMode = QStringLiteral("soft");
          reason = QStringLiteral("libass-unavailable");
        } else {
          effectiveMode = QStringLiteral("none");
          reason = QStringLiteral("libass-unavailable,no-soft-subtitle-codec");
        }
      }
    }

    QVariantMap track;
    track[QStringLiteral("source")] = source;
    track[QStringLiteral("path")] = path;
    track[QStringLiteral("streamIndex")] = streamIndex;
    track[QStringLiteral("language")] = input.value(QStringLiteral("language")).toString().trimmed();
    track[QStringLiteral("title")] = input.value(QStringLiteral("title")).toString().trimmed();
    track[QStringLiteral("default")] = input.value(QStringLiteral("default"), false).toBool();
    track[QStringLiteral("forced")] = input.value(QStringLiteral("forced"), false).toBool();
    track[QStringLiteral("requestedMode")] = requestedMode;
    track[QStringLiteral("mode")] = effectiveMode;
    track[QStringLiteral("reason")] = reason;
    track[QStringLiteral("style")] = input.value(QStringLiteral("style")).toMap();
    plan << track;
  }

  // Burn-in is limited to a primary and one secondary line.  The first
  // explicit burnMain (or a soft -> burn fallback when no main was requested)
  // becomes the primary; the first explicit burnSub becomes the secondary.
  // Everything else is dropped with an explicit reason.
  QList<int> primaryBurn;
  QList<int> secondaryBurn;
  QList<int> fallbackBurn;
  for (int i = 0; i < plan.size(); ++i) {
    const QVariantMap track = plan.at(i).toMap();
    const QString mode = track.value(QStringLiteral("mode")).toString();
    if (mode == QStringLiteral("burnMain"))
      primaryBurn << i;
    else if (mode == QStringLiteral("burnSub"))
      secondaryBurn << i;
    else if (mode == QStringLiteral("burnPending"))
      fallbackBurn << i;
  }
  QList<int> primaryCandidates = primaryBurn + fallbackBurn;
  QList<int> secondaryCandidates = secondaryBurn;
  QList<int> burnOrder;
  if (!primaryCandidates.isEmpty())
    burnOrder << primaryCandidates.takeFirst();
  if (!secondaryCandidates.isEmpty()) {
    burnOrder << secondaryCandidates.takeFirst();
  } else if (!primaryCandidates.isEmpty()) {
    burnOrder << primaryCandidates.takeFirst();
  }
  if (burnOrder.size() < 2 && !secondaryCandidates.isEmpty())
    burnOrder << secondaryCandidates.takeFirst();
  for (int position = 0; position < burnOrder.size(); ++position) {
    const int index = burnOrder.at(position);
    QVariantMap track = plan.at(index).toMap();
    track[QStringLiteral("mode")] = position == 0 ? QStringLiteral("burnMain") : QStringLiteral("burnSub");
    plan[index] = track;
  }
  QList<int> droppedCandidates = primaryCandidates;
  droppedCandidates += secondaryCandidates;
  for (const int index : std::as_const(droppedCandidates)) {
    QVariantMap track = plan.at(index).toMap();
    track[QStringLiteral("mode")] = QStringLiteral("none");
    const QString existing = track.value(QStringLiteral("reason")).toString();
    track[QStringLiteral("reason")] =
        existing.isEmpty() ? QStringLiteral("burn-track-limit") : existing + QStringLiteral(",burn-track-limit");
    plan[index] = track;
  }

  // HLS can only reference one subtitle rendition per variant playlist.
  if (hls) {
    bool firstSoft = true;
    for (int i = 0; i < plan.size(); ++i) {
      QVariantMap track = plan.at(i).toMap();
      if (track.value(QStringLiteral("mode")).toString() != QStringLiteral("soft"))
        continue;
      if (firstSoft) {
        firstSoft = false;
        continue;
      }
      track[QStringLiteral("mode")] = QStringLiteral("none");
      track[QStringLiteral("reason")] = QStringLiteral("hls-multiple-subtitle-tracks-unsupported");
      plan[i] = track;
    }
  }
  return plan;
}

QString FFmpegService::defaultSubtitleFontForLanguage(const QString &language) const {
  return ffmpeg::defaultSubtitleFontForLanguage(language);
}

QVariantMap FFmpegService::resolveSubtitlePlan(const QVariantMap &opts) const {
  QString container = opts.value(QStringLiteral("container")).toString().trimmed().toLower();
  if (container.isEmpty())
    container = QFileInfo(opts.value(QStringLiteral("outputPath")).toString()).suffix().toLower();
  const QString videoCodec = opts.value(QStringLiteral("videoCodec"), QStringLiteral("libx264")).toString();
  const bool keepVideo = !container.isEmpty() && !isAudioOnlyContainer(container) && !videoCodec.isEmpty() &&
                         videoCodec != QStringLiteral("none");
  const QVariantList tracks = planSubtitleTracks(opts, container, keepVideo);
  QVariantList reasons;
  for (const QVariant &entry : tracks) {
    const QString raw = entry.toMap().value(QStringLiteral("reason")).toString();
    if (raw.isEmpty())
      continue;
    const QStringList tokens = raw.split(QLatin1Char(','), Qt::SkipEmptyParts);
    for (const QString &token : tokens) {
      if (!reasons.contains(token))
        reasons << token;
    }
  }
  QVariantMap plan;
  plan[QStringLiteral("tracks")] = tracks;
  plan[QStringLiteral("reasons")] = reasons;
  return plan;
}

} // namespace FFChan
