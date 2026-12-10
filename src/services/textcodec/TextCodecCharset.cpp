// lint:allow-long-file: charset normalisation, the three platform backends
// (Qt / Win32 / iconv) and the encode+decode entry points share one anonymous
// namespace and one include set; splitting them duplicates that setup.
#include "services/textcodec/TextCodecCharset.h"

#include <QChar>
#include <QStringConverter>
#include <QVector>

#include <array>
#include <cstdint>
#include <cstring>

#if defined(Q_OS_WIN)
#include <windows.h>
#elif defined(FFCHAN_HAVE_ICONV)
#include <cerrno>
#include <iconv.h>
#endif

namespace FFChan::textcodec {
namespace {

QString normalizedCharset(const QString &id) {
  QString value = id.trimmed().toLower();
  if (value == QLatin1String("utf-8-bom") || value == QLatin1String("utf-8bom") ||
      value == QLatin1String("utf8-bom") || value == QLatin1String("utf8bom"))
    value = QStringLiteral("utf-8-bom");
  else if (value == QLatin1String("utf-16-be-bom") || value == QLatin1String("utf-16bebom") ||
           value == QLatin1String("utf16-be-bom") || value == QLatin1String("utf16bebom"))
    value = QStringLiteral("utf-16-be-bom");
  else if (value == QLatin1String("utf-32-be-bom") || value == QLatin1String("utf-32bebom") ||
           value == QLatin1String("utf32-be-bom") || value == QLatin1String("utf32bebom"))
    value = QStringLiteral("utf-32-be-bom");
  else if (value == QLatin1String("utf8"))
    value = QStringLiteral("utf-8");
  else if (value == QLatin1String("utf16"))
    value = QStringLiteral("utf-16");
  else if (value == QLatin1String("utf16le"))
    value = QStringLiteral("utf-16le");
  else if (value == QLatin1String("utf16be"))
    value = QStringLiteral("utf-16be");
  else if (value == QLatin1String("utf32"))
    value = QStringLiteral("utf-32");
  else if (value == QLatin1String("utf32le"))
    value = QStringLiteral("utf-32le");
  else if (value == QLatin1String("utf32be"))
    value = QStringLiteral("utf-32be");
  else if (value == QLatin1String("gbk") || value == QLatin1String("cp936"))
    value = QStringLiteral("gbk");
  else if (value == QLatin1String("gb2312") || value == QLatin1String("euc-cn") ||
           value == QLatin1String("euccn"))
    value = QStringLiteral("gb2312");
  else if (value == QLatin1String("gb18030"))
    value = QStringLiteral("gb18030");
  else if (value == QLatin1String("big5") || value == QLatin1String("cp950"))
    value = QStringLiteral("big5");
  else if (value == QLatin1String("shift-jis") || value == QLatin1String("shift_jis") ||
           value == QLatin1String("sjis") || value == QLatin1String("cp932"))
    value = QStringLiteral("shift_jis");
  else if (value == QLatin1String("euc-kr") || value == QLatin1String("euckr") || value == QLatin1String("cp949"))
    value = QStringLiteral("euc-kr");
  else if (value == QLatin1String("ascii") || value == QLatin1String("us-ascii") ||
           value == QLatin1String("usascii"))
    value = QStringLiteral("ascii");
  else if (value == QLatin1String("windows-1252") || value == QLatin1String("cp1252"))
    value = QStringLiteral("windows-1252");
  else if (value == QLatin1String("iso-8859-1") || value == QLatin1String("latin1") ||
           value == QLatin1String("latin-1"))
    value = QStringLiteral("iso-8859-1");
  else if (value == QLatin1String("raw") || value == QLatin1String("bytes") ||
           value == QLatin1String("binary"))
    value = QStringLiteral("raw");
  return value;
}

bool isUtfCharset(const QString &id) {
  return id == QLatin1String("utf-8") || id == QLatin1String("utf-8-bom") ||
         id.startsWith(QLatin1String("utf-16")) || id.startsWith(QLatin1String("utf-32"));
}

bool hasPrefix(const QByteArray &bytes, const char *data, qsizetype size) {
  return bytes.size() >= size && std::memcmp(bytes.constData(), data, static_cast<size_t>(size)) == 0;
}

CharsetDecodeResult failure(const QString &code, const QVariant &arg = QVariant()) {
  CharsetDecodeResult result;
  result.errorCode = code;
  result.errorArg = arg;
  return result;
}

CharsetEncodeResult encodeFailure(const QString &code, const QVariant &arg = QVariant()) {
  CharsetEncodeResult result;
  result.errorCode = code;
  result.errorArg = arg;
  return result;
}

QString decodeUtfExplicit(const QByteArray &bytes, const QString &id, bool *lossy, QString *errorCode) {
  QStringDecoder::Encoding encoding = QStringDecoder::Utf8;
  QByteArray data = bytes;
  if (id == QLatin1String("utf-8") || id == QLatin1String("utf-8-bom")) {
    if (hasPrefix(data, "\xEF\xBB\xBF", 3))
      data = data.mid(3);
  } else if (id == QLatin1String("utf-16-be-bom")) {
    encoding = QStringDecoder::Utf16BE;
    if (hasPrefix(data, "\xFE\xFF", 2))
      data = data.mid(2);
  } else if (id == QLatin1String("utf-32-be-bom")) {
    encoding = QStringDecoder::Utf32BE;
    if (hasPrefix(data, "\x00\x00\xFE\xFF", 4))
      data = data.mid(4);
  } else if (id == QLatin1String("utf-16") || id == QLatin1String("utf-16le") ||
             id == QLatin1String("utf-16be")) {
    if (id == QLatin1String("utf-16")) {
      if (hasPrefix(data, "\xFE\xFF", 2)) {
        encoding = QStringDecoder::Utf16BE;
        data = data.mid(2);
      } else {
        encoding = QStringDecoder::Utf16LE;
        if (hasPrefix(data, "\xFF\xFE", 2))
          data = data.mid(2);
      }
    } else if (id == QLatin1String("utf-16be")) {
      encoding = QStringDecoder::Utf16BE;
      if (hasPrefix(data, "\xFE\xFF", 2))
        data = data.mid(2);
    } else {
      encoding = QStringDecoder::Utf16LE;
      if (hasPrefix(data, "\xFF\xFE", 2))
        data = data.mid(2);
    }
  } else if (id == QLatin1String("utf-32") || id == QLatin1String("utf-32le") ||
             id == QLatin1String("utf-32be")) {
    if (id == QLatin1String("utf-32")) {
      if (hasPrefix(data, "\x00\x00\xFE\xFF", 4)) {
        encoding = QStringDecoder::Utf32BE;
        data = data.mid(4);
      } else {
        encoding = QStringDecoder::Utf32LE;
        if (hasPrefix(data, "\xFF\xFE\x00\x00", 4))
          data = data.mid(4);
      }
    } else if (id == QLatin1String("utf-32be")) {
      encoding = QStringDecoder::Utf32BE;
      if (hasPrefix(data, "\x00\x00\xFE\xFF", 4))
        data = data.mid(4);
    } else {
      encoding = QStringDecoder::Utf32LE;
      if (hasPrefix(data, "\xFF\xFE\x00\x00", 4))
        data = data.mid(4);
    }
  } else {
    *errorCode = QStringLiteral("charsetUnsupported");
    return QString();
  }
  QStringDecoder decoder(encoding, QStringDecoder::Flag::Stateless);
  QString text = decoder.decode(data);
  *lossy = decoder.hasError();
  if (text.startsWith(QChar(0xFEFF)))
    text.remove(0, 1);
  return text;
}

QString decodeLatin1(const QByteArray &bytes, bool *lossy) {
  Q_UNUSED(lossy);
  QString text;
  text.reserve(bytes.size());
  for (const char raw : bytes)
    text += QChar(static_cast<ushort>(static_cast<uchar>(raw)));
  return text;
}

// Windows-1252 differs from Latin-1 only in 0x80..0x9F. A zero entry means the
// byte is undefined in CP1252 and is decoded as U+FFFD (lossy).
constexpr std::array<ushort, 32> kWindows1252 = {
    0x20AC, 0x0000, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
    0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0x0000, 0x017D, 0x0000,
    0x0000, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
    0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x0000, 0x017E, 0x0178,
};

QString decodeWindows1252(const QByteArray &bytes, bool *lossy) {
  QString text;
  text.reserve(bytes.size());
  for (const char raw : bytes) {
    const auto b = static_cast<uchar>(raw);
    if (b >= 0x80 && b <= 0x9F) {
      const ushort mapped = kWindows1252[b - 0x80];
      if (mapped == 0) {
        text += QChar(0xFFFD);
        *lossy = true;
      } else {
        text += QChar(mapped);
      }
    } else {
      text += QChar(static_cast<ushort>(b));
    }
  }
  return text;
}

bool encodeLatin1(const QString &text, QByteArray *out) {
  QByteArray result;
  result.reserve(text.size());
  for (const QChar c : text) {
    if (c.unicode() > 0xFF) {
      out->clear();
      return false;
    }
    result.append(static_cast<char>(c.unicode()));
  }
  *out = result;
  return true;
}

bool encodeWindows1252(const QString &text, QByteArray *out) {
  QByteArray result;
  result.reserve(text.size());
  for (const QChar c : text) {
    const ushort u = c.unicode();
    if (u < 0x80 || u >= 0xA0) {
      if (u > 0xFF) {
        out->clear();
        return false;
      }
      result.append(static_cast<char>(u));
      continue;
    }
    bool found = false;
    for (int i = 0; i < static_cast<int>(kWindows1252.size()); ++i) {
      if (kWindows1252[static_cast<size_t>(i)] == u) {
        result.append(static_cast<char>(0x80 + i));
        found = true;
        break;
      }
    }
    if (!found) {
      out->clear();
      return false;
    }
  }
  *out = result;
  return true;
}

#if defined(Q_OS_WIN)
UINT windowsCodePage(const QString &id) {
  if (id == QLatin1String("gb18030"))
    return 54936;
  if (id == QLatin1String("gbk") || id == QLatin1String("gb2312"))
    return 936;
  if (id == QLatin1String("big5"))
    return 950;
  if (id == QLatin1String("shift_jis"))
    return 932;
  if (id == QLatin1String("euc-kr"))
    return 949;
  return 0;
}

bool decodeWindowsCodePage(const QByteArray &bytes, UINT codePage, QString *text, bool *lossy) {
  if (bytes.isEmpty()) {
    text->clear();
    return true;
  }
  int length = MultiByteToWideChar(codePage, MB_ERR_INVALID_CHARS, bytes.constData(),
                                   static_cast<int>(bytes.size()), nullptr, 0);
  if (length <= 0) {
    // Some code pages reject MB_ERR_INVALID_CHARS; retry in the permissive mode.
    *lossy = true;
    length = MultiByteToWideChar(codePage, 0, bytes.constData(), static_cast<int>(bytes.size()), nullptr, 0);
  }
  if (length <= 0)
    return false;
  QVector<wchar_t> buffer(length);
  MultiByteToWideChar(codePage, 0, bytes.constData(), static_cast<int>(bytes.size()), buffer.data(), length);
  *text = QString::fromWCharArray(buffer.constData(), length);
  return true;
}

bool encodeWindowsCodePage(const QString &text, UINT codePage, QByteArray *out) {
  if (text.isEmpty()) {
    out->clear();
    return true;
  }
  const auto *wide = reinterpret_cast<LPCWSTR>(text.utf16());
  int length = WideCharToMultiByte(codePage, WC_NO_BEST_FIT_CHARS, wide, static_cast<int>(text.size()), nullptr, 0,
                                   nullptr, nullptr);
  if (length <= 0)
    return false;
  QByteArray result(length, '\0');
  BOOL usedDefault = FALSE;
  const int written = WideCharToMultiByte(codePage, WC_NO_BEST_FIT_CHARS, wide, static_cast<int>(text.size()),
                                          result.data(), length, nullptr, &usedDefault);
  if (written <= 0 || usedDefault)
    return false;
  result.truncate(written);
  *out = result;
  return true;
}
#elif defined(FFCHAN_HAVE_ICONV)
const char *iconvName(const QString &id) {
  if (id == QLatin1String("gb18030"))
    return "GB18030";
  if (id == QLatin1String("gbk"))
    return "GBK";
  if (id == QLatin1String("gb2312"))
    return "GB2312";
  if (id == QLatin1String("big5"))
    return "BIG5";
  if (id == QLatin1String("shift_jis"))
    return "SHIFT_JIS";
  if (id == QLatin1String("euc-kr"))
    return "EUC-KR";
  return nullptr;
}

bool iconvConvert(const QByteArray &input, const char *from, const char *to, QByteArray *out, bool *lossy = nullptr) {
  const iconv_t cd = iconv_open(to, from);
  // iconv_open() reports failure with (iconv_t)-1. Compare through
  // std::intptr_t: the sentinel is a pointer here, so this stays a
  // pointer-to-integer cast instead of an integer-to-pointer one.
  if (reinterpret_cast<std::intptr_t>(cd) == -1)
    return false;
  QByteArray result;
  QByteArray buffer(input.size() * 3 + 32, '\0');
  char *inputPtr = const_cast<char *>(input.constData());
  size_t inputLeft = static_cast<size_t>(input.size());
  char *outputPtr = buffer.data();
  size_t outputLeft = static_cast<size_t>(buffer.size());
  while (inputLeft > 0) {
    const size_t converted = iconv(cd, &inputPtr, &inputLeft, &outputPtr, &outputLeft);
    if (converted == static_cast<size_t>(-1)) {
      if (errno == E2BIG) {
        const qsizetype used = outputPtr - buffer.constData();
        buffer.resize(buffer.size() * 2);
        outputPtr = buffer.data() + used;
        outputLeft = static_cast<size_t>(buffer.size() - used);
        continue;
      }
      if (lossy && (errno == EILSEQ || errno == EINVAL)) {
        result.append(buffer.constData(), static_cast<qsizetype>(outputPtr - buffer.constData()));
        result.append("\xEF\xBF\xBD", 3);
        *lossy = true;
        ++inputPtr;
        --inputLeft;
        outputPtr = buffer.data();
        outputLeft = static_cast<size_t>(buffer.size());
        iconv(cd, nullptr, nullptr, nullptr, nullptr);
        continue;
      }
      iconv_close(cd);
      return false;
    }
  }
  result.append(buffer.constData(), static_cast<qsizetype>(outputPtr - buffer.constData()));
  iconv_close(cd);
  *out = result;
  return true;
}
#endif

CharsetDecodeResult decodeExplicit(const QByteArray &bytes, const QString &requestedId) {
  const QString id = normalizedCharset(requestedId);
  CharsetDecodeResult result;
  result.charset = id;
  bool lossy = false;
  QString text;
  QString errorCode;
  if (isUtfCharset(id)) {
    text = decodeUtfExplicit(bytes, id, &lossy, &errorCode);
    if (!errorCode.isEmpty())
      return failure(errorCode);
    result.ok = true;
    result.text = text;
    result.lossy = lossy;
    return result;
  }
  if (id == QLatin1String("ascii")) {
    QString out;
    out.reserve(bytes.size());
    for (const char raw : bytes) {
      const auto b = static_cast<uchar>(raw);
      if (b <= 0x7F) {
        out += QChar(b);
      } else {
        out += QChar::ReplacementCharacter;
        lossy = true;
      }
    }
    result.ok = true;
    result.text = out;
    result.lossy = lossy;
    return result;
  }
  if (id == QLatin1String("iso-8859-1") || id == QLatin1String("raw")) {
    result.ok = true;
    result.text = decodeLatin1(bytes, &lossy);
    result.lossy = false;
    return result;
  }
  if (id == QLatin1String("windows-1252")) {
    result.ok = true;
    result.text = decodeWindows1252(bytes, &lossy);
    result.lossy = lossy;
    return result;
  }
#if defined(Q_OS_WIN)
  const UINT codePage = windowsCodePage(id);
  if (codePage != 0) {
    if (!decodeWindowsCodePage(bytes, codePage, &text, &lossy))
      return failure(QStringLiteral("charsetDecodeFailed"));
    result.ok = true;
    result.text = text;
    result.lossy = lossy;
    return result;
  }
#elif defined(FFCHAN_HAVE_ICONV)
  if (const char *name = iconvName(id)) {
    QByteArray utf8;
    if (!iconvConvert(bytes, name, "UTF-8", &utf8, &lossy))
      return failure(QStringLiteral("charsetDecodeFailed"));
    QStringDecoder decoder(QStringDecoder::Utf8, QStringDecoder::Flag::Stateless);
    result.text = decoder.decode(utf8);
    result.lossy = lossy || decoder.hasError();
    result.ok = true;
    return result;
  }
#endif
  return failure(QStringLiteral("charsetUnsupported"), id);
}

int scriptCharacters(const QString &text, const QString &charset) {
  int count = 0;
  for (const QChar c : text) {
    const ushort u = c.unicode();
    if (charset == QLatin1String("shift_jis")) {
      if ((u >= 0x3040 && u <= 0x30FF) || (u >= 0x4E00 && u <= 0x9FFF))
        ++count;
    } else if (charset == QLatin1String("euc-kr")) {
      if (u >= 0xAC00 && u <= 0xD7A3)
        ++count;
    } else {
      if (u >= 0x3400 && u <= 0x9FFF)
        ++count;
    }
  }
  return count;
}

double printableRatio(const QString &text) {
  if (text.isEmpty())
    return 0.0;
  int printable = 0;
  for (const QChar c : text) {
    if (c.isPrint() || c.isSpace())
      ++printable;
  }
  return static_cast<double>(printable) / static_cast<double>(text.size());
}

CharsetDecodeResult detectAndDecode(const QByteArray &bytes) {
  if (bytes.isEmpty()) {
    CharsetDecodeResult empty;
    empty.ok = true;
    empty.charset = QStringLiteral("utf-8");
    return empty;
  }
  if (hasPrefix(bytes, "\xEF\xBB\xBF", 3))
    return decodeExplicit(bytes, QStringLiteral("utf-8-bom"));
  if (hasPrefix(bytes, "\xFF\xFE\x00\x00", 4))
    return decodeExplicit(bytes, QStringLiteral("utf-32"));
  if (hasPrefix(bytes, "\x00\x00\xFE\xFF", 4))
    return decodeExplicit(bytes, QStringLiteral("utf-32-be-bom"));
  if (hasPrefix(bytes, "\xFF\xFE", 2))
    return decodeExplicit(bytes, QStringLiteral("utf-16"));
  if (hasPrefix(bytes, "\xFE\xFF", 2))
    return decodeExplicit(bytes, QStringLiteral("utf-16-be-bom"));

  QStringDecoder utf8(QStringDecoder::Utf8, QStringDecoder::Flag::Stateless);
  const QString utf8Text = utf8.decode(bytes);
  if (!utf8.hasError() && printableRatio(utf8Text) >= 0.85) {
    CharsetDecodeResult result;
    result.ok = true;
    result.text = utf8Text;
    result.charset = QStringLiteral("utf-8");
    return result;
  }

  // BOM-less UTF-16 shows up as alternating NUL bytes. Check it before the
  // legacy CJK candidates, which would otherwise "decode" the NUL bytes as
  // control characters.
  int evenNul = 0;
  int oddNul = 0;
  const int sample = static_cast<int>(qMin<qsizetype>(bytes.size(), 8192));
  for (int i = 0; i < sample; ++i) {
    if (bytes.at(i) == '\0') {
      if (i % 2 == 0)
        ++evenNul;
      else
        ++oddNul;
    }
  }
  if (oddNul * 8 > sample && evenNul * 16 < sample) {
    const CharsetDecodeResult decoded = decodeExplicit(bytes, QStringLiteral("utf-16le"));
    if (decoded.ok && !decoded.lossy && printableRatio(decoded.text) >= 0.85)
      return decoded;
  }
  if (evenNul * 8 > sample && oddNul * 16 < sample) {
    const CharsetDecodeResult decoded = decodeExplicit(bytes, QStringLiteral("utf-16be"));
    if (decoded.ok && !decoded.lossy && printableRatio(decoded.text) >= 0.85)
      return decoded;
  }

  CharsetDecodeResult best;
  double bestScore = 0.0;
  const QStringList candidates = {QStringLiteral("gb18030"), QStringLiteral("big5"),
                                  QStringLiteral("shift_jis"), QStringLiteral("euc-kr")};
  for (const QString &id : candidates) {
    const CharsetDecodeResult decoded = decodeExplicit(bytes, id);
    if (!decoded.ok || decoded.lossy)
      continue;
    const double ratio = printableRatio(decoded.text);
    if (ratio < 0.8)
      continue;
    const int script = scriptCharacters(decoded.text, id);
    const double score = ratio + (decoded.text.isEmpty() ? 0.0 : static_cast<double>(script) / decoded.text.size());
    if (score > bestScore) {
      bestScore = score;
      best = decoded;
    }
  }
  if (bestScore >= 0.85)
    return best;

  // Last resort: an 8-bit single-byte charset. This keeps legacy Western text
  // readable; binary data is rejected by the printable-ratio check.
  if (printableRatio(decodeLatin1(bytes, nullptr)) >= 0.85) {
    CharsetDecodeResult result;
    result.ok = true;
    result.text = decodeLatin1(bytes, nullptr);
    result.charset = QStringLiteral("iso-8859-1");
    return result;
  }
  return failure(QStringLiteral("charsetDecodeFailed"));
}

} // namespace

QStringList availableCharsets() {
  return {QStringLiteral("auto"),     QStringLiteral("raw"),        QStringLiteral("utf-8"),
          QStringLiteral("utf-8-bom"), QStringLiteral("utf-16"),
          QStringLiteral("utf-16-be-bom"), QStringLiteral("utf-32-be-bom"),
          QStringLiteral("utf-16le"), QStringLiteral("utf-16be"),   QStringLiteral("utf-32"),
          QStringLiteral("utf-32le"), QStringLiteral("utf-32be"),   QStringLiteral("gb18030"),
          QStringLiteral("gbk"),      QStringLiteral("gb2312"),     QStringLiteral("big5"),
          QStringLiteral("shift_jis"),
          QStringLiteral("euc-kr"),   QStringLiteral("ascii"),      QStringLiteral("windows-1252"), QStringLiteral("iso-8859-1")};
}

bool isKnownCharset(const QString &charsetId) {
  return availableCharsets().contains(normalizedCharset(charsetId));
}

CharsetDecodeResult decodeBytesWithCharset(const QByteArray &bytes, const QString &charsetId) {
  const QString id = normalizedCharset(charsetId);
  if (id == QLatin1String("auto"))
    return detectAndDecode(bytes);
  return decodeExplicit(bytes, id);
}

CharsetEncodeResult encodeTextStrict(const QString &text, const QString &id) {
  CharsetEncodeResult result;
  if (isUtfCharset(id)) {
    QStringEncoder::Encoding encoding = QStringEncoder::Utf8;
    QByteArray bom;
    if (id == QLatin1String("utf-8-bom")) {
      bom = QByteArray::fromRawData("\xEF\xBB\xBF", 3);
    } else if (id == QLatin1String("utf-16-be-bom")) {
      encoding = QStringEncoder::Utf16BE;
      bom = QByteArray::fromRawData("\xFE\xFF", 2);
    } else if (id == QLatin1String("utf-32-be-bom")) {
      encoding = QStringEncoder::Utf32BE;
      bom = QByteArray::fromRawData("\x00\x00\xFE\xFF", 4);
    } else if (id == QLatin1String("utf-16")) {
      encoding = QStringEncoder::Utf16LE;
      bom = QByteArray::fromRawData("\xFF\xFE", 2);
    } else if (id == QLatin1String("utf-16le")) {
      encoding = QStringEncoder::Utf16LE;
    } else if (id == QLatin1String("utf-16be")) {
      encoding = QStringEncoder::Utf16BE;
    } else if (id == QLatin1String("utf-32")) {
      encoding = QStringEncoder::Utf32LE;
      bom = QByteArray::fromRawData("\xFF\xFE\x00\x00", 4);
    } else if (id == QLatin1String("utf-32le")) {
      encoding = QStringEncoder::Utf32LE;
    } else if (id == QLatin1String("utf-32be")) {
      encoding = QStringEncoder::Utf32BE;
    }
    QStringEncoder encoder(encoding, QStringEncoder::Flag::Stateless);
    QByteArray encoded = encoder.encode(text);
    if (encoder.hasError())
      return encodeFailure(QStringLiteral("charsetEncodeFailed"));
    result.ok = true;
    result.bytes = bom + encoded;
    return result;
  }
  if (id == QLatin1String("ascii")) {
    QByteArray out;
    out.reserve(text.size());
    for (const QChar c : text) {
      if (c.unicode() > 0x7F)
        return encodeFailure(QStringLiteral("charsetEncodeFailed"));
      out.append(static_cast<char>(c.unicode()));
    }
    result.ok = true;
    result.bytes = out;
    return result;
  }
  if (id == QLatin1String("iso-8859-1") || id == QLatin1String("raw")) {
    if (!encodeLatin1(text, &result.bytes))
      return encodeFailure(QStringLiteral("charsetEncodeFailed"));
    result.ok = true;
    return result;
  }
  if (id == QLatin1String("windows-1252")) {
    if (!encodeWindows1252(text, &result.bytes))
      return encodeFailure(QStringLiteral("charsetEncodeFailed"));
    result.ok = true;
    return result;
  }
#if defined(Q_OS_WIN)
  const UINT codePage = windowsCodePage(id);
  if (codePage != 0) {
    if (!encodeWindowsCodePage(text, codePage, &result.bytes))
      return encodeFailure(QStringLiteral("charsetEncodeFailed"));
    result.ok = true;
    return result;
  }
#elif defined(FFCHAN_HAVE_ICONV)
  if (const char *name = iconvName(id)) {
    const QByteArray utf8 = text.toUtf8();
    if (!iconvConvert(utf8, "UTF-8", name, &result.bytes))
      return encodeFailure(QStringLiteral("charsetEncodeFailed"));
    result.ok = true;
    return result;
  }
#endif
  return encodeFailure(QStringLiteral("charsetUnsupported"), id);
}

CharsetEncodeResult encodeTextWithCharset(const QString &text, const QString &requestedId, bool replaceUnsupported) {
  QString id = normalizedCharset(requestedId);
  if (id == QLatin1String("auto") || id == QLatin1String("source"))
    id = QStringLiteral("utf-8");
  const CharsetEncodeResult strict = encodeTextStrict(text, id);
  if (strict.ok || !replaceUnsupported || strict.errorCode == QLatin1String("charsetUnsupported"))
    return strict;

  const CharsetEncodeResult fallback = encodeTextStrict(QStringLiteral("?"), id);
  const QByteArray replacement = fallback.ok ? fallback.bytes : QByteArrayLiteral("?");
  CharsetEncodeResult out;
  out.ok = true;
  out.lossy = true;
  out.bytes.reserve(text.size());
  for (qsizetype i = 0; i < text.size(); ++i) {
    qsizetype len = 1;
    if (text.at(i).isHighSurrogate() && i + 1 < text.size() && text.at(i + 1).isLowSurrogate())
      len = 2;
    const CharsetEncodeResult piece = encodeTextStrict(text.mid(i, len), id);
    if (piece.ok)
      out.bytes += piece.bytes;
    else
      out.bytes += replacement;
    if (len == 2)
      ++i;
  }
  return out;
}

} // namespace FFChan::textcodec
