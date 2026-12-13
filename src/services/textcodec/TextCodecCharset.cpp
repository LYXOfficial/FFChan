// lint:allow-long-file: charset normalisation, the three platform backends
// (Qt / Win32 / iconv) and the encode+decode entry points share one anonymous
// namespace and one include set; splitting them duplicates that setup.
#include "services/textcodec/TextCodecCharset.h"

#include <QChar>
#include <QStringConverter>
#include <QVector>

#include <algorithm>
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
    if (u < 0x80 || (u >= 0xA0 && u <= 0xFF)) {
      result.append(static_cast<char>(u));
      continue;
    }
    bool found = false;
    if (u != 0) {
      for (int i = 0; i < static_cast<int>(kWindows1252.size()); ++i) {
        if (kWindows1252[static_cast<size_t>(i)] == u) {
          result.append(static_cast<char>(0x80 + i));
          found = true;
          break;
        }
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

qsizetype countUtf8AsUtf16Units(const char *data, qsizetype len) {
  qsizetype units = 0;
  for (qsizetype i = 0; i < len; ++i) {
    const auto b = static_cast<uchar>(data[i]);
    if ((b & 0xC0) != 0x80)
      units += ((b & 0xF8) == 0xF0) ? 2 : 1;
  }
  return units;
}

bool iconvConvert(const QByteArray &input, const char *from, const char *to, QByteArray *out, bool *lossy = nullptr,
                  qsizetype *utf16UnitsOut = nullptr) {
  const iconv_t cd = iconv_open(to, from);
  // iconv_open() reports failure with (iconv_t)-1. Compare through
  // std::intptr_t: the sentinel is a pointer here, so this stays a
  // pointer-to-integer cast instead of an integer-to-pointer one.
  if (reinterpret_cast<std::intptr_t>(cd) == -1)
    return false;
  if (out)
    out->clear();
  if (utf16UnitsOut)
    *utf16UnitsOut = 0;
  const qsizetype chunkSize = qBound(qsizetype(256), input.size() * 3 + 32, qsizetype(65536));
  QByteArray buffer(chunkSize, Qt::Uninitialized);
  char *inputPtr = const_cast<char *>(input.constData());
  size_t inputLeft = static_cast<size_t>(input.size());
  auto flushBuffer = [&](const char *endPtr) {
    const qsizetype used = static_cast<qsizetype>(endPtr - buffer.constData());
    if (used <= 0)
      return;
    if (out)
      out->append(buffer.constData(), used);
    if (utf16UnitsOut)
      *utf16UnitsOut += countUtf8AsUtf16Units(buffer.constData(), used);
  };
  char *outputPtr = buffer.data();
  size_t outputLeft = static_cast<size_t>(buffer.size());
  while (inputLeft > 0) {
    const size_t converted = iconv(cd, &inputPtr, &inputLeft, &outputPtr, &outputLeft);
    if (converted == static_cast<size_t>(-1)) {
      if (errno == E2BIG) {
        flushBuffer(outputPtr);
        outputPtr = buffer.data();
        outputLeft = static_cast<size_t>(buffer.size());
        continue;
      }
      if (lossy && (errno == EILSEQ || errno == EINVAL)) {
        flushBuffer(outputPtr);
        if (out)
          out->append("\xEF\xBF\xBD", 3);
        if (utf16UnitsOut)
          *utf16UnitsOut += 1;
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
  flushBuffer(outputPtr);
  iconv_close(cd);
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

constexpr std::array<char16_t, 180> kCommonCjk = {
    0x4E14, 0x4E16, 0x4E8B, 0x4EA4, 0x4ECA, 0x4EF6, 0x4EFB, 0x4F46, 0x4F4D, 0x4F4E, 0x4F55, 0x4F8B,
    0x4FBF, 0x4FDD, 0x4FE1, 0x5019, 0x503C, 0x5143, 0x5148, 0x5149, 0x514B, 0x516C, 0x5176, 0x5177,
    0x518D, 0x5207, 0x5217, 0x5305, 0x5317, 0x5343, 0x534A, 0x5357, 0x53BB, 0x53C8, 0x53D6, 0x53D7,
    0x53E3, 0x53EA, 0x53EB, 0x53F2, 0x5408, 0x540D, 0x5411, 0x5468, 0x547D, 0x54C1, 0x5546, 0x5668,
    0x56DE, 0x56E0, 0x571F, 0x589E, 0x5916, 0x592A, 0x597D, 0x59CB, 0x59D4, 0x5B89, 0x5B8C, 0x5B9A,
    0x5BB9, 0x5C0F, 0x5C55, 0x5C71, 0x5DF1, 0x5E02, 0x5E03, 0x5E38, 0x5EFA, 0x5F71, 0x5F80, 0x5F8B,
    0x5FC3, 0x5FD7, 0x5FEB, 0x601D, 0x6027, 0x60C5, 0x60F3, 0x610F, 0x611F, 0x624B, 0x624D, 0x6253,
    0x6280, 0x62C9, 0x6301, 0x6307, 0x6309, 0x63A5, 0x63D0, 0x652F, 0x6536, 0x6539, 0x653E, 0x653F,
    0x6548, 0x6559, 0x6574, 0x6587, 0x65B0, 0x65CF, 0x660E, 0x66F4, 0x6700, 0x671F, 0x6797, 0x679C,
    0x67E5, 0x6839, 0x6B63, 0x6B65, 0x6BB5, 0x6BCF, 0x6BD4, 0x6C42, 0x6CB9, 0x6CBB, 0x6D3B, 0x6D3E,
    0x6D41, 0x6D77, 0x6D88, 0x6DF1, 0x6E05, 0x7136, 0x7167, 0x7279, 0x7406, 0x754C, 0x767E, 0x76EE,
    0x76F4, 0x7701, 0x770B, 0x771F, 0x773C, 0x77E5, 0x77F3, 0x7814, 0x793A, 0x79D1, 0x7A0B, 0x7A76,
    0x7A7A, 0x7ACB, 0x7B2C, 0x7B49, 0x7B97, 0x7BA1, 0x7C73, 0x7CFB, 0x7D20, 0x7F6E, 0x7F8E, 0x7FA4,
    0x80B2, 0x822C, 0x8272, 0x82B1, 0x8868, 0x8C61, 0x8D70, 0x8D8A, 0x8DEF, 0x8EAB, 0x8FD1, 0x901A,
    0x901F, 0x9020, 0x9053, 0x9178, 0x91D1, 0x9662, 0x9664, 0x96C6, 0x9700, 0x9752, 0x975E, 0x97F3,
};
constexpr std::array<char16_t, 319> kSimplifiedOnlyCjk = {
    0x4E00, 0x4E03, 0x4E07, 0x4E09, 0x4E0A, 0x4E0B, 0x4E0D, 0x4E0E, 0x4E13, 0x4E1A, 0x4E1C, 0x4E24,
    0x4E25, 0x4E2A, 0x4E2D, 0x4E3A, 0x4E3B, 0x4E48, 0x4E49, 0x4E4B, 0x4E5D, 0x4E5F, 0x4E60, 0x4E66,
    0x4E86, 0x4E89, 0x4E8C, 0x4E8E, 0x4E94, 0x4E9B, 0x4EA7, 0x4EAC, 0x4EB2, 0x4EBA, 0x4EC0, 0x4ECE,
    0x4ED6, 0x4EE3, 0x4EE5, 0x4EEC, 0x4EF7, 0x4F17, 0x4F1A, 0x4F20, 0x4F4F, 0x4F53, 0x4F5C, 0x4F60,
    0x4F7F, 0x505A, 0x513F, 0x515A, 0x5165, 0x5168, 0x516B, 0x516D, 0x5171, 0x5173, 0x517B, 0x5185,
    0x5199, 0x519B, 0x519C, 0x51B3, 0x51B5, 0x51C6, 0x51E0, 0x51FA, 0x5206, 0x5212, 0x5219, 0x5229,
    0x522B, 0x5230, 0x5236, 0x524D, 0x529B, 0x529E, 0x52A0, 0x52A1, 0x52A8, 0x52B3, 0x5316, 0x533A,
    0x5341, 0x534E, 0x5355, 0x5373, 0x5374, 0x5382, 0x5386, 0x538B, 0x539F, 0x53BF, 0x53C2, 0x53CA,
    0x53CD, 0x53D1, 0x53D8, 0x53EF, 0x53F7, 0x5404, 0x540C, 0x540E, 0x542C, 0x5458, 0x548C, 0x54CD,
    0x56DB, 0x56E2, 0x56FD, 0x56FE, 0x5706, 0x5728, 0x5730, 0x573A, 0x578B, 0x57FA, 0x58F0, 0x5904,
    0x5907, 0x590D, 0x591A, 0x5927, 0x5929, 0x5934, 0x5979, 0x5982, 0x5B50, 0x5B58, 0x5B66, 0x5B83,
    0x5B9E, 0x5BB6, 0x5BF9, 0x5BFC, 0x5C06, 0x5C11, 0x5C31, 0x5C40, 0x5C42, 0x5C5E, 0x5DE5, 0x5DF2,
    0x5E26, 0x5E72, 0x5E73, 0x5E74, 0x5E76, 0x5E7F, 0x5E94, 0x5E9C, 0x5EA6, 0x5F00, 0x5F0F, 0x5F15,
    0x5F20, 0x5F3A, 0x5F53, 0x5F62, 0x5F88, 0x5F97, 0x5FC5, 0x603B, 0x6210, 0x6211, 0x6216, 0x6218,
    0x6240, 0x628A, 0x62A5, 0x636E, 0x6570, 0x6597, 0x6599, 0x65AD, 0x65AF, 0x65B9, 0x65E0, 0x65E5,
    0x65F6, 0x6613, 0x662F, 0x6708, 0x6709, 0x672C, 0x672F, 0x673A, 0x6743, 0x6761, 0x6765, 0x6781,
    0x6784, 0x6807, 0x6837, 0x683C, 0x6B21, 0x6B64, 0x6BDB, 0x6C11, 0x6C14, 0x6C34, 0x6C5F, 0x6CA1,
    0x6CD5, 0x6D4E, 0x6E29, 0x6EE1, 0x706B, 0x70B9, 0x70ED, 0x7247, 0x7269, 0x72B6, 0x7387, 0x738B,
    0x73B0, 0x751F, 0x7528, 0x7531, 0x7535, 0x767D, 0x7684, 0x76F8, 0x7740, 0x77FF, 0x786E, 0x793E,
    0x79BB, 0x79CD, 0x79EF, 0x79F0, 0x7C7B, 0x7CBE, 0x7EA2, 0x7EA6, 0x7EA7, 0x7EBF, 0x7EC4, 0x7EC6,
    0x7EC7, 0x7ECF, 0x7ED3, 0x7ED9, 0x7EDF, 0x7EF4, 0x8001, 0x8005, 0x800C, 0x8054, 0x80FD, 0x81EA,
    0x81F3, 0x8282, 0x884C, 0x88AB, 0x88C5, 0x897F, 0x8981, 0x89C1, 0x89C2, 0x89C4, 0x89D2, 0x89E3,
    0x8BA1, 0x8BA4, 0x8BAE, 0x8BB0, 0x8BB8, 0x8BBA, 0x8BBE, 0x8BC1, 0x8BC6, 0x8BDD, 0x8BE5, 0x8BF4,
    0x8C03, 0x8C22, 0x8D28, 0x8D44, 0x8D77, 0x8F66, 0x8F6C, 0x8F83, 0x8FB9, 0x8FBE, 0x8FC7, 0x8FD0,
    0x8FD8, 0x8FD9, 0x8FDB, 0x8FDE, 0x9002, 0x9009, 0x90A3, 0x90E8, 0x90FD, 0x91C7, 0x91CC, 0x91CD,
    0x91CF, 0x94C1, 0x957F, 0x95E8, 0x95EE, 0x95F4, 0x961F, 0x9636, 0x9645, 0x96BE, 0x9762, 0x9769,
    0x987B, 0x9886, 0x9898, 0x98CE, 0x9A6C, 0x9A8C, 0x9AD8,
};
constexpr std::array<char16_t, 163> kTraditionalOnlyCjk = {
    0x4F86, 0x5099, 0x50B3, 0x50F9, 0x5152, 0x5225, 0x5283, 0x52D5, 0x52D9, 0x52DE, 0x5340, 0x537B,
    0x53C3, 0x54E1, 0x554F, 0x55AE, 0x56B4, 0x570B, 0x5713, 0x5716, 0x5718, 0x5831, 0x5834, 0x58D3,
    0x5B78, 0x5BE6, 0x5BEB, 0x5C08, 0x5C0D, 0x5C0E, 0x5C64, 0x5C6C, 0x5E36, 0x5EE0, 0x5EE3, 0x5F35,
    0x5F37, 0x5F9E, 0x5FA9, 0x61C9, 0x6230, 0x63A1, 0x64DA, 0x65B7, 0x6642, 0x66F8, 0x6703, 0x6771,
    0x689D, 0x696D, 0x6975, 0x69CB, 0x6A19, 0x6A23, 0x6A5F, 0x6B0A, 0x6B77, 0x6C23, 0x6C7A, 0x6C92,
    0x6CC1, 0x6E96, 0x6EAB, 0x6EFF, 0x6FDF, 0x70BA, 0x7121, 0x71B1, 0x722D, 0x72C0, 0x73FE, 0x7522,
    0x7576, 0x767C, 0x773E, 0x78BA, 0x7926, 0x7A2E, 0x7A31, 0x7A4D, 0x7BC0, 0x7D04, 0x7D05, 0x7D1A,
    0x7D30, 0x7D44, 0x7D50, 0x7D66, 0x7D71, 0x7D93, 0x7DAD, 0x7DDA, 0x7E23, 0x7E3D, 0x7E41, 0x7E54,
    0x7FD2, 0x806F, 0x8072, 0x807D, 0x81FA, 0x8207, 0x83EF, 0x842C, 0x8655, 0x865F, 0x8853, 0x88DD,
    0x88E1, 0x898B, 0x898F, 0x89AA, 0x89C0, 0x8A08, 0x8A18, 0x8A2D, 0x8A31, 0x8A71, 0x8A8D, 0x8AAA,
    0x8ABF, 0x8AD6, 0x8B49, 0x8B58, 0x8B70, 0x8CC7, 0x8ECA, 0x8ECD, 0x8F03, 0x8F49, 0x8FA6, 0x8FB2,
    0x9019, 0x9023, 0x9032, 0x904B, 0x9054, 0x9078, 0x9084, 0x908A, 0x9435, 0x9577, 0x9580, 0x958B,
    0x95DC, 0x968E, 0x969B, 0x96E2, 0x96E3, 0x97FF, 0x9808, 0x9818, 0x982D, 0x984C, 0x985E, 0x98A8,
    0x990A, 0x99AC, 0x9A57, 0x9AD4, 0x9B25, 0x9EBC, 0x9EDE,
};
constexpr std::array<char16_t, 48> kJapaneseKanji = {
    0x4E00, 0x4E0A, 0x4E2D, 0x4E8B, 0x4E8C, 0x4EAC, 0x4EBA, 0x4F1A, 0x4F53, 0x51FA, 0x5206, 0x524D,
    0x533A, 0x54E1, 0x56FD, 0x5742, 0x5927, 0x5B66, 0x5BB6, 0x5C0F, 0x5E74, 0x5F0F, 0x601D, 0x624B,
    0x65B0, 0x65B9, 0x65E5, 0x660E, 0x6642, 0x672C, 0x6771, 0x682A, 0x6E0B, 0x7384, 0x751F, 0x76EE,
    0x793E, 0x7ACB, 0x884C, 0x898B, 0x8A00, 0x8A9E, 0x8C37, 0x9053, 0x9577, 0x9593, 0x962A, 0x9AD8,
};
constexpr std::array<char16_t, 49> kCommonHangul = {
    0xAC00, 0xAC10, 0xAC83, 0xACFC, 0xAD6D, 0xADF8, 0xB098, 0xB108, 0xB144, 0xB155, 0xB294, 0xB2C8,
    0xB2E4, 0xB3C4, 0xB418, 0xB4E4, 0xB85C, 0xB97C, 0xB9AC, 0xBABB, 0xBD80, 0xBD84, 0xC0AC, 0xC0B0,
    0xC11C, 0xC138, 0xC218, 0xC2A4, 0xC2DC, 0xC548, 0xC5C6, 0xC5D0, 0xC640, 0xC6B0, 0xC6B8, 0xC6D4,
    0xC740, 0xC744, 0xC774, 0xC778, 0xC77C, 0xC788, 0xC800, 0xCD08, 0xD14C, 0xD2B8, 0xD558, 0xD55C,
    0xD569,
};

template <size_t N>
bool inTable(const std::array<char16_t, N> &table, uint cp) {
  if (cp > 0xFFFF)
    return false;
  return std::binary_search(table.begin(), table.end(), static_cast<char16_t>(cp));
}

bool isCjkIdeograph(uint cp) {
  return (cp >= 0x4E00 && cp <= 0x9FFF) || (cp >= 0x3400 && cp <= 0x4DBF) || (cp >= 0xF900 && cp <= 0xFAFF) ||
         (cp >= 0x20000 && cp <= 0x323AF);
}

bool isCjkPunctuation(uint cp) {
  return cp == 0x3001 || cp == 0x3002 || cp == 0x300A || cp == 0x300B || cp == 0x300C || cp == 0x300D ||
         cp == 0x300E || cp == 0x300F || cp == 0x3010 || cp == 0x3011 || cp == 0xFF01 || cp == 0xFF08 ||
         cp == 0xFF09 || cp == 0xFF0C || cp == 0xFF1A || cp == 0xFF1B || cp == 0xFF1F || cp == 0x2018 ||
         cp == 0x2019 || cp == 0x201C || cp == 0x201D;
}

bool isCp1252Punct(uint cp) {
  return cp == 0x20AC || cp == 0x201A || cp == 0x201E || cp == 0x2026 || cp == 0x2020 || cp == 0x2021 ||
         cp == 0x2030 || cp == 0x2039 || cp == 0x203A || cp == 0x2018 || cp == 0x2019 || cp == 0x201C ||
         cp == 0x201D || cp == 0x2022 || cp == 0x2013 || cp == 0x2014 || cp == 0x2122;
}

bool isAsciiLetter(QChar c) {
  const ushort u = c.unicode();
  return (u >= 'A' && u <= 'Z') || (u >= 'a' && u <= 'z');
}

bool isAsciiWordContext(QChar c) {
  const ushort u = c.unicode();
  return isAsciiLetter(c) || c.isSpace() || u == '"' || u == '\'' || u == '(' || u == '[' || u == '.' ||
         u == ',' || u == '!' || u == '?' || u == ':' || u == ';' || u == ')' || u == ']';
}

bool isPrintableCodePoint(uint cp) {
  return QChar::isPrint(cp) || QChar::isSpace(cp);
}

bool hasLoneSurrogate(const QString &text) {
  for (qsizetype i = 0; i < text.size(); ++i) {
    const QChar c = text.at(i);
    if (c.isHighSurrogate()) {
      if (i + 1 >= text.size() || !text.at(i + 1).isLowSurrogate())
        return true;
      ++i;
    } else if (c.isLowSurrogate()) {
      return true;
    }
  }
  return false;
}

double printableRatio(const QString &text) {
  if (text.isEmpty())
    return 0.0;
  qsizetype printable = 0;
  qsizetype total = 0;
  for (qsizetype i = 0; i < text.size(); ++i) {
    const QChar c = text.at(i);
    ++total;
    if (c.isHighSurrogate()) {
      if (i + 1 < text.size() && text.at(i + 1).isLowSurrogate()) {
        const uint cp = QChar::surrogateToUcs4(c, text.at(++i));
        if (isPrintableCodePoint(cp))
          ++printable;
      }
      continue;
    }
    if (c.isLowSurrogate())
      continue;
    if (isPrintableCodePoint(c.unicode()))
      ++printable;
  }
  return total == 0 ? 0.0 : static_cast<double>(printable) / static_cast<double>(total);
}

// Zero-allocation strict UTF-8 validator, UTF-16 length counter and printable ratio
// probe used on large inputs so 32 MB files do not allocate temporary QStrings
// before we know whether they are UTF-8 or too large to display as text.
bool scanUtf8(const QByteArray &bytes, qsizetype *utf16UnitsOut, double *printableRatioOut) {
  const auto *data = reinterpret_cast<const uchar *>(bytes.constData());
  const qsizetype size = bytes.size();
  qsizetype units = 0;
  qsizetype codePoints = 0;
  qsizetype printable = 0;
  qsizetype i = 0;
  while (i < size) {
    const uchar b0 = data[i];
    if (b0 < 0x80) {
      ++units;
      ++codePoints;
      if ((b0 >= 0x20 && b0 != 0x7F) || b0 == '\t' || b0 == '\n' || b0 == '\r' || b0 == '\v' || b0 == '\f')
        ++printable;
      ++i;
      continue;
    }
    uint cp = 0;
    qsizetype seqLen = 0;
    if (b0 >= 0xC2 && b0 <= 0xDF) {
      seqLen = 2;
      if (i + 1 >= size)
        return false;
      const uchar b1 = data[i + 1];
      if ((b1 & 0xC0) != 0x80)
        return false;
      cp = ((b0 & 0x1F) << 6) | (b1 & 0x3F);
    } else if (b0 >= 0xE0 && b0 <= 0xEF) {
      seqLen = 3;
      if (i + 2 >= size)
        return false;
      const uchar b1 = data[i + 1];
      const uchar b2 = data[i + 2];
      if ((b1 & 0xC0) != 0x80 || (b2 & 0xC0) != 0x80)
        return false;
      if ((b0 == 0xE0 && b1 < 0xA0) || (b0 == 0xED && b1 > 0x9F))
        return false;
      cp = ((b0 & 0x0F) << 12) | ((b1 & 0x3F) << 6) | (b2 & 0x3F);
    } else if (b0 >= 0xF0 && b0 <= 0xF4) {
      seqLen = 4;
      if (i + 3 >= size)
        return false;
      const uchar b1 = data[i + 1];
      const uchar b2 = data[i + 2];
      const uchar b3 = data[i + 3];
      if ((b1 & 0xC0) != 0x80 || (b2 & 0xC0) != 0x80 || (b3 & 0xC0) != 0x80)
        return false;
      if ((b0 == 0xF0 && b1 < 0x90) || (b0 == 0xF4 && b1 > 0x8F))
        return false;
      cp = ((b0 & 0x07) << 18) | ((b1 & 0x3F) << 12) | ((b2 & 0x3F) << 6) | (b3 & 0x3F);
    } else {
      return false;
    }
    units += (cp > 0xFFFF) ? 2 : 1;
    ++codePoints;
    if (isPrintableCodePoint(cp))
      ++printable;
    i += seqLen;
  }
  if (utf16UnitsOut)
    *utf16UnitsOut = units;
  if (printableRatioOut)
    *printableRatioOut = codePoints == 0 ? 1.0 : static_cast<double>(printable) / static_cast<double>(codePoints);
  return true;
}

double scoreDecodedCandidate(const QString &text, const QString &charset) {
  if (text.isEmpty())
    return -1e9;
  const bool singleByte = charset == QLatin1String("windows-1252") || charset == QLatin1String("iso-8859-1");
  qsizetype printable = 0;
  qsizetype total = 0;
  for (qsizetype i = 0; i < text.size(); ++i) {
    const QChar c = text.at(i);
    ++total;
    if (c.isHighSurrogate()) {
      if (i + 1 < text.size() && text.at(i + 1).isLowSurrogate()) {
        const uint cp = QChar::surrogateToUcs4(c, text.at(++i));
        if (cp >= 0xF0000 || !isPrintableCodePoint(cp))
          return -1e9;
        ++printable;
        continue;
      }
      return -1e9;
    }
    const ushort u = c.unicode();
    if (u == 0xFFFD || (u >= 0x80 && u <= 0x9F) || (u >= 0xE000 && u <= 0xF8FF) || c.isLowSurrogate())
      return -1e9;
    if (isPrintableCodePoint(u))
      ++printable;
  }
  const double ratio = total == 0 ? 0.0 : static_cast<double>(printable) / static_cast<double>(total);
  if (ratio < 0.85)
    return -1e9;

  if (singleByte) {
    int highRun = 0;
    int maxRun = 0;
    double bonus = 0.0;
    for (qsizetype i = 0; i < text.size(); ++i) {
      const ushort u = text.at(i).unicode();
      if (u < 0x80) {
        highRun = 0;
        continue;
      }
      ++highRun;
      maxRun = qMax(maxRun, highRun);
      const bool westernLetter = (u >= 0xC0 && u <= 0xFF && u != 0xD7 && u != 0xF7) || isCp1252Punct(u);
      if (westernLetter) {
        const bool prevAscii = i > 0 && isAsciiWordContext(text.at(i - 1));
        const bool nextAscii = i + 1 < text.size() && isAsciiWordContext(text.at(i + 1));
        bonus += (prevAscii || nextAscii) ? 1.5 : 0.3;
      } else {
        bonus -= 1.5;
      }
    }
    double score = ratio + bonus / static_cast<double>(total);
    if (maxRun >= 3)
      score -= 0.3 * static_cast<double>(maxRun - 2) / qMax(1.0, static_cast<double>(total) / 4.0);
    return score;
  }

  double points = 0.0;
  qsizetype nonAscii = 0;
  for (qsizetype i = 0; i < text.size(); ++i) {
    uint cp = text.at(i).unicode();
    qsizetype endIndex = i;
    if (text.at(i).isHighSurrogate() && i + 1 < text.size() && text.at(i + 1).isLowSurrogate()) {
      cp = QChar::surrogateToUcs4(text.at(i), text.at(i + 1));
      endIndex = i + 1;
    }
    if (cp < 0x80)
      continue;
    ++nonAscii;
    const bool wedged = i > 0 && isAsciiLetter(text.at(i - 1)) && endIndex + 1 < text.size() &&
                        isAsciiLetter(text.at(endIndex + 1));
    if (charset == QLatin1String("gb18030")) {
      if (inTable(kSimplifiedOnlyCjk, cp))
        points += 3.0;
      else if (inTable(kCommonCjk, cp))
        points += 2.2;
      else if (isCjkIdeograph(cp))
        points += wedged ? 0.4 : (cp >= 0x3400 && cp <= 0x4DBF ? 0.3 : 0.9);
      else if (isCjkPunctuation(cp))
        points += 2.0;
      if (wedged && !inTable(kSimplifiedOnlyCjk, cp) && !inTable(kCommonCjk, cp))
        points -= 1.2;
    } else if (charset == QLatin1String("big5")) {
      if (inTable(kTraditionalOnlyCjk, cp))
        points += 3.2;
      else if (inTable(kCommonCjk, cp))
        points += 2.4;
      else if (isCjkIdeograph(cp))
        points += wedged ? 0.4 : 0.9;
      else if (isCjkPunctuation(cp))
        points += 2.0;
      if (wedged && !inTable(kTraditionalOnlyCjk, cp) && !inTable(kCommonCjk, cp))
        points -= 1.2;
    } else if (charset == QLatin1String("shift_jis")) {
      if (cp >= 0x3040 && cp <= 0x30FF)
        points += 3.2;
      else if (inTable(kJapaneseKanji, cp))
        points += 2.4;
      else if (isCjkIdeograph(cp))
        points += wedged ? 0.4 : 0.9;
      else if (isCjkPunctuation(cp) || cp == 0x30FB)
        points += 2.0;
      if (wedged)
        points -= 1.0;
    } else if (charset == QLatin1String("euc-kr")) {
      if (cp >= 0xAC00 && cp <= 0xD7A3)
        points += inTable(kCommonHangul, cp) ? 3.0 : 1.8;
      else if (isCjkIdeograph(cp))
        points += 0.2;
      if (wedged)
        points -= 1.0;
    }
    i = endIndex;
  }
  return nonAscii == 0 ? ratio : ratio + points / static_cast<double>(total);
}

QByteArray buildProbeSample(const QByteArray &bytes) {
  constexpr qsizetype kProbeWindow = 64 * 1024;
  if (bytes.size() <= kProbeWindow)
    return bytes;
  qsizetype firstNonAscii = -1;
  for (qsizetype i = 0; i < bytes.size(); ++i) {
    const auto b = static_cast<uchar>(bytes.at(i));
    if (b >= 0x80 || (b < 0x20 && b != '\t' && b != '\n' && b != '\r' && b != '\v' && b != '\f') || b == 0x7F) {
      firstNonAscii = i;
      break;
    }
  }
  qsizetype start = 0;
  if (firstNonAscii > kProbeWindow / 2) {
    start = qMax<qsizetype>(0, firstNonAscii - 256);
    while (start > 0 && static_cast<uchar>(bytes.at(start - 1)) >= 0x40)
      --start;
  }
  qsizetype end = qMin(bytes.size(), start + kProbeWindow);
  if (end < bytes.size()) {
    for (qsizetype p = end; p > start + kProbeWindow / 2; --p) {
      if (static_cast<uchar>(bytes.at(p - 1)) < 0x40) {
        end = p;
        break;
      }
    }
  }
  return bytes.mid(start, end - start);
}

QString detectLegacyCharsetOnSample(const QByteArray &sample) {
  bool has80to9F = false;
  for (const char raw : sample) {
    const auto b = static_cast<uchar>(raw);
    if (b >= 0x80 && b <= 0x9F) {
      has80to9F = true;
      break;
    }
  }

  QString bestId;
  double bestScore = 0.0;
  const QStringList candidates = {QStringLiteral("gb18030"), QStringLiteral("big5"),
                                  QStringLiteral("shift_jis"), QStringLiteral("euc-kr"),
                                  has80to9F ? QStringLiteral("windows-1252") : QStringLiteral("iso-8859-1")};
  for (const QString &id : candidates) {
    const CharsetDecodeResult decoded = decodeExplicit(sample, id);
    if (!decoded.ok || decoded.lossy)
      continue;
    const double score = scoreDecodedCandidate(decoded.text, id);
    if (score > bestScore) {
      bestScore = score;
      bestId = id;
    }
  }
  return bestScore >= 0.85 ? bestId : QString();
}

bool checkAlternatingNulUtf16(const QByteArray &bytes, QString *charsetOut) {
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
    *charsetOut = QStringLiteral("utf-16le");
    return true;
  }
  if (evenNul * 8 > sample && oddNul * 16 < sample) {
    *charsetOut = QStringLiteral("utf-16be");
    return true;
  }
  return false;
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

  double utf8Printable = 0.0;
  if (scanUtf8(bytes, nullptr, &utf8Printable) && utf8Printable >= 0.85)
    return decodeExplicit(bytes, QStringLiteral("utf-8"));

  QString utf16Guess;
  if (checkAlternatingNulUtf16(bytes, &utf16Guess)) {
    const CharsetDecodeResult decoded = decodeExplicit(bytes, utf16Guess);
    if (decoded.ok && !decoded.lossy && printableRatio(decoded.text) >= 0.85)
      return decoded;
  }

  const QString legacyId = detectLegacyCharsetOnSample(buildProbeSample(bytes));
  if (!legacyId.isEmpty()) {
    const CharsetDecodeResult decoded = decodeExplicit(bytes, legacyId);
    if (decoded.ok && !decoded.lossy && printableRatio(decoded.text) >= 0.85)
      return decoded;
  }
  return failure(QStringLiteral("charsetDecodeFailed"));
}

bool scanUtf16Or32(const QByteArray &bytes, const QString &id, qsizetype *utf16UnitsOut, double *printableRatioOut,
                   bool *lossyOut) {
  const bool is32 = id.startsWith(QLatin1String("utf-32"));
  const bool bigEndian = id == QLatin1String("utf-16be") || id == QLatin1String("utf-16-be-bom") ||
                         id == QLatin1String("utf-32be") || id == QLatin1String("utf-32-be-bom") ||
                         (id == QLatin1String("utf-16") && hasPrefix(bytes, "\xFE\xFF", 2)) ||
                         (id == QLatin1String("utf-32") && hasPrefix(bytes, "\x00\x00\xFE\xFF", 4));
  qsizetype offset = 0;
  if (hasPrefix(bytes, "\x00\x00\xFE\xFF", 4) && is32 && bigEndian)
    offset = 4;
  else if (hasPrefix(bytes, "\xFF\xFE\x00\x00", 4) && is32 && !bigEndian)
    offset = 4;
  else if (hasPrefix(bytes, "\xFE\xFF", 2) && !is32 && bigEndian)
    offset = 2;
  else if (hasPrefix(bytes, "\xFF\xFE", 2) && !is32 && !bigEndian)
    offset = 2;

  const auto *data = reinterpret_cast<const uchar *>(bytes.constData());
  const qsizetype size = bytes.size();
  qsizetype units = 0;
  qsizetype codePoints = 0;
  qsizetype printable = 0;
  bool lossy = false;

  if (is32) {
    for (; offset + 4 <= size; offset += 4) {
      const uint cp = bigEndian
                          ? ((uint(data[offset]) << 24) | (uint(data[offset + 1]) << 16) |
                             (uint(data[offset + 2]) << 8) | uint(data[offset + 3]))
                          : (uint(data[offset]) | (uint(data[offset + 1]) << 8) |
                             (uint(data[offset + 2]) << 16) | (uint(data[offset + 3]) << 24));
      if (offset == (hasPrefix(bytes, "\x00\x00\xFE\xFF", 4) || hasPrefix(bytes, "\xFF\xFE\x00\x00", 4) ? 4 : 0) &&
          cp == 0xFEFF)
        continue;
      if (cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) {
        lossy = true;
        units += 1;
        codePoints += 1;
        continue;
      }
      units += (cp > 0xFFFF) ? 2 : 1;
      ++codePoints;
      if (isPrintableCodePoint(cp))
        ++printable;
    }
    if (offset < size) {
      lossy = true;
      units += 1;
      codePoints += 1;
    }
  } else {
    bool first = true;
    for (; offset + 2 <= size; offset += 2) {
      const ushort u1 = bigEndian ? static_cast<ushort>((uint(data[offset]) << 8) | data[offset + 1])
                                  : static_cast<ushort>(data[offset] | (uint(data[offset + 1]) << 8));
      if (first && u1 == 0xFEFF) {
        first = false;
        continue;
      }
      first = false;
      if (QChar::isHighSurrogate(u1)) {
        if (offset + 4 <= size) {
          const ushort u2 = bigEndian ? static_cast<ushort>((uint(data[offset + 2]) << 8) | data[offset + 3])
                                      : static_cast<ushort>(data[offset + 2] | (uint(data[offset + 3]) << 8));
          if (QChar::isLowSurrogate(u2)) {
            const uint cp = QChar::surrogateToUcs4(u1, u2);
            units += 2;
            ++codePoints;
            if (isPrintableCodePoint(cp))
              ++printable;
            offset += 2;
            continue;
          }
        }
        lossy = true;
        units += 1;
        ++codePoints;
        continue;
      }
      if (QChar::isLowSurrogate(u1)) {
        lossy = true;
        units += 1;
        ++codePoints;
        continue;
      }
      units += 1;
      ++codePoints;
      if (isPrintableCodePoint(u1))
        ++printable;
    }
    if (offset < size) {
      lossy = true;
      units += 1;
      ++codePoints;
    }
  }
  if (utf16UnitsOut)
    *utf16UnitsOut = units;
  if (printableRatioOut)
    *printableRatioOut = codePoints == 0 ? 1.0 : static_cast<double>(printable) / static_cast<double>(codePoints);
  if (lossyOut)
    *lossyOut = lossy;
  return true;
}

bool validateLargeCjk(const QByteArray &bytes, const QString &id, qsizetype maxChars, bool requireStrict,
                      bool *tooLargeOut, bool *lossyOut) {
#if defined(Q_OS_WIN)
  const CharsetDecodeResult decoded = decodeExplicit(bytes, id);
  if (!decoded.ok || (requireStrict && decoded.lossy))
    return false;
  *lossyOut = decoded.lossy;
  *tooLargeOut = decoded.text.size() > maxChars;
  return true;
#elif defined(FFCHAN_HAVE_ICONV)
  const char *name = iconvName(id);
  if (!name)
    return false;
  bool lossy = false;
  qsizetype utf16Units = 0;
  if (!iconvConvert(bytes, name, "UTF-8", nullptr, requireStrict ? nullptr : &lossy, &utf16Units))
    return false;
  *lossyOut = lossy;
  *tooLargeOut = utf16Units > maxChars;
  return true;
#else
  Q_UNUSED(bytes);
  Q_UNUSED(id);
  Q_UNUSED(maxChars);
  Q_UNUSED(requireStrict);
  Q_UNUSED(tooLargeOut);
  Q_UNUSED(lossyOut);
  return false;
#endif
}

CharsetLoadResult loadWithKnownCharset(const QByteArray &bytes, const QString &id, qsizetype maxChars, bool strictAuto) {
  CharsetLoadResult out;
  out.charset = id;
  if (maxChars > 0) {
    if ((id == QLatin1String("utf-8") || id == QLatin1String("utf-8-bom")) && bytes.size() > maxChars) {
      const QByteArray payload = (id == QLatin1String("utf-8-bom") && hasPrefix(bytes, "\xEF\xBB\xBF", 3))
                                     ? bytes.mid(3)
                                     : bytes;
      qsizetype utf16Units = 0;
      double ratio = 0.0;
      if (scanUtf8(payload, &utf16Units, &ratio)) {
        if (strictAuto && ratio < 0.85) {
          out.errorCode = QStringLiteral("charsetDecodeFailed");
          return out;
        }
        if (utf16Units > maxChars) {
          out.ok = true;
          out.tooLarge = true;
          return out;
        }
      }
    } else if (isUtfCharset(id) && bytes.size() > maxChars * 2) {
      qsizetype utf16Units = 0;
      double ratio = 0.0;
      bool lossy = false;
      scanUtf16Or32(bytes, id, &utf16Units, &ratio, &lossy);
      if (strictAuto && (lossy || ratio < 0.85)) {
        out.errorCode = QStringLiteral("charsetDecodeFailed");
        return out;
      }
      if (utf16Units > maxChars) {
        out.ok = true;
        out.tooLarge = true;
        out.lossy = lossy;
        return out;
      }
    } else if ((id == QLatin1String("ascii") || id == QLatin1String("iso-8859-1") ||
                id == QLatin1String("windows-1252") || id == QLatin1String("raw")) &&
               bytes.size() > maxChars) {
      bool lossy = false;
      if (id == QLatin1String("ascii")) {
        for (const char raw : bytes) {
          if (static_cast<uchar>(raw) > 0x7F) {
            lossy = true;
            break;
          }
        }
      } else if (id == QLatin1String("windows-1252")) {
        for (const char raw : bytes) {
          const auto b = static_cast<uchar>(raw);
          if (b >= 0x80 && b <= 0x9F && kWindows1252[b - 0x80] == 0) {
            lossy = true;
            break;
          }
        }
      }
      if (strictAuto && lossy) {
        out.errorCode = QStringLiteral("charsetDecodeFailed");
        return out;
      }
      out.ok = true;
      out.tooLarge = true;
      out.lossy = lossy;
      return out;
    } else if (bytes.size() > maxChars * 4 && !isUtfCharset(id)) {
      bool tooLarge = false;
      bool lossy = false;
      if (!validateLargeCjk(bytes, id, maxChars, strictAuto, &tooLarge, &lossy)) {
        out.errorCode = QStringLiteral("charsetDecodeFailed");
        return out;
      }
      if (tooLarge) {
        out.ok = true;
        out.tooLarge = true;
        out.lossy = lossy;
        return out;
      }
    }
  }

  const CharsetDecodeResult decoded = decodeExplicit(bytes, id);
  if (!decoded.ok) {
    out.errorCode = decoded.errorCode;
    out.errorArg = decoded.errorArg;
    return out;
  }
  if (strictAuto && (decoded.lossy || printableRatio(decoded.text) < 0.85)) {
    out.errorCode = QStringLiteral("charsetDecodeFailed");
    return out;
  }
  out.ok = true;
  out.lossy = decoded.lossy;
  out.charset = decoded.charset;
  if (maxChars > 0 && decoded.text.size() > maxChars)
    out.tooLarge = true;
  else
    out.text = decoded.text;
  return out;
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

CharsetLoadResult decodeFileBytesWithCharset(const QByteArray &bytes, const QString &charsetId, qsizetype maxChars) {
  const QString id = normalizedCharset(charsetId);
  if (id != QLatin1String("auto"))
    return loadWithKnownCharset(bytes, id, maxChars, false);

  CharsetLoadResult empty;
  if (bytes.isEmpty()) {
    empty.ok = true;
    empty.charset = QStringLiteral("utf-8");
    return empty;
  }
  if (hasPrefix(bytes, "\xEF\xBB\xBF", 3))
    return loadWithKnownCharset(bytes, QStringLiteral("utf-8-bom"), maxChars, false);
  if (hasPrefix(bytes, "\xFF\xFE\x00\x00", 4))
    return loadWithKnownCharset(bytes, QStringLiteral("utf-32"), maxChars, false);
  if (hasPrefix(bytes, "\x00\x00\xFE\xFF", 4))
    return loadWithKnownCharset(bytes, QStringLiteral("utf-32-be-bom"), maxChars, false);
  if (hasPrefix(bytes, "\xFF\xFE", 2))
    return loadWithKnownCharset(bytes, QStringLiteral("utf-16"), maxChars, false);
  if (hasPrefix(bytes, "\xFE\xFF", 2))
    return loadWithKnownCharset(bytes, QStringLiteral("utf-16-be-bom"), maxChars, false);

  qsizetype utf16Units = 0;
  double utf8Printable = 0.0;
  if (scanUtf8(bytes, &utf16Units, &utf8Printable) && utf8Printable >= 0.85) {
    if (maxChars > 0 && utf16Units > maxChars) {
      CharsetLoadResult large;
      large.ok = true;
      large.tooLarge = true;
      large.charset = QStringLiteral("utf-8");
      return large;
    }
    return loadWithKnownCharset(bytes, QStringLiteral("utf-8"), maxChars, false);
  }

  QString utf16Guess;
  if (checkAlternatingNulUtf16(bytes, &utf16Guess)) {
    const CharsetLoadResult res = loadWithKnownCharset(bytes, utf16Guess, maxChars, true);
    if (res.ok)
      return res;
  }

  const QString legacyId = detectLegacyCharsetOnSample(buildProbeSample(bytes));
  if (!legacyId.isEmpty()) {
    const CharsetLoadResult res = loadWithKnownCharset(bytes, legacyId, maxChars, true);
    if (res.ok)
      return res;
  }

  empty.errorCode = QStringLiteral("charsetDecodeFailed");
  return empty;
}

CharsetEncodeResult encodeTextStrict(const QString &text, const QString &id) {
  CharsetEncodeResult result;
  if (isUtfCharset(id)) {
    if (hasLoneSurrogate(text))
      return encodeFailure(QStringLiteral("charsetEncodeFailed"));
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
  CharsetEncodeResult strict = encodeTextStrict(text, id);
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
