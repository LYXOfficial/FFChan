#include "services/textcodec/TextCodecInternal.h"
#include "services/textcodec/TextCodecHelpers.h"
#include <utility>

namespace FFChan::textcodec::detail {

bool decodeEscapeText(const QString &input, QByteArray *out, QString *errorCode, QVariant *errorArg) {
  QByteArray result;
  for (int i = 0; i < input.size(); ++i) {
    const QChar c = input.at(i);
    if (c != QLatin1Char('\\')) {
      if (c.isHighSurrogate() && i + 1 < input.size() && input.at(i + 1).isLowSurrogate())
        appendUtf8(result, QChar::surrogateToUcs4(c, input.at(++i)));
      else
        appendUtf8(result, c.unicode());
      continue;
    }
    const int escapePos = i + 1;
    if (++i >= input.size()) {
      *errorCode = QStringLiteral("invalidEscape");
      *errorArg = escapePos;
      return false;
    }
    const QChar e = input.at(i);
    auto invalid = [&]() {
      *errorCode = QStringLiteral("invalidEscape");
      *errorArg = escapePos;
      return false;
    };
    switch (e.unicode()) {
    case '\\':
      result.append('\\');
      break;
    case '\'':
      result.append('\'');
      break;
    case '"':
      result.append('"');
      break;
    case '?':
      result.append('?');
      break;
    case 'a':
      result.append('\a');
      break;
    case 'b':
      result.append('\b');
      break;
    case 'f':
      result.append('\f');
      break;
    case 'n':
      result.append('\n');
      break;
    case 'r':
      result.append('\r');
      break;
    case 't':
      result.append('\t');
      break;
    case 'v':
      result.append('\v');
      break;
    case '0':
    case '1':
    case '2':
    case '3':
    case '4':
    case '5':
    case '6':
    case '7': {
      uint value = static_cast<uint>(e.unicode() - '0');
      int digits = 1;
      while (digits < 3 && i + 1 < input.size() && input.at(i + 1) >= QLatin1Char('0') &&
             input.at(i + 1) <= QLatin1Char('7')) {
        value = value * 8 + static_cast<uint>(input.at(++i).unicode() - '0');
        ++digits;
      }
      if (value > 0xFF) {
        *errorCode = QStringLiteral("invalidEscapeCodePoint");
        *errorArg = escapePos;
        return false;
      }
      result.append(static_cast<char>(value));
      break;
    }
    case 'x': {
      if (i + 1 < input.size() && input.at(i + 1) == QLatin1Char('{')) {
        uint cp = 0;
        int digits = 0;
        int j = i + 2;
        while (j < input.size() && isHex(input.at(j)) && digits < 6) {
          cp = cp * 16 + static_cast<uint>(hexDigit(input.at(j)));
          ++j;
          ++digits;
        }
        if (digits == 0 || j >= input.size() || input.at(j) != QLatin1Char('}') || cp > 0x10FFFF)
          return invalid();
        appendUtf8(result, cp);
        i = j;
        break;
      }
      uint value = 0;
      int digits = 0;
      while (digits < 2 && i + 1 < input.size() && isHex(input.at(i + 1))) {
        value = value * 16 + static_cast<uint>(hexDigit(input.at(++i)));
        ++digits;
      }
      if (digits == 0)
        return invalid();
      result.append(static_cast<char>(value));
      break;
    }
    case 'u': {
      if (i + 1 < input.size() && input.at(i + 1) == QLatin1Char('{')) {
        uint cp = 0;
        int digits = 0;
        int j = i + 2;
        while (j < input.size() && isHex(input.at(j)) && digits < 6) {
          cp = cp * 16 + static_cast<uint>(hexDigit(input.at(j)));
          ++j;
          ++digits;
        }
        if (digits == 0 || j >= input.size() || input.at(j) != QLatin1Char('}') || cp > 0x10FFFF)
          return invalid();
        appendUtf8(result, cp);
        i = j;
        break;
      }
      uint value = 0;
      for (int k = 0; k < 4; ++k) {
        if (i + 1 >= input.size() || !isHex(input.at(i + 1)))
          return invalid();
        value = value * 16 + static_cast<uint>(hexDigit(input.at(++i)));
      }
      if (value >= 0xD800 && value <= 0xDBFF) {
        if (i + 6 >= input.size() || input.at(i + 1) != QLatin1Char('\\') ||
            input.at(i + 2) != QLatin1Char('u'))
          return invalid();
        uint low = 0;
        for (int k = 0; k < 4; ++k) {
          const QChar lc = input.at(i + 3 + k);
          if (!isHex(lc))
            return invalid();
          low = low * 16 + static_cast<uint>(hexDigit(lc));
        }
        if (low < 0xDC00 || low > 0xDFFF)
          return invalid();
        i += 6;
        appendUtf8(result, 0x10000 + ((value - 0xD800) << 10) + (low - 0xDC00));
      } else if (value >= 0xDC00 && value <= 0xDFFF) {
        return invalid();
      } else {
        appendUtf8(result, value);
      }
      break;
    }
    case 'U': {
      uint value = 0;
      for (int k = 0; k < 8; ++k) {
        if (i + 1 >= input.size() || !isHex(input.at(i + 1)))
          return invalid();
        value = value * 16 + static_cast<uint>(hexDigit(input.at(++i)));
      }
      if (value > 0x10FFFF || (value >= 0xD800 && value <= 0xDFFF))
        return invalid();
      appendUtf8(result, value);
      break;
    }
    default:
      return invalid();
    }
  }
  *out = std::move(result);
  return true;
}

QString encodeEscapeText(const QByteArray &bytes) {
  QString out;
  out.reserve(bytes.size() * 4);
  for (const char raw : bytes) {
    const auto b = static_cast<uchar>(raw);
    switch (b) {
    case '\\':
      out += QLatin1String("\\\\");
      break;
    case '\n':
      out += QLatin1String("\\n");
      break;
    case '\r':
      out += QLatin1String("\\r");
      break;
    case '\t':
      out += QLatin1String("\\t");
      break;
    case '\b':
      out += QLatin1String("\\b");
      break;
    case '\f':
      out += QLatin1String("\\f");
      break;
    case '\v':
      out += QLatin1String("\\v");
      break;
    case '\a':
      out += QLatin1String("\\a");
      break;
    default:
      if (b >= 0x20 && b <= 0x7E) {
        out += QLatin1Char(static_cast<char>(b));
      } else {
        out += QLatin1String("\\x");
        out += QString::number(b, 16).rightJustified(2, QLatin1Char('0')).toUpper();
      }
      break;
    }
  }
  return out;
}

QString encodeUnicodeEscapeText(const QString &text, bool braces) {
  QString out;
  const char *hex = "0123456789ABCDEF";
  for (uint cp : text.toUcs4()) {
    switch (cp) {
    case '\\':
      out += QLatin1String("\\\\");
      continue;
    case '"':
      out += QLatin1String("\\\"");
      continue;
    case '\n':
      out += QLatin1String("\\n");
      continue;
    case '\r':
      out += QLatin1String("\\r");
      continue;
    case '\t':
      out += QLatin1String("\\t");
      continue;
    case '\b':
      out += QLatin1String("\\b");
      continue;
    case '\f':
      out += QLatin1String("\\f");
      continue;
    default:
      break;
    }
    if (cp >= 0x20 && cp <= 0x7E) {
      out += QLatin1Char(static_cast<char>(cp));
      continue;
    }
    if (braces) {
      out += QLatin1String("\\u{");
      out += QString::number(cp, 16).toUpper();
      out += QLatin1Char('}');
      continue;
    }
    auto appendUnit = [&](uint unit) {
      out += QLatin1String("\\u");
      for (int shift = 12; shift >= 0; shift -= 4)
        out += QLatin1Char(hex[(unit >> static_cast<unsigned>(shift)) & 0xF]);
    };
    if (cp <= 0xFFFF) {
      appendUnit(cp);
    } else {
      const uint v = cp - 0x10000;
      appendUnit(0xD800 + (v >> 10));
      appendUnit(0xDC00 + (v & 0x3FF));
    }
  }
  return out;
}

} // namespace FFChan::textcodec::detail
