#include "services/textcodec/TextCodecInternal.h"
#include "services/textcodec/TextCodecHelpers.h"

#include <cstring>
#include <utility>

namespace FFChan::textcodec::detail {
namespace {

const char kZ85Alphabet[] =
    "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ.-:+=^!/*?&<>()[]{}@%$#";
const char kBase91Alphabet[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789!#$%&()*+,./:;<=>?@[]^_`{|}~\"";

} // namespace

bool decodeAscii85Text(const QString &input, QByteArray *out, QString *errorCode, QVariant *errorArg) {
  QString body = input.trimmed();
  if (body.startsWith(QLatin1String("<~")) && body.endsWith(QLatin1String("~>")))
    body = body.mid(2, body.size() - 4);
  QByteArray result;
  quint64 value = 0;
  int count = 0;
  for (int i = 0; i < body.size(); ++i) {
    const QChar c = body.at(i);
    if (c.isSpace())
      continue;
    if (c == QLatin1Char('z')) {
      if (count != 0) {
        *errorCode = QStringLiteral("invalidBase85");
        *errorArg = i + 1;
        return false;
      }
      result.append(QByteArray(4, '\0'));
      continue;
    }
    if (c < QLatin1Char('!') || c > QLatin1Char('u')) {
      *errorCode = QStringLiteral("invalidBase85");
      *errorArg = i + 1;
      return false;
    }
    value = value * 85 + static_cast<quint64>(c.unicode() - '!');
    ++count;
    if (count == 5) {
      if (value > 0xFFFFFFFFULL) {
        *errorCode = QStringLiteral("invalidBase85");
        *errorArg = i + 1;
        return false;
      }
      result.append(static_cast<char>((value >> 24) & 0xFF));
      result.append(static_cast<char>((value >> 16) & 0xFF));
      result.append(static_cast<char>((value >> 8) & 0xFF));
      result.append(static_cast<char>(value & 0xFF));
      value = 0;
      count = 0;
    }
  }
  if (count == 1) {
    *errorCode = QStringLiteral("invalidBase85");
    *errorArg = body.size();
    return false;
  }
  if (count > 1) {
    for (int i = count; i < 5; ++i)
      value = value * 85 + 84;
    if (value > 0xFFFFFFFFULL) {
      *errorCode = QStringLiteral("invalidBase85");
      *errorArg = body.size();
      return false;
    }
    for (int i = 0; i < count - 1; ++i)
      result.append(static_cast<char>((value >> static_cast<unsigned>(24 - i * 8)) & 0xFF));
  }
  *out = std::move(result);
  return true;
}

QString encodeAscii85Text(const QByteArray &bytes) {
  QString out;
  for (int i = 0; i < bytes.size(); i += 4) {
    const int take = static_cast<int>(qMin<qsizetype>(bytes.size() - i, 4));
    quint32 value = 0;
    for (int k = 0; k < 4; ++k)
      value = (value << 8) | static_cast<quint32>(k < take ? static_cast<uchar>(bytes.at(i + k)) : 0);
    if (take == 4 && value == 0) {
      out += QLatin1Char('z');
      continue;
    }
    char chars[5];
    for (int k = 4; k >= 0; --k) {
      chars[k] = static_cast<char>(value % 85 + '!');
      value /= 85;
    }
    const int count = take == 4 ? 5 : take + 1;
    for (int k = 0; k < count; ++k)
      out += QLatin1Char(chars[k]);
  }
  return out;
}

bool decodeZ85Text(const QString &input, QByteArray *out, QString *errorCode, QVariant *errorArg) {
  QString clean;
  for (const QChar c : input) {
    if (!c.isSpace())
      clean += c;
  }
  if (clean.size() % 5 != 0) {
    *errorCode = QStringLiteral("invalidZ85Length");
    *errorArg = clean.size();
    return false;
  }
  QByteArray result;
  for (int i = 0; i < clean.size(); i += 5) {
    quint64 value = 0;
    for (int k = 0; k < 5; ++k) {
      const char ch = clean.at(i + k).toLatin1();
      const char *found = ch != '\0' ? std::strchr(kZ85Alphabet, ch) : nullptr;
      if (!found) {
        *errorCode = QStringLiteral("invalidBase85");
        *errorArg = i + k + 1;
        return false;
      }
      value = value * 85 + static_cast<quint64>(found - kZ85Alphabet);
    }
    if (value > 0xFFFFFFFFULL) {
      *errorCode = QStringLiteral("invalidBase85");
      *errorArg = i + 5;
      return false;
    }
    result.append(static_cast<char>((value >> 24) & 0xFF));
    result.append(static_cast<char>((value >> 16) & 0xFF));
    result.append(static_cast<char>((value >> 8) & 0xFF));
    result.append(static_cast<char>(value & 0xFF));
  }
  *out = std::move(result);
  return true;
}

QString encodeZ85Text(const QByteArray &bytes, QString *errorCode, QVariant *errorArg) {
  if (bytes.size() % 4 != 0) {
    *errorCode = QStringLiteral("invalidZ85Length");
    *errorArg = bytes.size();
    return QString();
  }
  QString out;
  for (int i = 0; i < bytes.size(); i += 4) {
    quint32 value = (static_cast<quint32>(static_cast<uchar>(bytes.at(i))) << 24) |
                    (static_cast<quint32>(static_cast<uchar>(bytes.at(i + 1))) << 16) |
                    (static_cast<quint32>(static_cast<uchar>(bytes.at(i + 2))) << 8) |
                    static_cast<quint32>(static_cast<uchar>(bytes.at(i + 3)));
    char chars[5];
    for (int k = 4; k >= 0; --k) {
      chars[k] = kZ85Alphabet[value % 85];
      value /= 85;
    }
    for (int k = 0; k < 5; ++k)
      out += QLatin1Char(chars[k]);
  }
  return out;
}

int base91Value(QChar c) {
  const char ch = c.toLatin1();
  if (ch == '\0')
    return -1;
  const char *found = std::strchr(kBase91Alphabet, ch);
  return found ? static_cast<int>(found - kBase91Alphabet) : -1;
}

bool decodeBase91Text(const QString &input, QByteArray *out, QString *errorCode, QVariant *errorArg) {
  QByteArray result;
  quint32 buffer = 0;
  int bits = 0;
  int value = -1;
  for (int i = 0; i < input.size(); ++i) {
    const QChar c = input.at(i);
    if (c.isSpace())
      continue;
    const int digit = base91Value(c);
    if (digit < 0) {
      *errorCode = QStringLiteral("invalidBase91");
      *errorArg = i + 1;
      return false;
    }
    if (value < 0) {
      value = digit;
    } else {
      value += digit * 91;
      buffer |= static_cast<quint32>(value) << static_cast<unsigned>(bits);
      bits += (static_cast<unsigned>(value) & 8191u) > 88 ? 13 : 14;
      while (bits >= 8) {
        result.append(static_cast<char>(buffer & 0xFF));
        buffer >>= 8;
        bits -= 8;
      }
      value = -1;
    }
  }
  if (value >= 0)
    result.append(static_cast<char>((buffer | (static_cast<quint32>(value) << static_cast<unsigned>(bits))) & 0xFF));
  *out = std::move(result);
  return true;
}

QString encodeBase91Text(const QByteArray &bytes) {
  QString out;
  quint32 buffer = 0;
  int bits = 0;
  for (const char raw : bytes) {
    buffer |= static_cast<quint32>(static_cast<uchar>(raw)) << static_cast<unsigned>(bits);
    bits += 8;
    if (bits > 13) {
      quint32 value = buffer & 8191;
      if (value > 88) {
        buffer >>= 13;
        bits -= 13;
      } else {
        value = buffer & 16383;
        buffer >>= 14;
        bits -= 14;
      }
      out += QLatin1Char(kBase91Alphabet[value % 91]);
      out += QLatin1Char(kBase91Alphabet[value / 91]);
    }
  }
  if (bits > 0) {
    out += QLatin1Char(kBase91Alphabet[buffer % 91]);
    if (bits > 7 || buffer > 90)
      out += QLatin1Char(kBase91Alphabet[buffer / 91]);
  }
  return out;
}

} // namespace FFChan::textcodec::detail
