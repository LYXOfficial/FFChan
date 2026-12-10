#include "services/textcodec/TextCodecInternal.h"
#include "services/textcodec/TextCodecHelpers.h"

#include <QRegularExpression>
#include <QStringList>

#include <algorithm>

namespace FFChan::textcodec {
namespace {

using namespace detail;

QStringList splitTokens(const QString &input) {
  QStringList tokens;
  QString current;
  for (const QChar c : input) {
    if (c.isSpace() || c == ',' || c == ';' || c == ':') {
      if (!current.isEmpty()) {
        tokens.append(current);
        current.clear();
      }
    } else {
      current += c;
    }
  }
  if (!current.isEmpty())
    tokens.append(current);
  return tokens;
}

bool isAllHex(const QString &s) {
  if (s.isEmpty())
    return false;
  for (const QChar c : s) {
    if (!isHex(c))
      return false;
  }
  return true;
}

bool isDigitString(const QString &s) {
  if (s.isEmpty())
    return false;
  for (const QChar c : s) {
    if (c < QLatin1Char('0') || c > QLatin1Char('9'))
      return false;
  }
  return true;
}

bool looksLikeHex0x(const QString &text) {
  const QStringList tokens = splitTokens(text);
  if (tokens.isEmpty())
    return false;
  for (const QString &token : tokens) {
    if (!token.startsWith(QLatin1String("0x"), Qt::CaseInsensitive))
      return false;
    const QString body = token.mid(2);
    if (body.isEmpty() || body.size() > 4 || !isAllHex(body))
      return false;
  }
  return true;
}

bool looksLikeSpacedHex(const QString &text) {
  const QStringList tokens = splitTokens(text);
  if (tokens.size() < 2)
    return false;
  bool hasHexLetter = false;
  for (const QString &token : tokens) {
    if (token.size() != 2 || !isAllHex(token))
      return false;
    for (const QChar c : token) {
      if ((c >= QLatin1Char('a') && c <= QLatin1Char('f')) || (c >= QLatin1Char('A') && c <= QLatin1Char('F')))
        hasHexLetter = true;
    }
  }
  // "12:34:56:78" is far more likely a clock than four hex bytes.
  const bool colonOnly = text.contains(QLatin1Char(':')) && !text.contains(QLatin1Char(' ')) &&
                         !text.contains(QLatin1Char('\n')) && !text.contains(QLatin1Char('\t')) &&
                         !text.contains(QLatin1Char(','));
  if (colonOnly && !hasHexLetter && tokens.size() <= 6)
    return false;
  return true;
}

bool looksLikeRawHex(const QString &text) {
  // Wrapped raw hex may contain newlines, but spaces / commas / colons between
  // the bytes mean the token formats above are the better interpretation.
  if (text.contains(QLatin1Char(' ')) || text.contains(QLatin1Char(',')) || text.contains(QLatin1Char(':')) ||
      text.contains(QLatin1Char(';')))
    return false;
  QString clean;
  clean.reserve(text.size());
  for (const QChar c : text) {
    if (c.isSpace())
      continue;
    clean += c;
  }
  if (clean.size() < 8 || clean.size() % 2 != 0 || !isAllHex(clean))
    return false;
  return true;
}

bool looksLikeBinary(const QString &text) {
  const QStringList tokens = splitTokens(text);
  if (tokens.isEmpty())
    return false;
  int totalBits = 0;
  for (const QString &token : tokens) {
    QString body = token;
    if (body.startsWith(QLatin1String("0b"), Qt::CaseInsensitive))
      body = body.mid(2);
    if (body.isEmpty() || body.size() % 8 != 0)
      return false;
    for (const QChar c : body) {
      if (c != QLatin1Char('0') && c != QLatin1Char('1'))
        return false;
    }
    totalBits += body.size();
  }
  return totalBits >= 8;
}

bool looksLikeDecimalBytes(const QString &text, const QStringList &tokens) {
  if (tokens.size() < 2)
    return false;
  bool colonOnly = text.contains(QLatin1Char(':')) && !text.contains(QLatin1Char(' ')) &&
                   !text.contains(QLatin1Char('\n')) && !text.contains(QLatin1Char('\t')) &&
                   !text.contains(QLatin1Char(','));
  if (colonOnly && tokens.size() <= 6)
    return false;
  for (const QString &token : tokens) {
    QString body = token;
    if (body.startsWith(QLatin1Char('+')))
      body = body.mid(1);
    if (!isDigitString(body) || body.size() > 3)
      return false;
    if (body.toInt() > 255)
      return false;
  }
  return true;
}

bool looksLikeOctalBytes(const QString &text, const QStringList &tokens, bool *distinctive) {
  if (tokens.size() < 2)
    return false;
  const bool colonOnly = text.contains(QLatin1Char(':')) && !text.contains(QLatin1Char(' ')) &&
                         !text.contains(QLatin1Char('\n')) && !text.contains(QLatin1Char('\t')) &&
                         !text.contains(QLatin1Char(','));
  if (colonOnly && tokens.size() <= 6)
    return false;
  bool hasMarker = false;
  for (const QString &token : tokens) {
    QString body = token;
    if (body.startsWith(QLatin1String("0o"), Qt::CaseInsensitive)) {
      body = body.mid(2);
      hasMarker = true;
    } else if (body.size() > 1 && body.startsWith(QLatin1Char('0'))) {
      hasMarker = true;
    }
    if (body.isEmpty() || body.size() > 3)
      return false;
    for (const QChar c : body) {
      if (c < QLatin1Char('0') || c > QLatin1Char('7'))
        return false;
    }
    if (body.toInt() > 255)
      return false;
  }
  if (distinctive)
    *distinctive = hasMarker;
  return true;
}

bool looksLikeUnicodePoints(const QString &text) {
  const QStringList tokens = splitTokens(text);
  if (tokens.isEmpty())
    return false;
  for (const QString &token : tokens) {
    if (!token.startsWith(QLatin1String("U+"), Qt::CaseInsensitive))
      return false;
    const QString body = token.mid(2);
    if (body.isEmpty() || body.size() > 6 || !isAllHex(body))
      return false;
  }
  return true;
}

bool hasHtmlEntityShape(const QString &text) {
  for (int i = 0; i < text.size(); ++i) {
    if (text.at(i) != QLatin1Char('&'))
      continue;
    const int semi = text.indexOf(QLatin1Char(';'), i + 1);
    if (semi < 0 || semi - i > 32)
      continue;
    const QString body = text.mid(i + 1, semi - i - 1);
    if (body.isEmpty())
      continue;
    if (body.startsWith(QLatin1Char('#'))) {
      const bool hex = body.size() > 2 && (body.at(1) == QLatin1Char('x') || body.at(1) == QLatin1Char('X'));
      const QString number = hex ? body.mid(2) : body.mid(1);
      if (!number.isEmpty() && (hex ? isAllHex(number) : isDigitString(number)))
        return true;
    } else {
      bool allWord = true;
      for (const QChar c : body) {
        if (!c.isLetterOrNumber()) {
          allWord = false;
          break;
        }
      }
      if (allWord)
        return true;
    }
  }
  return false;
}

bool looksLikeAscii85(const QString &text) {
  const QString trimmed = text.trimmed();
  if (!trimmed.startsWith(QLatin1String("<~")) || !trimmed.endsWith(QLatin1String("~>")))
    return false;
  if (trimmed.size() <= 4)
    return false;
  for (int i = 2; i < trimmed.size() - 2; ++i) {
    const QChar c = trimmed.at(i);
    if (!c.isSpace() && (c < QLatin1Char('!') || c > QLatin1Char('u')))
      return false;
  }
  return true;
}

bool looksLikeBase64(const QString &text) {
  if (text.contains(QLatin1Char(' ')))
    return false;
  QString clean;
  clean.reserve(text.size());
  int eq = 0;
  bool urlChars = false;
  for (const QChar c : text) {
    if (c == QLatin1Char('\n') || c == QLatin1Char('\r') || c == QLatin1Char('\t'))
      continue;
    if (c == QLatin1Char('=')) {
      ++eq;
      if (eq > 2)
        return false;
      clean += c;
      continue;
    }
    if (eq > 0)
      return false; // data after padding
    const ushort u = c.unicode();
    const bool standard = (u >= 'A' && u <= 'Z') || (u >= 'a' && u <= 'z') || (u >= '0' && u <= '9') ||
                          u == '+' || u == '/';
    const bool url = u == '-' || u == '_';
    if (!standard && !url)
      return false;
    urlChars = urlChars || url;
    clean += c;
  }
  if (clean.size() < 8)
    return false;
  if (urlChars && clean.size() < 16)
    return false;
  const int dataSize = clean.size() - eq;
  return dataSize % 4 != 1;
}

bool isMostlyPrintable(const QByteArray &bytes) {
  if (bytes.isEmpty())
    return true;
  QStringDecoder decoder(QStringDecoder::Utf8, QStringDecoder::Flag::Stateless);
  const QString text = decoder.decode(bytes);
  if (decoder.hasError())
    return false;
  if (text.isEmpty())
    return false;
  int printable = 0;
  for (const QChar c : text) {
    if (c.isPrint() || c == QLatin1Char('\n') || c == QLatin1Char('\r') || c == QLatin1Char('\t'))
      ++printable;
  }
  return printable * 100 >= text.size() * 90;
}

bool decodeBaseAttempt(const QString &input, const QString &formatId, QByteArray *bytes) {
  QString code;
  QVariant arg;
  return decodeBase(input, formatId, Options{}, bytes, &code, &arg);
}

} // namespace

DetectOutcome detectTextRepresentation(const QString &input) {
  DetectOutcome result;
  result.formatId = QStringLiteral("text");
  result.bytes = input.toUtf8();

  if (input.isEmpty()) {
    result.confidence = 1.0;
    return result;
  }
  if (input.size() > 8 * 1024 * 1024) {
    result.confidence = 0.2;
    return result;
  }

  struct Candidate {
    QString id;
    double score;
    QByteArray bytes;
  };
  QVector<Candidate> candidates;

  auto add = [&](const QString &id, double score) {
    if (isTextBasedFormat(id)) {
      const TextDecodeOutcome decoded = decodeTextFormat(input, id);
      if (!decoded.ok)
        return;
      candidates.append({id, score, decoded.text.toUtf8()});
      return;
    }
    const DecodeOutcome decoded = decodeTextRepresentation(input, id, Options{});
    if (!decoded.ok)
      return;
    candidates.append({id, score, decoded.bytes});
  };
  const QString text = input.trimmed();
  if (looksLikeHex0x(text))
    add(QStringLiteral("hex0x"), 0.97);
  if (looksLikeBinary(text))
    add(QStringLiteral("bin"), 0.96);
  if (looksLikeUnicodePoints(text))
    add(QStringLiteral("unicode"), 0.94);
  if (hasHtmlEntityShape(text))
    add(QStringLiteral("html"), 0.9);
  if (looksLikeAscii85(text)) {
    QByteArray bytes;
    QString code;
    QVariant arg;
    if (decodeBase(text, QStringLiteral("base85"), Options{}, &bytes, &code, &arg))
      candidates.append({QStringLiteral("base85"), 0.9, bytes});
  }
  if (looksLikeSpacedHex(text))
    add(QStringLiteral("hex"), 0.86);
  if (text.contains(QLatin1String("%u"), Qt::CaseInsensitive))
    add(QStringLiteral("urlunicode"), 0.9);
  int quotedPrintableEscapes = 0;
  for (int i = 0; i + 2 < text.size(); ++i) {
    if (text.at(i) == QLatin1Char('=') && isHex(text.at(i + 1)) && isHex(text.at(i + 2)))
      ++quotedPrintableEscapes;
  }
  if (quotedPrintableEscapes >= 2)
    add(QStringLiteral("qp"), 0.72);
  if (text.contains(QLatin1Char('%')))
    add(QStringLiteral("url"), 0.82);
  if (text.contains(QLatin1Char('\\')))
    add(QStringLiteral("escape"), 0.84);
  if (looksLikeRawHex(text))
    add(QStringLiteral("hex"), 0.8);
  const QStringList tokens = splitTokens(text);
  bool octalDistinctive = false;
  if (looksLikeOctalBytes(text, tokens, &octalDistinctive))
    add(QStringLiteral("oct"), octalDistinctive ? 0.82 : 0.5);
  if (looksLikeDecimalBytes(text, tokens))
    add(QStringLiteral("dec"), 0.72);

  if (looksLikeBase64(text)) {
    QByteArray bytes;
    if (decodeBaseAttempt(text, QStringLiteral("base64"), &bytes)) {
      const bool padded = text.contains(QLatin1Char('='));
      const bool special = text.contains(QLatin1Char('+')) || text.contains(QLatin1Char('/')) ||
                           text.contains(QLatin1Char('-')) || text.contains(QLatin1Char('_'));
      const int dataSize = static_cast<int>(text.size());
      double score = 0.35;
      if (padded)
        score = 0.9;
      else if (special)
        score = 0.84;
      else if (dataSize >= 16 && !isMostlyPrintable(bytes))
        score = 0.68;
      if (score >= 0.5)
        candidates.append({QStringLiteral("base64"), score, bytes});
    }
  }

  QString base32Clean;
  bool base32HasDigit = false;
  bool base32MixedCase = false;
  for (const QChar c : text) {
    if (c == QLatin1Char(' '))
      base32Clean.clear(); // sentences are not base32; abort below
    if (c.isSpace())
      continue;
    if (c >= QLatin1Char('2') && c <= QLatin1Char('7'))
      base32HasDigit = true;
    if (c.isLower())
      base32MixedCase = true;
    base32Clean += c;
  }
  if (!text.contains(QLatin1Char(' ')) && base32Clean.size() >= 8 && !base32MixedCase) {
    bool valid = true;
    bool padded = false;
    int data = 0;
    for (const QChar c : base32Clean) {
      if (c == QLatin1Char('=')) {
        padded = true;
        continue;
      }
      if (padded) {
        valid = false;
        break;
      }
      const ushort u = c.toUpper().unicode();
      if ((u >= 'A' && u <= 'Z') || (u >= '2' && u <= '7'))
        ++data;
      else {
        valid = false;
        break;
      }
    }
    if (valid && (padded || base32HasDigit) && data % 8 != 1 && data >= 8) {
      QByteArray bytes;
      if (decodeBaseAttempt(base32Clean, QStringLiteral("base32"), &bytes))
        candidates.append({QStringLiteral("base32"), padded ? 0.86 : 0.62, bytes});
    }
  }

  // Plain text: whitespace / non-ASCII content strongly suggests it is already
  // readable text rather than an encoded byte string.
  bool textish = false;
  for (const QChar c : input) {
    if (c.isSpace() || c.unicode() > 0x7F) {
      textish = true;
      break;
    }
  }
  candidates.append({QStringLiteral("text"), textish ? 0.44 : 0.35, result.bytes});

  std::stable_sort(candidates.begin(), candidates.end(),
                   [](const Candidate &a, const Candidate &b) { return a.score > b.score; });
  QStringList ids;
  for (const Candidate &candidate : candidates) {
    if (!ids.contains(candidate.id))
      ids.append(candidate.id);
    if (ids.size() >= 5)
      break;
  }
  result.candidates = ids;

  const Candidate &best = candidates.first();
  result.formatId = best.id;
  result.confidence = best.score;
  result.bytes = best.bytes;
  return result;
}

} // namespace FFChan::textcodec
