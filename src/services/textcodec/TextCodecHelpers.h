// Small shared helpers for the text-codec implementation files. Kept header-only
// so the representations / escape / detection translation units stay under the
// per-file line budget without an extra object file for trivial functions.
#pragma once

#include <QByteArray>
#include <QChar>
#include <QString>
#include <QStringConverter>
#include <QStringList>
#include <QVector>

namespace FFChan::textcodec::detail {

inline int hexDigit(QChar c) {
  const ushort u = c.unicode();
  if (u >= '0' && u <= '9')
    return u - '0';
  if (u >= 'a' && u <= 'f')
    return u - 'a' + 10;
  if (u >= 'A' && u <= 'F')
    return u - 'A' + 10;
  return -1;
}

inline bool isHex(QChar c) { return hexDigit(c) >= 0; }

inline void appendUtf8(QByteArray &out, uint cp) {
  if (cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))
    cp = 0xFFFD;
  if (cp <= 0x7F) {
    out.append(static_cast<char>(cp));
  } else if (cp <= 0x7FF) {
    out.append(static_cast<char>(0xC0 | (cp >> 6)));
    out.append(static_cast<char>(0x80 | (cp & 0x3F)));
  } else if (cp <= 0xFFFF) {
    out.append(static_cast<char>(0xE0 | (cp >> 12)));
    out.append(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
    out.append(static_cast<char>(0x80 | (cp & 0x3F)));
  } else {
    out.append(static_cast<char>(0xF0 | (cp >> 18)));
    out.append(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
    out.append(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
    out.append(static_cast<char>(0x80 | (cp & 0x3F)));
  }
}

inline QString decodeUtf8(const QByteArray &bytes, bool *lossy) {
  QStringDecoder decoder(QStringDecoder::Utf8, QStringDecoder::Flag::Stateless);
  QString text = decoder.decode(bytes);
  if (lossy)
    *lossy = decoder.hasError();
  return text;
}

inline bool isHexSeparator(QChar c) {
  return c.isSpace() || c == ',' || c == ';' || c == ':' || c == '_';
}

inline bool isNumberSeparator(QChar c) {
  return c.isSpace() || c == ',' || c == ';' || c == ':' || c == '_';
}

struct Token {
  QString text;
  int pos = 0; // 0-based index of the first character in the source string
};

inline QVector<Token> tokenize(const QString &input) {
  QVector<Token> tokens;
  int start = -1;
  for (int i = 0; i < input.size(); ++i) {
    if (isNumberSeparator(input.at(i))) {
      if (start >= 0) {
        tokens.append({input.mid(start, i - start), start});
        start = -1;
      }
    } else if (start < 0) {
      start = i;
    }
  }
  if (start >= 0)
    tokens.append({input.mid(start), start});
  return tokens;
}

inline QString wrapTextLines(const QString &text, int width, bool breakAtSpaces = true) {
  if (width <= 0 || text.size() <= width)
    return text;
  // Space-separated output (hex bytes, decimal/octal/binary tokens, UTF-16/32
  // units, grouped Base text) must be broken at token boundaries; splitting a
  // token in half would change what the decoder sees. Base45 is the exception:
  // its space is an alphabet character, so it is wrapped per character.
  if (breakAtSpaces && text.contains(QLatin1Char(' '))) {
    const QStringList tokens = text.split(QLatin1Char(' '));
    QString out;
    QString line;
    for (const QString &token : tokens) {
      if (token.isEmpty())
        continue;
      if (!line.isEmpty() && line.size() + 1 + token.size() > width) {
        if (!out.isEmpty())
          out += QLatin1Char('\n');
        out += line;
        line = token;
      } else {
        if (!line.isEmpty())
          line += QLatin1Char(' ');
        line += token;
      }
    }
    if (!line.isEmpty()) {
      if (!out.isEmpty())
        out += QLatin1Char('\n');
      out += line;
    }
    return out;
  }
  // Compact Base/hex output is safe to break anywhere: decoders treat a
  // newline as ignorable whitespace.
  QString out;
  out.reserve(text.size() + text.size() / width + 1);
  for (int i = 0; i < text.size(); i += width) {
    if (i > 0)
      out += QLatin1Char('\n');
    out += text.mid(i, width);
  }
  return out;
}

inline QString groupWithSpaces(const QString &text, int groupSize) {
  if (groupSize <= 0 || text.size() <= groupSize)
    return text;
  QString out;
  out.reserve(text.size() + text.size() / groupSize);
  for (int i = 0; i < text.size(); i += groupSize) {
    if (i > 0)
      out += QLatin1Char(' ');
    out += text.mid(i, groupSize);
  }
  return out;
}

inline QString hexDump(const QByteArray &bytes, int maxBytes = 4096) {
  const int limit = static_cast<int>(qMin<qsizetype>(bytes.size(), maxBytes));
  QStringList lines;
  for (int offset = 0; offset < limit; offset += 16) {
    QString line = QString::number(offset, 16).rightJustified(8, QLatin1Char('0')) + QLatin1String("  ");
    QString ascii;
    for (int i = 0; i < 16; ++i) {
      if (offset + i < limit) {
        const auto b = static_cast<uchar>(bytes.at(offset + i));
        line += QString::number(b, 16).rightJustified(2, QLatin1Char('0')) + QLatin1Char(' ');
        ascii += (b >= 0x20 && b <= 0x7E) ? QLatin1Char(static_cast<char>(b)) : QLatin1Char('.');
      } else {
        line += QLatin1String("   ");
        ascii += QLatin1Char(' ');
      }
      if (i == 7)
        line += QLatin1Char(' ');
    }
    line += QLatin1String(" |") + ascii + QLatin1Char('|');
    lines.append(line);
  }
  return lines.join(QLatin1Char('\n'));
}

} // namespace FFChan::textcodec::detail
