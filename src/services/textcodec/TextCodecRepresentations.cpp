#include "services/textcodec/TextCodecInternal.h"
#include "services/textcodec/TextCodecHelpers.h"

#include <QStringList>
#include <utility>

namespace FFChan::textcodec {
namespace {

using namespace detail;

bool decodeHex(const QString &input, QByteArray *out, QString *errorCode, QVariant *errorArg) {
  QByteArray result;
  int high = -1;
  int highPos = -1;
  bool tokenStart = true;
  for (int i = 0; i < input.size(); ++i) {
    const QChar c = input.at(i);
    if (isHexSeparator(c)) {
      tokenStart = true;
      continue;
    }
    if (tokenStart && c == QLatin1Char('0') && i + 1 < input.size() &&
        (input.at(i + 1) == QLatin1Char('x') || input.at(i + 1) == QLatin1Char('X'))) {
      ++i;
      continue;
    }
    const int v = hexDigit(c);
    if (v < 0) {
      *errorCode = QStringLiteral("invalidHex");
      *errorArg = i + 1;
      return false;
    }
    tokenStart = false;
    if (high < 0) {
      high = v;
      highPos = i;
    } else {
      result.append(static_cast<char>((static_cast<unsigned>(high) << 4u) | static_cast<unsigned>(v)));
      high = -1;
    }
  }
  if (high >= 0) {
    *errorCode = QStringLiteral("oddHexDigits");
    *errorArg = highPos + 1;
    return false;
  }
  *out = std::move(result);
  return true;
}

bool decodeNumbers(const QString &input, int radix, QByteArray *out, QString *errorCode, QVariant *errorArg) {
  QByteArray result;
  const QVector<Token> tokens = tokenize(input);
  if (radix == 2) {
    QString bits;
    for (const Token &token : tokens) {
      QString body = token.text;
      if (body.startsWith(QLatin1String("0b"), Qt::CaseInsensitive))
        body = body.mid(2);
      if (body.isEmpty()) {
        *errorCode = QStringLiteral("invalidBinary");
        *errorArg = token.pos + 1;
        return false;
      }
      for (int i = 0; i < body.size(); ++i) {
        const QChar c = body.at(i);
        if (c != QLatin1Char('0') && c != QLatin1Char('1')) {
          *errorCode = QStringLiteral("invalidBinary");
          *errorArg = token.pos + i + 1;
          return false;
        }
        bits.append(c);
      }
    }
    if (bits.size() % 8 != 0) {
      *errorCode = QStringLiteral("invalidBinaryLength");
      *errorArg = bits.size();
      return false;
    }
    for (int i = 0; i < bits.size(); i += 8) {
      uint value = 0;
      for (int k = 0; k < 8; ++k)
        value = (value << 1u) | (bits.at(i + k) == QLatin1Char('1') ? 1u : 0u);
      result.append(static_cast<char>(value));
    }
    *out = std::move(result);
    return true;
  }

  for (const Token &token : tokens) {
    QString number = token.text;
    if (radix == 8 && number.startsWith(QLatin1String("0o"), Qt::CaseInsensitive))
      number = number.mid(2);
    else if (radix == 10 && number.startsWith(QLatin1Char('+')))
      number = number.mid(1);
    if (number.isEmpty()) {
      *errorCode = QStringLiteral("invalidNumber");
      *errorArg = token.text;
      return false;
    }
    qlonglong value = 0;
    for (int i = 0; i < number.size(); ++i) {
      const int digit = hexDigit(number.at(i));
      if (digit < 0 || digit >= radix) {
        *errorCode = QStringLiteral("invalidNumber");
        *errorArg = token.text;
        return false;
      }
      value = value * radix + digit;
      if (value > 0xFFFFFFFFLL) {
        *errorCode = QStringLiteral("numberOutOfRange");
        *errorArg = token.text;
        return false;
      }
    }
    if (value > 255) {
      *errorCode = QStringLiteral("numberOutOfRange");
      *errorArg = token.text;
      return false;
    }
    result.append(static_cast<char>(value));
  }
  *out = std::move(result);
  return true;
}

QString encodeHex(const QByteArray &bytes, bool uppercase, bool prefix, bool separate) {
  const char *digits = uppercase ? "0123456789ABCDEF" : "0123456789abcdef";
  QString out;
  out.reserve(bytes.size() * (prefix ? 5 : separate ? 3 : 2));
  for (int i = 0; i < bytes.size(); ++i) {
    const auto b = static_cast<uchar>(bytes.at(i));
    if (i > 0 && separate)
      out += QLatin1Char(' ');
    if (prefix)
      out += QLatin1String("0x");
    out += QLatin1Char(digits[b >> 4]);
    out += QLatin1Char(digits[b & 0x0F]);
  }
  return out;
}

QString encodeNumbers(const QByteArray &bytes, int radix) {
  QStringList parts;
  parts.reserve(bytes.size());
  for (const char raw : bytes) {
    const int value = static_cast<uchar>(raw);
    if (radix == 2)
      parts.append(QString::number(value, 2).rightJustified(8, QLatin1Char('0')));
    else
      parts.append(QString::number(value, radix));
  }
  return parts.join(QLatin1Char(' '));
}

QString encodeUrl(const QByteArray &bytes) {
  const char *hex = "0123456789ABCDEF";
  QString out;
  out.reserve(bytes.size() * 3);
  for (const char raw : bytes) {
    const auto b = static_cast<uchar>(raw);
    const bool unreserved = (b >= 'A' && b <= 'Z') || (b >= 'a' && b <= 'z') || (b >= '0' && b <= '9') ||
                            b == '-' || b == '.' || b == '_' || b == '~';
    if (unreserved) {
      out += QLatin1Char(static_cast<char>(b));
    } else {
      out += QLatin1Char('%');
      out += QLatin1Char(hex[b >> 4]);
      out += QLatin1Char(hex[b & 0x0F]);
    }
  }
  return out;
}

bool decodeUrl(const QString &input, QByteArray *out, QString *errorCode, QVariant *errorArg) {
  QByteArray result;
  for (int i = 0; i < input.size(); ++i) {
    const QChar c = input.at(i);
    if (c == QLatin1Char('%')) {
      if (i + 2 >= input.size()) {
        *errorCode = QStringLiteral("invalidUrl");
        *errorArg = i + 1;
        return false;
      }
      const int hi = hexDigit(input.at(i + 1));
      const int lo = hexDigit(input.at(i + 2));
      if (hi < 0 || lo < 0) {
        *errorCode = QStringLiteral("invalidUrl");
        *errorArg = i + 1;
        return false;
      }
      result.append(static_cast<char>((static_cast<unsigned>(hi) << 4u) | static_cast<unsigned>(lo)));
      i += 2;
    } else if (c.isHighSurrogate() && i + 1 < input.size() && input.at(i + 1).isLowSurrogate()) {
      appendUtf8(result, QChar::surrogateToUcs4(c, input.at(++i)));
    } else {
      appendUtf8(result, c.unicode());
    }
  }
  *out = std::move(result);
  return true;
}

} // namespace

DecodeOutcome decodeTextRepresentation(const QString &input, const QString &formatId, const Options &options) {
  Q_UNUSED(options);
  DecodeOutcome result;
  auto fail = [&](const QString &code, const QVariant &arg = QVariant()) {
    result.ok = false;
    result.errorCode = code;
    result.errorArg = arg;
    return result;
  };
  if (formatId == QLatin1String("hex") || formatId == QLatin1String("hexraw") || formatId == QLatin1String("hex0x") ||
      formatId == QLatin1String("base16")) {
    QString code;
    QVariant arg;
    if (!decodeHex(input, &result.bytes, &code, &arg))
      return fail(code, arg);
    result.ok = true;
    return result;
  }
  if (formatId == QLatin1String("dec") || formatId == QLatin1String("oct") || formatId == QLatin1String("bin")) {
    const int radix = formatId == QLatin1String("dec") ? 10 : formatId == QLatin1String("oct") ? 8 : 2;
    QString code;
    QVariant arg;
    if (!decodeNumbers(input, radix, &result.bytes, &code, &arg))
      return fail(code, arg);
    result.ok = true;
    return result;
  }
  if (formatId == QLatin1String("escape")) {
    QString code;
    QVariant arg;
    if (!detail::decodeEscapeText(input, &result.bytes, &code, &arg))
      return fail(code, arg);
    result.ok = true;
    return result;
  }
  if (formatId == QLatin1String("url")) {
    QString code;
    QVariant arg;
    if (!decodeUrl(input, &result.bytes, &code, &arg))
      return fail(code, arg);
    result.ok = true;
    return result;
  }
  if (formatId == QLatin1String("urlform")) {
    QString code;
    QVariant arg;
    if (!detail::decodeUrlFormText(input, &result.bytes, &code, &arg))
      return fail(code, arg);
    result.ok = true;
    return result;
  }
  if (formatId == QLatin1String("qp")) {
    QString code;
    QVariant arg;
    if (!detail::decodeQuotedPrintableText(input, &result.bytes, &code, &arg))
      return fail(code, arg);
    result.ok = true;
    return result;
  }
  return fail(QStringLiteral("unsupportedFormat"));
}

EncodeOutcome encodeTextRepresentation(const QByteArray &bytes, const QString &formatId, const Options &options) {
  EncodeOutcome result;
  result.ok = true;
  // "hex" and "base16" are the same plain hex dump under two ids.
  if (formatId == QLatin1String("hex") || formatId == QLatin1String("base16"))
    result.text = encodeHex(bytes, options.uppercase, false, options.spaced);
  else if (formatId == QLatin1String("hexraw"))
    result.text = encodeHex(bytes, options.uppercase, false, false);
  else if (formatId == QLatin1String("hex0x"))
    result.text = encodeHex(bytes, options.uppercase, true, true);
  else if (formatId == QLatin1String("dec"))
    result.text = encodeNumbers(bytes, 10);
  else if (formatId == QLatin1String("oct"))
    result.text = encodeNumbers(bytes, 8);
  else if (formatId == QLatin1String("bin"))
    result.text = encodeNumbers(bytes, 2);
  else if (formatId == QLatin1String("escape"))
    result.text = detail::encodeEscapeText(bytes);
  else if (formatId == QLatin1String("url"))
    result.text = encodeUrl(bytes);
  else if (formatId == QLatin1String("urlform"))
    result.text = detail::encodeUrlFormText(bytes);
  else if (formatId == QLatin1String("qp"))
    result.text = detail::encodeQuotedPrintableText(bytes);
  else {
    result.ok = false;
    result.errorCode = QStringLiteral("unsupportedFormat");
  }
  return result;
}

QString hexDump(const QByteArray &bytes, int maxBytes) { return detail::hexDump(bytes, maxBytes); }

} // namespace FFChan::textcodec
