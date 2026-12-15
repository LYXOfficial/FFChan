#include "services/textcodec/TextCodecInternal.h"
#include "services/textcodec/TextCodecHelpers.h"

#include <QStringList>

#include <cstring>
#include <utility>

namespace FFChan::textcodec {
namespace {

using namespace detail;

constexpr qint64 kBigIntBaseLimit = 8 * 1024;
constexpr qint64 kBigIntCharsLimit = 12 * 1024;

const char kBase64Alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
const char kBase64UrlAlphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
const char kBase32Alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ234567";
const char kBase32HexAlphabet[] = "0123456789ABCDEFGHIJKLMNOPQRSTUV";
const char kBase32CrockfordAlphabet[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
const char kBase36Alphabet[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";
const char kBase58BitcoinAlphabet[] = "123456789ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnopqrstuvwxyz";
const char kBase58RippleAlphabet[] = "rpshnaf39wBUDNEGHJKLM4PQRST7VWXYZ2bcdeCg65jkm8oFqi1tuvAxyz";
const char kBase58FlickrAlphabet[] = "123456789abcdefghijkmnopqrstuvwxyzABCDEFGHJKLMNPQRSTUVWXYZ";
const char kBase62Alphabet[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";
const char kBase45Alphabet[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ $%*+-./:";

int base64Value(QChar c) {
  const ushort u = c.unicode();
  if (u >= 'A' && u <= 'Z')
    return u - 'A';
  if (u >= 'a' && u <= 'z')
    return u - 'a' + 26;
  if (u >= '0' && u <= '9')
    return u - '0' + 52;
  if (u == '+')
    return 62;
  if (u == '/')
    return 63;
  if (u == '-')
    return 62;
  if (u == '_')
    return 63;
  return -1;
}


bool decodeBase64(const QString &input, bool urlSafe, QByteArray *out, QString *errorCode, QVariant *errorArg) {
  Q_UNUSED(urlSafe);
  QVector<int> values;
  int padding = 0;
  int originalPos = -1;
  for (int i = 0; i < input.size(); ++i) {
    const QChar c = input.at(i);
    if (c.isSpace())
      continue;
    if (c == QLatin1Char('=')) {
      if (originalPos < 0)
        originalPos = i;
      ++padding;
      continue;
    }
    if (padding > 0) {
      *errorCode = QStringLiteral("invalidBase64");
      *errorArg = i + 1;
      return false;
    }
    const int value = base64Value(c);
    if (value < 0) {
      *errorCode = QStringLiteral("invalidBase64");
      *errorArg = i + 1;
      return false;
    }
    values.append(value);
    if (originalPos < 0)
      originalPos = i;
  }
  if (values.isEmpty() && padding == 0) {
    out->clear();
    return true;
  }
  if (padding > 2) {
    *errorCode = QStringLiteral("invalidBase64Length");
    *errorArg = padding;
    return false;
  }
  const int dataSize = values.size();
  if (dataSize % 4 == 1 || (padding > 0 && (dataSize + padding) % 4 != 0)) {
    *errorCode = QStringLiteral("invalidBase64Length");
    *errorArg = dataSize;
    return false;
  }
  QByteArray result;
  result.reserve((dataSize * 3) / 4);
  for (int i = 0; i < dataSize; i += 4) {
    const int remain = dataSize - i;
    const int v0 = values.at(i);
    const int v1 = remain > 1 ? values.at(i + 1) : 0;
    const int v2 = remain > 2 ? values.at(i + 2) : 0;
    const int v3 = remain > 3 ? values.at(i + 3) : 0;
    const quint32 block = (static_cast<quint32>(v0) << 18) | (static_cast<quint32>(v1) << 12) |
                          (static_cast<quint32>(v2) << 6) | static_cast<quint32>(v3);
    result.append(static_cast<char>((block >> 16) & 0xFF));
    if (remain > 2)
      result.append(static_cast<char>((block >> 8) & 0xFF));
    if (remain > 3)
      result.append(static_cast<char>(block & 0xFF));
  }
  *out = std::move(result);
  return true;
}

QString encodeBase64(const QByteArray &bytes, bool urlSafe, bool padding) {
  const char *alphabet = urlSafe ? kBase64UrlAlphabet : kBase64Alphabet;
  QString out;
  out.reserve(((bytes.size() + 2) / 3) * 4);
  for (int i = 0; i < bytes.size(); i += 3) {
    const int remain = bytes.size() - i;
    const quint32 b0 = static_cast<uchar>(bytes.at(i));
    const quint32 b1 = remain > 1 ? static_cast<uchar>(bytes.at(i + 1)) : 0;
    const quint32 b2 = remain > 2 ? static_cast<uchar>(bytes.at(i + 2)) : 0;
    const quint32 block = (b0 << 16) | (b1 << 8) | b2;
    out += QLatin1Char(alphabet[(block >> 18) & 0x3F]);
    out += QLatin1Char(alphabet[(block >> 12) & 0x3F]);
    if (remain > 1)
      out += QLatin1Char(alphabet[(block >> 6) & 0x3F]);
    else if (padding)
      out += QLatin1Char('=');
    if (remain > 2)
      out += QLatin1Char(alphabet[block & 0x3F]);
    else if (padding)
      out += QLatin1Char('=');
  }
  return out;
}

int base32Value(QChar c, const char *alphabet, bool crockford) {
  QChar upper = c.toUpper();
  if (crockford) {
    if (upper == QLatin1Char('O'))
      upper = QLatin1Char('0');
    else if (upper == QLatin1Char('I') || upper == QLatin1Char('L'))
      upper = QLatin1Char('1');
  }
  for (int i = 0; i < 32; ++i) {
    if (upper == QLatin1Char(alphabet[i]))
      return i;
  }
  return -1;
}

bool decodeBase32(const QString &input, const char *alphabet, bool crockford, QByteArray *out, QString *errorCode,
                  QVariant *errorArg) {
  QByteArray result;
  quint64 buffer = 0;
  int bits = 0;
  bool padding = false;
  for (int i = 0; i < input.size(); ++i) {
    const QChar c = input.at(i);
    if (c.isSpace() || c == QLatin1Char('-') || c == QLatin1Char('_'))
      continue;
    if (c == QLatin1Char('=')) {
      padding = true;
      continue;
    }
    if (padding) {
      *errorCode = QStringLiteral("invalidBase32");
      *errorArg = i + 1;
      return false;
    }
    const int value = base32Value(c, alphabet, crockford);
    if (value < 0) {
      *errorCode = QStringLiteral("invalidBase32");
      *errorArg = i + 1;
      return false;
    }
    buffer = (buffer << 5) | static_cast<quint64>(value);
    bits += 5;
    if (bits >= 8) {
      bits -= 8;
      result.append(static_cast<char>((buffer >> static_cast<unsigned>(bits)) & 0xFF));
    }
  }
  if (bits >= 5 || (buffer & ((static_cast<quint64>(1) << static_cast<unsigned>(bits)) - 1)) != 0) {
    *errorCode = QStringLiteral("invalidBase32Length");
    *errorArg = input.size();
    return false;
  }
  *out = std::move(result);
  return true;
}

QString encodeBase32(const QByteArray &bytes, const char *alphabet, bool padding) {
  QString out;
  quint64 buffer = 0;
  int bits = 0;
  for (const char raw : bytes) {
    buffer = (buffer << 8) | static_cast<quint64>(static_cast<uchar>(raw));
    bits += 8;
    while (bits >= 5) {
      bits -= 5;
      out += QLatin1Char(alphabet[(buffer >> static_cast<unsigned>(bits)) & 0x1F]);
    }
  }
  if (bits > 0)
    out += QLatin1Char(alphabet[(buffer << static_cast<unsigned>(5 - bits)) & 0x1F]);
  if (padding) {
    while (out.size() % 8 != 0)
      out += QLatin1Char('=');
  }
  return out;
}

bool decodeBigInt(const QString &input, const char *alphabet, int base, QByteArray *out, QString *errorCode,
                  QVariant *errorArg) {
  if (input.size() > kBigIntCharsLimit) {
    *errorCode = QStringLiteral("bigBaseTooLarge");
    *errorArg = kBigIntBaseLimit / 1024;
    return false;
  }
  QString clean;
  clean.reserve(input.size());
  for (const QChar c : input) {
    if (!c.isSpace())
      clean += c;
  }
  int leadingZeros = 0;
  while (leadingZeros < clean.size() && clean.at(leadingZeros) == QLatin1Char(alphabet[0]))
    ++leadingZeros;
  QVector<uchar> number; // little-endian base-256
  for (int i = leadingZeros; i < clean.size(); ++i) {
    const char ch = clean.at(i).toLatin1();
    const char *found = ch != '\0' ? std::strchr(alphabet, ch) : nullptr;
    if (!found) {
      *errorCode = QStringLiteral("invalidBase%1").arg(base);
      *errorArg = i + 1;
      return false;
    }
    uint carry = static_cast<uint>(found - alphabet);
    for (int j = 0; j < number.size(); ++j) {
      const uint value = number[j] * base + carry;
      number[j] = static_cast<uchar>(value & 0xFF);
      carry = value >> 8;
    }
    while (carry > 0) {
      number.append(static_cast<uchar>(carry & 0xFF));
      carry >>= 8;
    }
  }
  QByteArray result;
  result.reserve(leadingZeros + number.size());
  for (int i = 0; i < leadingZeros; ++i)
    result.append('\0');
  for (int i = number.size() - 1; i >= 0; --i)
    result.append(static_cast<char>(number.at(i)));
  if (result.size() > kBigIntBaseLimit) {
    *errorCode = QStringLiteral("bigBaseTooLarge");
    *errorArg = kBigIntBaseLimit / 1024;
    return false;
  }
  *out = std::move(result);
  return true;
}

QString encodeBigInt(const QByteArray &bytes, const char *alphabet, int base, QString *errorCode, QVariant *errorArg) {
  if (bytes.isEmpty())
    return QString();
  if (bytes.size() > kBigIntBaseLimit) {
    if (errorCode)
      *errorCode = QStringLiteral("bigBaseTooLarge");
    if (errorArg)
      *errorArg = kBigIntBaseLimit / 1024;
    return QString();
  }
  int leadingZeros = 0;
  while (leadingZeros < bytes.size() && bytes.at(leadingZeros) == '\0')
    ++leadingZeros;
  QVector<int> digits; // little-endian base-|base|
  for (int i = leadingZeros; i < bytes.size(); ++i) {
    int carry = static_cast<uchar>(bytes.at(i));
    for (int j = 0; j < digits.size(); ++j) {
      const int value = digits[j] * 256 + carry;
      digits[j] = value % base;
      carry = value / base;
    }
    while (carry > 0) {
      digits.append(carry % base);
      carry /= base;
    }
  }
  QString result;
  result.reserve(leadingZeros + digits.size());
  for (int i = 0; i < leadingZeros; ++i)
    result += QLatin1Char(alphabet[0]);
  for (int i = digits.size() - 1; i >= 0; --i)
    result += QLatin1Char(alphabet[digits.at(i)]);
  return result;
}


int base45Value(QChar c) {
  const ushort u = c.unicode();
  for (int i = 0; i < 45; ++i) {
    if (kBase45Alphabet[i] == static_cast<char>(u))
      return i;
  }
  return -1;
}

bool decodeBase45(const QString &input, QByteArray *out, QString *errorCode, QVariant *errorArg) {
  QString clean;
  clean.reserve(input.size());
  for (const QChar c : input) {
    if (c == QLatin1Char('\r') || c == QLatin1Char('\n') || c == QLatin1Char('\t'))
      continue;
    clean += c;
  }
  QByteArray result;
  int index = 0;
  while (index < clean.size()) {
    const int remaining = clean.size() - index;
    if (remaining >= 3) {
      const int d0 = base45Value(clean.at(index));
      const int d1 = base45Value(clean.at(index + 1));
      const int d2 = base45Value(clean.at(index + 2));
      if (d0 < 0 || d1 < 0 || d2 < 0) {
        *errorCode = QStringLiteral("invalidBase45");
        *errorArg = index + 1;
        return false;
      }
      const uint value = static_cast<uint>(d0 + d1 * 45 + d2 * 45 * 45);
      if (value > 0xFFFF) {
        *errorCode = QStringLiteral("invalidBase45");
        *errorArg = index + 1;
        return false;
      }
      result.append(static_cast<char>((value >> 8) & 0xFF));
      result.append(static_cast<char>(value & 0xFF));
      index += 3;
    } else if (remaining == 2) {
      const int d0 = base45Value(clean.at(index));
      const int d1 = base45Value(clean.at(index + 1));
      if (d0 < 0 || d1 < 0) {
        *errorCode = QStringLiteral("invalidBase45");
        *errorArg = index + 1;
        return false;
      }
      const int value = d0 + d1 * 45;
      if (value > 0xFF) {
        *errorCode = QStringLiteral("invalidBase45");
        *errorArg = index + 1;
        return false;
      }
      result.append(static_cast<char>(value));
      index += 2;
    } else {
      *errorCode = QStringLiteral("invalidBase45");
      *errorArg = index + 1;
      return false;
    }
  }
  *out = std::move(result);
  return true;
}

QString encodeBase45(const QByteArray &bytes) {
  QString out;
  out.reserve((bytes.size() / 2) * 3 + (bytes.size() % 2) * 2);
  for (int i = 0; i < bytes.size(); i += 2) {
    if (i + 1 < bytes.size()) {
      uint value = (static_cast<uint>(static_cast<uchar>(bytes.at(i))) << 8u) | static_cast<uchar>(bytes.at(i + 1));
      out += QLatin1Char(kBase45Alphabet[value % 45]);
      value /= 45;
      out += QLatin1Char(kBase45Alphabet[value % 45]);
      value /= 45;
      out += QLatin1Char(kBase45Alphabet[value % 45]);
    } else {
      int value = static_cast<uchar>(bytes.at(i));
      out += QLatin1Char(kBase45Alphabet[value % 45]);
      value /= 45;
      out += QLatin1Char(kBase45Alphabet[value % 45]);
    }
  }
  return out;
}

const char *bigIntAlphabetFor(const QString &formatId) {
  if (formatId == QLatin1String("base36"))
    return kBase36Alphabet;
  if (formatId == QLatin1String("base58btc"))
    return kBase58BitcoinAlphabet;
  if (formatId == QLatin1String("base58xrp"))
    return kBase58RippleAlphabet;
  if (formatId == QLatin1String("base58flickr"))
    return kBase58FlickrAlphabet;
  if (formatId == QLatin1String("base62"))
    return kBase62Alphabet;
  return nullptr;
}

} // namespace

bool isBaseFormat(const QString &formatId) {
  return formatId == QLatin1String("base32") || formatId == QLatin1String("base32hex") ||
         formatId == QLatin1String("base32crockford") || formatId == QLatin1String("base36") ||
         formatId == QLatin1String("base45") ||
         formatId == QLatin1String("base58btc") || formatId == QLatin1String("base58xrp") ||
         formatId == QLatin1String("base58flickr") || formatId == QLatin1String("base62") ||
         formatId == QLatin1String("base64") || formatId == QLatin1String("base64url") ||
         formatId == QLatin1String("base85") || formatId == QLatin1String("z85") ||
         formatId == QLatin1String("base91");
}

bool isBigIntBaseFormat(const QString &formatId) {
  return formatId == QLatin1String("base36") || formatId.startsWith(QLatin1String("base58")) ||
         formatId == QLatin1String("base62");
}

qint64 bigIntBaseInputLimit() { return kBigIntBaseLimit; }

bool decodeBase(const QString &input, const QString &formatId, const Options &options, QByteArray *out,
                QString *errorCode, QVariant *errorArg) {
  Q_UNUSED(options);
  auto fail = [&](const QString &code, const QVariant &arg) {
    *errorCode = code;
    *errorArg = arg;
    return false;
  };
  if (formatId == QLatin1String("base64") || formatId == QLatin1String("base64url"))
    return decodeBase64(input, formatId == QLatin1String("base64url"), out, errorCode, errorArg);
  if (formatId == QLatin1String("base32"))
    return decodeBase32(input, kBase32Alphabet, false, out, errorCode, errorArg);
  if (formatId == QLatin1String("base32hex"))
    return decodeBase32(input, kBase32HexAlphabet, false, out, errorCode, errorArg);
  if (formatId == QLatin1String("base32crockford"))
    return decodeBase32(input, kBase32CrockfordAlphabet, true, out, errorCode, errorArg);
  if (formatId == QLatin1String("base45"))
    return decodeBase45(input, out, errorCode, errorArg);
  if (const char *alphabet = bigIntAlphabetFor(formatId))
    return decodeBigInt(input, alphabet, formatId == QLatin1String("base36") ? 36
                              : formatId == QLatin1String("base62") ? 62
                                                                    : 58,
                        out, errorCode, errorArg);
  if (formatId == QLatin1String("base85"))
    return decodeAscii85Text(input, out, errorCode, errorArg);
  if (formatId == QLatin1String("z85"))
    return decodeZ85Text(input, out, errorCode, errorArg);
  if (formatId == QLatin1String("base91"))
    return decodeBase91Text(input, out, errorCode, errorArg);
  return fail(QStringLiteral("unsupportedFormat"), QVariant());
}

bool encodeBase(const QByteArray &bytes, const QString &formatId, const Options &options, QString *out,
                QString *errorCode, QVariant *errorArg) {
  auto fail = [&](const QString &code, const QVariant &arg) {
    *errorCode = code;
    *errorArg = arg;
    return false;
  };
  QString text;
  if (formatId == QLatin1String("base64") || formatId == QLatin1String("base64url")) {
    text = encodeBase64(bytes, formatId == QLatin1String("base64url"), options.padding);
  } else if (formatId == QLatin1String("base32")) {
    text = encodeBase32(bytes, kBase32Alphabet, options.padding);
  } else if (formatId == QLatin1String("base32hex")) {
    text = encodeBase32(bytes, kBase32HexAlphabet, options.padding);
  } else if (formatId == QLatin1String("base32crockford")) {
    text = encodeBase32(bytes, kBase32CrockfordAlphabet, false);
  } else if (formatId == QLatin1String("base45")) {
    text = encodeBase45(bytes);
  } else if (const char *alphabet = bigIntAlphabetFor(formatId)) {
    text = encodeBigInt(bytes, alphabet, formatId == QLatin1String("base36") ? 36
                                             : formatId == QLatin1String("base62") ? 62
                                                                                   : 58,
                        errorCode, errorArg);
    if (text.isEmpty() && !bytes.isEmpty())
      return false;
  } else if (formatId == QLatin1String("base85")) {
    text = encodeAscii85Text(bytes);
  } else if (formatId == QLatin1String("z85")) {
    text = encodeZ85Text(bytes, errorCode, errorArg);
    if (text.isEmpty() && !bytes.isEmpty())
      return false;
  } else if (formatId == QLatin1String("base91")) {
    text = encodeBase91Text(bytes);
  } else {
    return fail(QStringLiteral("unsupportedFormat"), QVariant());
  }
  if (options.spaced) {
    int groupSize = 0;
    if (formatId == QLatin1String("base16"))
      groupSize = 2;
    else if (formatId == QLatin1String("base32") || formatId == QLatin1String("base32hex") ||
             formatId == QLatin1String("base32crockford") ||
             formatId == QLatin1String("base36") || formatId.startsWith(QLatin1String("base58")) ||
             formatId == QLatin1String("base62") || formatId == QLatin1String("base91"))
      groupSize = 8;
    else if (formatId == QLatin1String("base64") || formatId == QLatin1String("base64url"))
      groupSize = 4;
    else if (formatId == QLatin1String("base85") || formatId == QLatin1String("z85"))
      groupSize = 5;
    if (groupSize > 0)
      text = detail::groupWithSpaces(text, groupSize);
  }
  *out = std::move(text);
  return true;
}

} // namespace FFChan::textcodec
