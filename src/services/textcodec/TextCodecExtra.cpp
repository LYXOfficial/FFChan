#include "services/textcodec/TextCodecInternal.h"
#include "services/textcodec/TextCodecHelpers.h"

#include <QStringList>
#include <QStringConverter>
#include <utility>

namespace FFChan::textcodec::detail {
namespace {

QString percentHex(uint value) {
  const char *digits = "0123456789ABCDEF";
  return QString(QChar('%')) + QChar(digits[value >> 4]) + QChar(digits[value & 0x0F]);
}

QString unicodeUnitHex(uint value) {
  const char *digits = "0123456789ABCDEF";
  QString out(QLatin1String("%u"));
  for (int shift = 12; shift >= 0; shift -= 4)
    out += QChar(digits[(value >> static_cast<unsigned>(shift)) & 0x0F]);
  return out;
}

bool appendLiteral(QByteArray *out, const QString &input, int *index, QString *errorCode, QVariant *errorArg) {
  const QChar c = input.at(*index);
  if (c.isHighSurrogate()) {
    if (*index + 1 < input.size() && input.at(*index + 1).isLowSurrogate()) {
      appendUtf8(*out, QChar::surrogateToUcs4(c, input.at(++(*index))));
      return true;
    }
    *errorCode = QStringLiteral("invalidUtf16");
    *errorArg = *index + 1;
    return false;
  }
  if (c.isLowSurrogate()) {
    *errorCode = QStringLiteral("invalidUtf16");
    *errorArg = *index + 1;
    return false;
  }
  appendUtf8(*out, c.unicode());
  return true;
}

bool appendLiteralText(QString *out, const QString &input, int *index, QString *errorCode, QVariant *errorArg) {
  const QChar c = input.at(*index);
  if (c.isHighSurrogate()) {
    if (*index + 1 < input.size() && input.at(*index + 1).isLowSurrogate()) {
      *out += c;
      *out += input.at(++(*index));
      return true;
    }
    *errorCode = QStringLiteral("invalidUtf16");
    *errorArg = *index + 1;
    return false;
  }
  if (c.isLowSurrogate()) {
    *errorCode = QStringLiteral("invalidUtf16");
    *errorArg = *index + 1;
    return false;
  }
  *out += c;
  return true;
}

bool parseUrlUnicodeUnit(const QString &input, int pos, uint *value) {
  if (pos + 5 >= input.size() || input.at(pos) != QLatin1Char('%') ||
      (input.at(pos + 1) != QLatin1Char('u') && input.at(pos + 1) != QLatin1Char('U')))
    return false;
  uint parsed = 0;
  for (int k = 2; k <= 5; ++k) {
    const int digit = hexDigit(input.at(pos + k));
    if (digit < 0)
      return false;
    parsed = (parsed << 4) | static_cast<uint>(digit);
  }
  *value = parsed;
  return true;
}

} // namespace

bool decodeQuotedPrintableText(const QString &input, QByteArray *out, QString *errorCode, QVariant *errorArg) {
  QByteArray result;
  for (int i = 0; i < input.size(); ++i) {
    const QChar c = input.at(i);
    if (c == QLatin1Char('=')) {
      if (i + 2 < input.size() && isHex(input.at(i + 1)) && isHex(input.at(i + 2))) {
        result.append(static_cast<char>((static_cast<unsigned>(hexDigit(input.at(i + 1))) << 4u) | static_cast<unsigned>(hexDigit(input.at(i + 2)))));
        i += 2;
        continue;
      }
      if (i + 1 < input.size() && input.at(i + 1) == QLatin1Char('\n')) {
        ++i; // soft line break
        continue;
      }
      if (i + 2 < input.size() && input.at(i + 1) == QLatin1Char('\r') &&
          input.at(i + 2) == QLatin1Char('\n')) {
        i += 2; // soft line break
        continue;
      }
      *errorCode = QStringLiteral("invalidQuotedPrintable");
      *errorArg = i + 1;
      return false;
    }
    if (c.unicode() < 0x80) {
      result.append(static_cast<char>(c.unicode()));
    } else if (!appendLiteral(&result, input, &i, errorCode, errorArg)) {
      return false;
    }
  }
  *out = std::move(result);
  return true;
}

QString encodeQuotedPrintableText(const QByteArray &bytes) {
  QString out;
  QString line;
  auto appendToken = [&](const QString &token) {
    if (line.size() + token.size() > 75) {
      if (line.endsWith(QLatin1Char(' '))) {
        line.chop(1);
        line += QLatin1String("=20");
      }
      out += line + QLatin1String("=\r\n");
      line.clear();
    }
    line += token;
  };
  for (const char raw : bytes) {
    const auto b = static_cast<uchar>(raw);
    if (b == '=' || b < 0x20 || b > 0x7E) {
      QString token = percentHex(b);
      token[0] = QLatin1Char('=');
      appendToken(token);
    } else {
      appendToken(QString(QChar(static_cast<ushort>(b))));
    }
  }
  if (line.endsWith(QLatin1Char(' '))) {
    line.chop(1);
    line += QLatin1String("=20");
  }
  out += line;
  return out;
}

bool decodeUrlFormText(const QString &input, QByteArray *out, QString *errorCode, QVariant *errorArg) {
  QByteArray result;
  for (int i = 0; i < input.size(); ++i) {
    const QChar c = input.at(i);
    if (c == QLatin1Char('%')) {
      if (i + 2 >= input.size() || !isHex(input.at(i + 1)) || !isHex(input.at(i + 2))) {
        *errorCode = QStringLiteral("invalidUrl");
        *errorArg = i + 1;
        return false;
      }
      result.append(static_cast<char>((static_cast<unsigned>(hexDigit(input.at(i + 1))) << 4u) | static_cast<unsigned>(hexDigit(input.at(i + 2)))));
      i += 2;
    } else if (c == QLatin1Char('+')) {
      result.append(' ');
    } else if (!appendLiteral(&result, input, &i, errorCode, errorArg)) {
      return false;
    }
  }
  *out = std::move(result);
  return true;
}

QString encodeUrlFormText(const QByteArray &bytes) {
  QString out;
  out.reserve(bytes.size() * 3);
  for (const char raw : bytes) {
    const auto b = static_cast<uchar>(raw);
    const bool unreserved = (b >= 'A' && b <= 'Z') || (b >= 'a' && b <= 'z') || (b >= '0' && b <= '9') ||
                            b == '-' || b == '.' || b == '_' || b == '~';
    if (unreserved)
      out += QChar(static_cast<ushort>(b));
    else if (b == ' ')
      out += QLatin1Char('+');
    else
      out += percentHex(b);
  }
  return out;
}

bool decodeUrlUnicodeToText(const QString &input, QString *text, QString *errorCode, QVariant *errorArg) {
  QString result;
  QByteArray pending;
  auto flush = [&]() {
    if (pending.isEmpty())
      return true;
    QStringDecoder decoder(QStringDecoder::Utf8, QStringDecoder::Flag::Stateless);
    const QString decoded = decoder.decode(pending);
    if (decoder.hasError()) {
      *errorCode = QStringLiteral("invalidUrlUnicode");
      return false;
    }
    result += decoded;
    pending.clear();
    return true;
  };
  for (int i = 0; i < input.size(); ++i) {
    const QChar c = input.at(i);
    if (c != QLatin1Char('%')) {
      if (!flush())
        return false;
      if (!appendLiteralText(&result, input, &i, errorCode, errorArg))
        return false;
      continue;
    }
    if (i + 1 < input.size() && (input.at(i + 1) == QLatin1Char('u') || input.at(i + 1) == QLatin1Char('U'))) {
      if (!flush())
        return false;
      uint value = 0;
      if (!parseUrlUnicodeUnit(input, i, &value)) {
        *errorCode = QStringLiteral("invalidUrlUnicode");
        *errorArg = i + 1;
        return false;
      }
      if (value >= 0xD800 && value <= 0xDBFF) {
        uint low = 0;
        if (!parseUrlUnicodeUnit(input, i + 6, &low) || low < 0xDC00 || low > 0xDFFF) {
          *errorCode = QStringLiteral("invalidUrlUnicode");
          *errorArg = i + 1;
          return false;
        }
        result += QChar(static_cast<ushort>(value));
        result += QChar(static_cast<ushort>(low));
        i += 11;
        continue;
      }
      if (value >= 0xDC00 && value <= 0xDFFF) {
        *errorCode = QStringLiteral("invalidUrlUnicode");
        *errorArg = i + 1;
        return false;
      }
      result += QChar(static_cast<ushort>(value));
      i += 5;
      continue;
    }
    if (i + 2 >= input.size() || !isHex(input.at(i + 1)) || !isHex(input.at(i + 2))) {
      *errorCode = QStringLiteral("invalidUrlUnicode");
      *errorArg = i + 1;
      return false;
    }
    pending.append(static_cast<char>((static_cast<unsigned>(hexDigit(input.at(i + 1))) << 4u) | static_cast<unsigned>(hexDigit(input.at(i + 2)))));
    i += 2;
  }
  if (!flush())
    return false;
  *text = std::move(result);
  return true;
}

QString encodeUrlUnicodeFromText(const QString &text) {
  QString out;
  for (const QChar c : text) {
    const ushort u = c.unicode();
    const bool safe = (u >= 'A' && u <= 'Z') || (u >= 'a' && u <= 'z') || (u >= '0' && u <= '9') ||
                      u == '@' || u == '*' || u == '_' || u == '+' || u == '-' || u == '.' || u == '/';
    if (safe)
      out += c;
    else if (u <= 0xFF)
      out += percentHex(static_cast<uchar>(u));
    else
      out += unicodeUnitHex(u);
  }
  return out;
}

bool decodeUtf16UnitsToText(const QString &input, QString *text, QString *errorCode, QVariant *errorArg) {
  QVector<ushort> units;
  for (const Token &token : tokenize(input)) {
    if (token.text.size() > 4) {
      *errorCode = QStringLiteral("invalidUtf16");
      *errorArg = token.text;
      return false;
    }
    uint value = 0;
    for (const QChar c : token.text) {
      const int digit = hexDigit(c);
      if (digit < 0) {
        *errorCode = QStringLiteral("invalidUtf16");
        *errorArg = token.text;
        return false;
      }
      value = (value << 4) | static_cast<uint>(digit);
    }
    if (value > 0xFFFF) {
      *errorCode = QStringLiteral("invalidUtf16");
      *errorArg = token.text;
      return false;
    }
    units.append(static_cast<ushort>(value));
  }
  for (int i = 0; i < units.size(); ++i) {
    const ushort unit = units.at(i);
    if (unit >= 0xD800 && unit <= 0xDBFF) {
      if (i + 1 >= units.size() || units.at(i + 1) < 0xDC00 || units.at(i + 1) > 0xDFFF) {
        *errorCode = QStringLiteral("invalidUtf16");
        *errorArg = QString::number(i + 1);
        return false;
      }
      ++i;
    } else if (unit >= 0xDC00 && unit <= 0xDFFF) {
      *errorCode = QStringLiteral("invalidUtf16");
      *errorArg = QString::number(i + 1);
      return false;
    }
  }
  QString result;
  result.reserve(units.size());
  for (const ushort unit : units)
    result += QChar(unit);
  *text = std::move(result);
  return true;
}

QString encodeUtf16UnitsFromText(const QString &text) {
  QStringList parts;
  parts.reserve(text.size());
  for (const QChar c : text)
    parts.append(QString::number(c.unicode(), 16).rightJustified(4, QLatin1Char('0')).toUpper());
  return parts.join(QLatin1Char(' '));
}

bool decodeUtf32UnitsToText(const QString &input, QString *text, QString *errorCode, QVariant *errorArg) {
  QString result;
  for (const Token &token : tokenize(input)) {
    if (token.text.size() > 8) {
      *errorCode = QStringLiteral("invalidUtf32");
      *errorArg = token.text;
      return false;
    }
    uint cp = 0;
    for (const QChar c : token.text) {
      const int digit = hexDigit(c);
      if (digit < 0) {
        *errorCode = QStringLiteral("invalidUtf32");
        *errorArg = token.text;
        return false;
      }
      cp = (cp << 4) | static_cast<uint>(digit);
    }
    if (cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) {
      *errorCode = QStringLiteral("invalidUtf32");
      *errorArg = token.text;
      return false;
    }
    if (cp <= 0xFFFF) {
      result += QChar(static_cast<ushort>(cp));
    } else {
      const uint v = cp - 0x10000;
      result += QChar(static_cast<ushort>(0xD800 + (v >> 10)));
      result += QChar(static_cast<ushort>(0xDC00 + (v & 0x3FF)));
    }
  }
  *text = std::move(result);
  return true;
}

QString encodeUtf32UnitsFromText(const QString &text) {
  QStringList parts;
  const QList<uint> codePoints = text.toUcs4();
  parts.reserve(codePoints.size());
  for (uint cp : codePoints)
    parts.append(QString::number(cp, 16).rightJustified(8, QLatin1Char('0')).toUpper());
  return parts.join(QLatin1Char(' '));
}

} // namespace FFChan::textcodec::detail
