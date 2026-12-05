// Service-layer message localization.
//
// The application's own UI strings live in the QML translation catalogues and
// go through Translator. Service-layer messages (FFmpeg/document/image errors,
// task-queue status lines) are written as Chinese source text directly in the
// C++ code; this helper translates such a source string when the active
// interface language has a source-text catalogue (`translations/services_en.json`
// and friends) and returns the source unchanged otherwise.
//
// The source text is the catalogue key (gettext style), so new messages keep
// working in Chinese even before they are translated. Catalogues are small
// `{"<chinese source>": "<translation>"}` JSON objects and are looked up from
// the Qt resource first, then the disk (FFCHAN_TRANSLATION_DIR, app dir and the
// current directory), which is what tests use.
#pragma once

#include <QString>

namespace FFChan {

// Sets the interface language used for service messages. Empty or "zh*" means
// "keep the Chinese source text" (the historical behaviour).
void setInterfaceLanguage(const QString &locale);
QString interfaceLanguage();

// Returns the localized version of a Chinese source string, or the source
// itself when the language has no catalogue / the string is not translated.
QString localizeText(const QString &source);

} // namespace FFChan
