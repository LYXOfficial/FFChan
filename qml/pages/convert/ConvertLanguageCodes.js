// ISO 639-1 / 639-2B / 639-2T spellings of the languages offered in the
// subtitle language picker. The canonical stored code is the 639-2/T one
// (what MP4/MKV language metadata expects); the aliases exist so the tooltip can
// teach the other common notations.
function aliasesFor(code) {
    const aliases = {
        zho: "zh · chi · zho",
        eng: "en · eng",
        jpn: "ja · jpn",
        kor: "ko · kor",
        fra: "fr · fre · fra",
        deu: "de · ger · deu",
        spa: "es · spa",
        rus: "ru · rus",
        por: "pt · por",
        ita: "it · ita",
        ara: "ar · ara",
        hin: "hi · hin",
        tha: "th · tha",
        vie: "vi · vie",
        und: "und"
    }
    return aliases[String(code || "")] || String(code || "")
}
