#include "services/textcodec/TextCodecInternal.h"
#include "services/textcodec/TextCodecHelpers.h"

#include <QHash>
#include <QStringConverter>
#include <QStringList>
#include <utility>

namespace FFChan::textcodec {
namespace {

using namespace detail;

TextDecodeOutcome decodeFailure(const QString &code, const QVariant &arg = QVariant()) {
  TextDecodeOutcome result;
  result.errorCode = code;
  result.errorArg = arg;
  return result;
}

TextEncodeOutcome encodeFailure(const QString &code) {
  TextEncodeOutcome result;
  result.errorCode = code;
  return result;
}

bool bytesToTextStrict(const QByteArray &bytes, QString *text) {
  QStringDecoder decoder(QStringDecoder::Utf8, QStringDecoder::Flag::Stateless);
  *text = decoder.decode(bytes);
  return !decoder.hasError();
}

const QHash<QString, uint> &namedEntities() {
  static const QHash<QString, uint> entities = {
      {QStringLiteral("amp"), 38},      {QStringLiteral("lt"), 60},       {QStringLiteral("gt"), 62},
      {QStringLiteral("quot"), 34},     {QStringLiteral("apos"), 39},     {QStringLiteral("nbsp"), 160},
      {QStringLiteral("copy"), 169},    {QStringLiteral("reg"), 174},     {QStringLiteral("trade"), 8482},
      {QStringLiteral("hellip"), 8230}, {QStringLiteral("mdash"), 8212},  {QStringLiteral("ndash"), 8211},
      {QStringLiteral("laquo"), 171},   {QStringLiteral("raquo"), 187},   {QStringLiteral("ldquo"), 8220},
      {QStringLiteral("rdquo"), 8221},  {QStringLiteral("lsquo"), 8216},  {QStringLiteral("rsquo"), 8217},
      {QStringLiteral("times"), 215},   {QStringLiteral("divide"), 247},  {QStringLiteral("deg"), 176},
      {QStringLiteral("plusmn"), 177},  {QStringLiteral("sup2"), 178},    {QStringLiteral("sup3"), 179},
      {QStringLiteral("frac12"), 189},  {QStringLiteral("frac14"), 188},  {QStringLiteral("frac34"), 190},
      {QStringLiteral("euro"), 8364},   {QStringLiteral("pound"), 163},   {QStringLiteral("yen"), 165},
      {QStringLiteral("cent"), 162},    {QStringLiteral("sect"), 167},    {QStringLiteral("para"), 182},
      {QStringLiteral("middot"), 183},  {QStringLiteral("bull"), 8226},   {QStringLiteral("larr"), 8592},
      {QStringLiteral("rarr"), 8594},   {QStringLiteral("uarr"), 8593},   {QStringLiteral("darr"), 8595},
      {QStringLiteral("harr"), 8596},   {QStringLiteral("spades"), 9824}, {QStringLiteral("clubs"), 9827},
      {QStringLiteral("hearts"), 9829}, {QStringLiteral("diams"), 9830},
  };
  return entities;
}

bool decodeHtmlBytes(const QString &input, QByteArray *out, QString *errorCode, QVariant *errorArg) {
  QByteArray result;
  for (int i = 0; i < input.size(); ++i) {
    const QChar c = input.at(i);
    if (c != QLatin1Char('&')) {
      if (c.isHighSurrogate() && i + 1 < input.size() && input.at(i + 1).isLowSurrogate())
        appendUtf8(result, QChar::surrogateToUcs4(c, input.at(++i)));
      else
        appendUtf8(result, c.unicode());
      continue;
    }
    const int semi = input.indexOf(QLatin1Char(';'), i + 1);
    if (semi < 0 || semi - i > 32) {
      result.append('&');
      continue;
    }
    const QString body = input.mid(i + 1, semi - i - 1);
    if (body.isEmpty()) {
      result.append('&');
      continue;
    }
    if (body.startsWith(QLatin1Char('#'))) {
      bool ok = false;
      uint cp = 0;
      if (body.size() > 2 && (body.at(1) == QLatin1Char('x') || body.at(1) == QLatin1Char('X')))
        cp = body.mid(2).toUInt(&ok, 16);
      else
        cp = body.mid(1).toUInt(&ok, 10);
      if (!ok || body.size() < 2) {
        *errorCode = QStringLiteral("invalidHtml");
        *errorArg = i + 1;
        return false;
      }
      appendUtf8(result, cp);
    } else {
      const auto it = namedEntities().constFind(body);
      if (it == namedEntities().constEnd()) {
        *errorCode = QStringLiteral("invalidHtml");
        *errorArg = i + 1;
        return false;
      }
      appendUtf8(result, it.value());
    }
    i = semi;
  }
  *out = std::move(result);
  return true;
}

QString encodeHtmlText(const QString &text) {
  QString out;
  for (uint cp : text.toUcs4()) {
    switch (cp) {
    case '&':
      out += QLatin1String("&amp;");
      break;
    case '<':
      out += QLatin1String("&lt;");
      break;
    case '>':
      out += QLatin1String("&gt;");
      break;
    case '\n':
    case '\r':
    case '\t':
      out += QChar(static_cast<ushort>(cp));
      break;
    default:
      if (cp >= 0x20 && cp <= 0x7E) {
        out += QChar(static_cast<ushort>(cp));
      } else {
        out += QLatin1String("&#x");
        out += QString::number(cp, 16).toUpper();
        out += QLatin1Char(';');
      }
      break;
    }
  }
  return out;
}

bool decodeUnicodePointsBytes(const QString &input, QByteArray *out, QString *errorCode, QVariant *errorArg) {
  QByteArray result;
  for (const Token &token : tokenize(input)) {
    QString body = token.text;
    if (!body.startsWith(QLatin1String("U+"), Qt::CaseInsensitive) || body.size() < 3 || body.size() > 8) {
      *errorCode = QStringLiteral("invalidUnicode");
      *errorArg = token.text;
      return false;
    }
    body = body.mid(2);
    uint cp = 0;
    for (const QChar c : body) {
      const int digit = hexDigit(c);
      if (digit < 0) {
        *errorCode = QStringLiteral("invalidUnicode");
        *errorArg = token.text;
        return false;
      }
      cp = cp * 16 + static_cast<uint>(digit);
    }
    if (cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) {
      *errorCode = QStringLiteral("invalidUnicode");
      *errorArg = token.text;
      return false;
    }
    appendUtf8(result, cp);
  }
  *out = std::move(result);
  return true;
}

QString encodeUnicodePointsText(const QString &text) {
  QStringList parts;
  const QList<uint> codePoints = text.toUcs4();
  parts.reserve(codePoints.size());
  for (uint cp : codePoints)
    parts.append(QStringLiteral("U+") + QString::number(cp, 16).toUpper().rightJustified(4, QLatin1Char('0')));
  return parts.join(QLatin1Char(' '));
}

} // namespace

bool isTextBasedFormat(const QString &formatId) {
  return formatId == QLatin1String("text") || formatId == QLatin1String("uescape") ||
         formatId == QLatin1String("ubraces") || formatId == QLatin1String("html") ||
         formatId == QLatin1String("unicode") || formatId == QLatin1String("urlunicode") ||
         formatId == QLatin1String("utf16") || formatId == QLatin1String("utf32");
}

TextDecodeOutcome decodeTextFormat(const QString &input, const QString &formatId) {
  TextDecodeOutcome result;
  if (formatId == QLatin1String("text")) {
    result.ok = true;
    result.text = input;
    return result;
  }
  if (formatId == QLatin1String("uescape") || formatId == QLatin1String("ubraces")) {
    QByteArray bytes;
    QString code;
    QVariant arg;
    if (!decodeEscapeText(input, &bytes, &code, &arg))
      return decodeFailure(code, arg);
    if (!bytesToTextStrict(bytes, &result.text))
      return decodeFailure(QStringLiteral("invalidUtf8Text"));
    result.ok = true;
    return result;
  }
  if (formatId == QLatin1String("html")) {
    QByteArray bytes;
    QString code;
    QVariant arg;
    if (!decodeHtmlBytes(input, &bytes, &code, &arg))
      return decodeFailure(code, arg);
    if (!bytesToTextStrict(bytes, &result.text))
      return decodeFailure(QStringLiteral("invalidUtf8Text"));
    result.ok = true;
    return result;
  }
  if (formatId == QLatin1String("unicode")) {
    QByteArray bytes;
    QString code;
    QVariant arg;
    if (!decodeUnicodePointsBytes(input, &bytes, &code, &arg))
      return decodeFailure(code, arg);
    if (!bytesToTextStrict(bytes, &result.text))
      return decodeFailure(QStringLiteral("invalidUtf8Text"));
    result.ok = true;
    return result;
  }
  if (formatId == QLatin1String("urlunicode")) {
    QString code;
    QVariant arg;
    if (!detail::decodeUrlUnicodeToText(input, &result.text, &code, &arg))
      return decodeFailure(code, arg);
    result.ok = true;
    return result;
  }
  if (formatId == QLatin1String("utf16")) {
    QString code;
    QVariant arg;
    if (!detail::decodeUtf16UnitsToText(input, &result.text, &code, &arg))
      return decodeFailure(code, arg);
    result.ok = true;
    return result;
  }
  if (formatId == QLatin1String("utf32")) {
    QString code;
    QVariant arg;
    if (!detail::decodeUtf32UnitsToText(input, &result.text, &code, &arg))
      return decodeFailure(code, arg);
    result.ok = true;
    return result;
  }
  return decodeFailure(QStringLiteral("unsupportedFormat"));
}

TextEncodeOutcome encodeTextFormat(const QString &text, const QString &formatId) {
  TextEncodeOutcome result;
  if (formatId == QLatin1String("text")) {
    result.ok = true;
    result.text = text;
    return result;
  }
  if (formatId == QLatin1String("uescape"))
    result.text = detail::encodeUnicodeEscapeText(text, false);
  else if (formatId == QLatin1String("ubraces"))
    result.text = detail::encodeUnicodeEscapeText(text, true);
  else if (formatId == QLatin1String("html"))
    result.text = encodeHtmlText(text);
  else if (formatId == QLatin1String("unicode"))
    result.text = encodeUnicodePointsText(text);
  else if (formatId == QLatin1String("urlunicode"))
    result.text = detail::encodeUrlUnicodeFromText(text);
  else if (formatId == QLatin1String("utf16"))
    result.text = detail::encodeUtf16UnitsFromText(text);
  else if (formatId == QLatin1String("utf32"))
    result.text = detail::encodeUtf32UnitsFromText(text);
  else
    return encodeFailure(QStringLiteral("unsupportedFormat"));
  result.ok = true;
  return result;
}

} // namespace FFChan::textcodec
