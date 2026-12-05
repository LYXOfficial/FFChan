// Subtitle muxer / libass burn-in styling helpers.
//
// Shared by buildTranscodeArgs() (soft-subtitle codec choice + burn-in filter
// chain) and by the subtitle planner, so the two cannot drift apart.
#pragma once

#include <QString>
#include <QVariantMap>

namespace FFChan {
namespace ffmpeg {

// Container -> soft subtitle encoder (mov_text/srt/webvtt); empty when the
// container cannot carry subtitles at all.
QString softSubtitleCodecFor(const QString &container);

// Best installed subtitle font for a track's language code (falls back to a
// standard cross-platform default when none of the preferred families exist).
QString defaultSubtitleFontForLanguage(const QString &language);

// Complete libass force_style body for one burn-in track.  `isSecondary`
// stacks the line above the primary one when the style pins no MarginV.
QString subtitleForceStyle(const QVariantMap &style, const QString &language, int defaultFontSize, bool isSecondary,
                           int primaryFontSize, int primaryMarginV);

// `subtitles=filename='…':si=N:force_style='…'`
QString subtitleBurnFilter(const QString &subtitlePath, int streamIndex, const QString &forceStyle);

} // namespace ffmpeg
} // namespace FFChan
