#include "services/DocumentService.h"
#include "app/Settings.h"
#include "core/AppPaths.h"
#include "core/ToolOutputCleanup.h"
#include "core/ZipMini.h"

#include <QBuffer>
#include <QClipboard>
#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPageLayout>
#include <QPageSize>
#include <QPointer>
#include <QStringConverter>
#include <QPainter>
#include <QPdfWriter>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QSysInfo>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QTextDocument>
#include <QTextStream>
#include <QThreadPool>
#include <QTimer>
#include <QUrl>
#include <QXmlStreamReader>
#include <QtMath>
#include <algorithm>
#include <memory>
#include <atomic>
#include <utility>
#include <yaml-cpp/yaml.h>

#ifdef FFCHAN_HAS_QT_PDF
#include <QPdfDocument>
#include <QPdfSelection>
#endif
#include "services/document/DocumentInternals.h"

namespace FFChan {

using namespace document;

namespace document {

QString xmlSafeText(const QString &text) {
  QString out;
  out.reserve(text.size());
  for (const QChar ch : text) {
    const ushort u = ch.unicode();
    if ((u < 0x20 && u != 0x09 && u != 0x0A && u != 0x0D) || u == 0xFFFE || u == 0xFFFF)
      continue;
    out += ch;
  }
  return out;
}
QString xmlEscapeText(const QString &text) { return xmlSafeText(text).toHtmlEscaped(); }
QString sanitizeHtmlFragment(const QString &html) {
  QString out = html;
  static const QRegularExpression scriptRe(QStringLiteral("<script\\b[^>]*>[\\s\\S]*?</script\\s*>"),
                                           QRegularExpression::CaseInsensitiveOption);
  static const QRegularExpression iframeRe(QStringLiteral("<iframe\\b[^>]*>[\\s\\S]*?</iframe\\s*>"),
                                           QRegularExpression::CaseInsensitiveOption);
  static const QRegularExpression objectRe(QStringLiteral("<object\\b[^>]*>[\\s\\S]*?</object\\s*>"),
                                           QRegularExpression::CaseInsensitiveOption);
  static const QRegularExpression noscriptRe(QStringLiteral("<noscript\\b[^>]*>[\\s\\S]*?</noscript\\s*>"),
                                             QRegularExpression::CaseInsensitiveOption);
  static const QRegularExpression templateRe(QStringLiteral("<template\\b[^>]*>[\\s\\S]*?</template\\s*>"),
                                             QRegularExpression::CaseInsensitiveOption);
  static const QRegularExpression voidActiveRe(QStringLiteral("<(?:embed|meta|link|base|param|source|track)\\b[^>]*>"),
                                               QRegularExpression::CaseInsensitiveOption);
  static const QRegularExpression formTagRe(QStringLiteral("</?form\\b[^>]*>"),
                                            QRegularExpression::CaseInsensitiveOption);
  static const QRegularExpression eventAttrRe(QStringLiteral("\\son[a-zA-Z]+\\s*=\\s*(?:\"[^\"]*\"|'[^']*'|[^\\s>]+)"),
                                              QRegularExpression::CaseInsensitiveOption);
  static const QRegularExpression jsUrlRe(
      QStringLiteral(
          "(?:href|src|action)\\s*=\\s*(?:\"\\s*javascript:[^\"]*\"|'\\s*javascript:[^']*'|javascript:[^\\s>]+)"),
      QRegularExpression::CaseInsensitiveOption);
  out.remove(scriptRe);
  out.remove(iframeRe);
  out.remove(objectRe);
  out.remove(noscriptRe);
  out.remove(templateRe);
  out.remove(voidActiveRe);
  out.remove(formTagRe);
  out.remove(eventAttrRe);
  out.remove(jsUrlRe);
  out.replace(QStringLiteral("javascript:"), QString(), Qt::CaseInsensitive);
  return out;
}
QString localAttribute(const QXmlStreamReader &xml, const char *localName) {
  const QLatin1String wanted(localName);
  for (const QXmlStreamAttribute &attr : xml.attributes()) {
    if (attr.name() == wanted)
      return attr.value().toString();
  }
  return QString();
}
QString decodeRtfByteRun(const QByteArray &bytes, int codepage) {
  if (bytes.isEmpty())
    return QString();
  // Map the RTF ANSI codepage onto a Qt6 text decoder; GB18030 is a superset of GBK/CP936.
  const char *encoding = nullptr;
  switch (codepage) {
  case 936:
  case 54936:
    encoding = "GB18030";
    break;
  case 950:
    encoding = "Big5";
    break;
  case 932:
    encoding = "Shift_JIS";
    break;
  case 949:
    encoding = "EUC-KR";
    break;
  default:
    break;
  }
  if (encoding) {
    QStringDecoder dec(encoding);
    if (dec.isValid())
      return dec.decode(bytes);
  }
  // windows-1252 / unlabeled ANSI: Latin-1 never fails and preserves byte values.
  return QString::fromLatin1(bytes);
}
QString resolvedFFmpegPath() {
  const QString p = getSetting("ffmpeg-path");
  return p.isEmpty() ? QStringLiteral("ffmpeg") : p;
}
bool renderTextDocToPdf(const QTextDocument &doc, const QString &outputPath) {
  // QTextDocument::print() adds its own margins on top of the writer's page margins, which used
  // to squeeze the text into a ~138 mm column centred on the page. Render manually instead:
  // clone -> exact content width in points -> paint page by page with a pt-based transform.
  constexpr double kMarginMm = 16.0;
  constexpr int kDpi = 150;
  constexpr double kPtPerMm = 72.0 / 25.4;

  QPdfWriter writer(outputPath);
  writer.setCreator(QStringLiteral("FFChan " FFCHAN_VERSION_STRING));
  writer.setPageSize(QPageSize(QPageSize::A4));
  writer.setPageMargins(QMarginsF(0, 0, 0, 0));
  writer.setResolution(kDpi);

  const QSizeF pageMm = QPageSize(QPageSize::A4).size(QPageSize::Millimeter);
  const double contentW = (pageMm.width() - 2.0 * kMarginMm) * kPtPerMm;
  const double contentH = (pageMm.height() - 2.0 * kMarginMm) * kPtPerMm;
  if (contentW <= 0.0 || contentH <= 0.0)
    return false;

  if (isConversionAborted())
    return false;

  std::unique_ptr<QTextDocument> render(doc.clone());
  // clone() drops the base URL, which makes relative <img src="..."/> resolve to nothing and
  // render as the broken-image placeholder.
  render->setBaseUrl(doc.baseUrl());
  render->setDocumentMargin(0.0);
  render->setTextWidth(contentW);
  render->setPageSize(QSizeF(contentW, contentH));
  if (isConversionAborted())
    return false;

  QPainter painter(&writer);
  if (!painter.isActive())
    return false;
  const int pageCount = qMax(1, render->pageCount());
  for (int i = 0; i < pageCount; ++i) {
    if (isConversionAborted()) {
      painter.end();
      QFile::remove(outputPath);
      return false;
    }
    if (i > 0)
      writer.newPage();
    painter.save();
    painter.scale(kDpi / 72.0, kDpi / 72.0); // painter unit = point
    painter.translate(kMarginMm * kPtPerMm, kMarginMm * kPtPerMm - i * contentH);
    render->drawContents(&painter, QRectF(0.0, i * contentH, contentW, contentH));
    painter.restore();
  }
  painter.end();
  return QFileInfo::exists(outputPath) && QFileInfo(outputPath).size() > 0;
}
QString stripLatexMathExpr(const QString &expr) {
  QString s = expr;
  static const QRegularExpression fracRe(QStringLiteral("\\\\d?frac\\{([^{}]*)\\}\\{([^{}]*)\\}"));
  for (int pass = 0; pass < 3; ++pass) {
    const QString prev = s;
    s.replace(fracRe, QStringLiteral("(\\1)/(\\2)"));
    if (s == prev)
      break;
  }
  static const QRegularExpression sqrtRe(QStringLiteral("\\\\sqrt(?:\\[[^\\]]*\\])?\\{([^{}]*)\\}"));
  s.replace(sqrtRe, QStringLiteral("sqrt(\\1)"));

  // Common math operators/symbols to readable Unicode
  s.replace(QStringLiteral("\\times"), QStringLiteral("×"));
  s.replace(QStringLiteral("\\cdot"), QStringLiteral("·"));
  s.replace(QStringLiteral("\\pm"), QStringLiteral("±"));
  s.replace(QStringLiteral("\\leq"), QStringLiteral("≤"));
  s.replace(QStringLiteral("\\le "), QStringLiteral("≤ "));
  s.replace(QStringLiteral("\\geq"), QStringLiteral("≥"));
  s.replace(QStringLiteral("\\ge "), QStringLiteral("≥ "));
  s.replace(QStringLiteral("\\neq"), QStringLiteral("≠"));
  s.replace(QStringLiteral("\\approx"), QStringLiteral("≈"));
  s.replace(QStringLiteral("\\infty"), QStringLiteral("∞"));
  s.replace(QStringLiteral("\\rightarrow"), QStringLiteral("→"));
  s.replace(QStringLiteral("\\to "), QStringLiteral("→ "));

  // Strip sizing/spacing commands
  static const QRegularExpression spacingRe(
      QStringLiteral("\\\\(?:left|right|bigl?|bigr?|Bigl?|Bigr?|qquad|quad|displaystyle|textstyle)\\b"));
  s.remove(spacingRe);
  s.replace(QStringLiteral("\\,"), QStringLiteral(" "));
  s.replace(QStringLiteral("\\;"), QStringLiteral(" "));
  s.replace(QStringLiteral("\\!"), QString());

  // Unwrap \text{...}, \mathrm{...}, \mathbf{...}, etc.
  static const QRegularExpression cmdArgRe(QStringLiteral("\\\\[a-zA-Z]+\\{([^{}]*)\\}"));
  for (int pass = 0; pass < 4; ++pass) {
    const QString prev = s;
    s.replace(cmdArgRe, QStringLiteral("\\1"));
    if (s == prev)
      break;
  }
  // Drop remaining leading backslashes on Greek letters / commands (\alpha -> alpha)
  static const QRegularExpression bareCmdRe(QStringLiteral("\\\\([a-zA-Z]+)"));
  s.replace(bareCmdRe, QStringLiteral("\\1"));
  s.remove(QLatin1Char('{'));
  s.remove(QLatin1Char('}'));
  return s.simplified();
}
QString stripMarkdownToPlainText(const QString &md) {
  QString src = md;
  src.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
  // Strip YAML frontmatter (--- ... ---) at top of file
  static const QRegularExpression frontmatterRe(QStringLiteral("\\A---\\n[\\s\\S]*?\\n---\\n?"));
  src.remove(frontmatterRe);

  // Protect fenced code blocks and inline `code` spans before any markup stripping: operators
  // such as `<`, `<<` or `<span>` inside code are literal text, not HTML tags
  // (docs review R3-P1-01 / DOC3-01).
  QStringList protectedChunks;
  auto tokenFor = [&protectedChunks](const QString &body) {
    const int idx = protectedChunks.size();
    protectedChunks.append(body);
    return QString(QChar(0xE000)) + QString::number(idx) + QChar(0xE001);
  };
  auto protectInlineCode = [&](const QString &line) -> QString {
    QString outLine;
    int i = 0;
    while (i < line.size()) {
      if (line.at(i) != QLatin1Char('`')) {
        outLine += line.at(i);
        ++i;
        continue;
      }
      int run = 1;
      while (i + run < line.size() && line.at(i + run) == QLatin1Char('`'))
        ++run;
      int close = -1;
      for (int j = i + run; j < line.size(); ++j) {
        if (line.at(j) != QLatin1Char('`'))
          continue;
        int r = 1;
        while (j + r < line.size() && line.at(j + r) == QLatin1Char('`'))
          ++r;
        if (r == run) {
          close = j;
          break;
        }
        j += r - 1;
      }
      if (close < 0) {
        outLine += line.mid(i);
        break;
      }
      outLine += tokenFor(line.mid(i + run, close - i - run));
      i = close + run;
    }
    return outLine;
  };

  QStringList lines = src.split(QLatin1Char('\n'));
  QStringList processed;
  bool inFence = false;
  QString fenceMarker;
  QString codeBuffer;
  for (const QString &line : lines) {
    const QString trimmed = line.trimmed();
    if (!inFence && (trimmed.startsWith(QStringLiteral("```")) || trimmed.startsWith(QStringLiteral("~~~")))) {
      inFence = true;
      fenceMarker = trimmed.left(3);
      codeBuffer.clear();
      continue;
    }
    if (inFence) {
      if (trimmed.startsWith(fenceMarker)) {
        inFence = false;
        processed << tokenFor(codeBuffer);
        codeBuffer.clear();
      } else {
        codeBuffer += line + QLatin1Char('\n');
      }
      continue;
    }
    processed << protectInlineCode(line);
  }
  if (inFence)
    processed << tokenFor(codeBuffer);
  src = processed.join(QLatin1Char('\n'));

  // Strip embedded LaTeX math ($$...$$, \[...\], \(...\), $...$) before Markdown parsing
  auto replaceMath = [](QString &text, const QRegularExpression &re) {
    QString result;
    int lastPos = 0;
    QRegularExpressionMatchIterator it = re.globalMatch(text);
    while (it.hasNext()) {
      const QRegularExpressionMatch m = it.next();
      result += text.mid(lastPos, m.capturedStart() - lastPos);
      result += stripLatexMathExpr(m.captured(1));
      lastPos = m.capturedEnd();
    }
    result += text.mid(lastPos);
    text = std::move(result);
  };
  static const QRegularExpression displayDollarRe(QStringLiteral("\\$\\$([\\s\\S]+?)\\$\\$"));
  static const QRegularExpression displayBracketRe(QStringLiteral("\\\\\\[([\\s\\S]+?)\\\\\\]"));
  static const QRegularExpression inlineParenRe(QStringLiteral("\\\\\\((.+?)\\\\\\)"));
  static const QRegularExpression inlineDollarRe(QStringLiteral("(?<!\\\\)\\$([^\\$\\n]+?)(?<!\\\\)\\$"));
  replaceMath(src, displayDollarRe);
  replaceMath(src, displayBracketRe);
  replaceMath(src, inlineParenRe);
  replaceMath(src, inlineDollarRe);
  src.replace(QStringLiteral("\\$"), QStringLiteral("$"));

  QTextDocument doc;
  doc.setMarkdown(src);
  QString out = doc.toPlainText();
  // Remove Qt object replacement chars (images/rules). Only strip *known* HTML tags; a bare
  // `<[^>]+>` regex used to eat everything after an `i < 10` comparison.
  out.remove(QChar(0xFFFC));
  static const QRegularExpression htmlTagRe(
      QStringLiteral("</?(?:a|b|i|u|s|em|strong|p|div|span|br|hr|h[1-6]|ul|ol|li|table|thead|tbody"
                     "|tr|td|th|blockquote|pre|code|img|sup|sub|del|ins|font|center|small|big"
                     "|figure|figcaption|details|summary|mark|kbd|var|samp)\\b[^>]*>"),
      QRegularExpression::CaseInsensitiveOption);
  out.remove(htmlTagRe);

  // Restore the protected code chunks verbatim.
  QString restored;
  for (int i = 0; i < out.size();) {
    if (out.at(i) == QChar(0xE000)) {
      const int close = out.indexOf(QChar(0xE001), i + 1);
      if (close > i) {
        bool ok = false;
        const int idx = out.mid(i + 1, close - i - 1).toInt(&ok);
        if (ok && idx >= 0 && idx < protectedChunks.size()) {
          restored += protectedChunks.at(idx);
          i = close + 1;
          continue;
        }
      }
    }
    restored += out.at(i);
    ++i;
  }
  out = std::move(restored);

  static const QRegularExpression multiBlankRe(QStringLiteral("\\n{3,}"));
  out.replace(multiBlankRe, QStringLiteral("\n\n"));
  return out.trimmed() + QLatin1Char('\n');
}
QString stripRtfToPlainText(const QString &rtf) {
  QString out;
  out.reserve(rtf.size());
  int skipDepth = 0;
  int depth = 0;
  int codepage = 1252; // RTF default ANSI codepage when \ansicpg is absent
  int ucSkip = 1;
  const int n = rtf.size();

  for (int i = 0; i < n; ++i) {
    const QChar ch = rtf.at(i);
    if (ch == QLatin1Char('{')) {
      ++depth;
      // Check if this group is a non-text destination (fonttbl, colortbl, stylesheet, \*)
      const QString peek = rtf.mid(i + 1, 20);
      if (skipDepth == 0 &&
          (peek.startsWith(QStringLiteral("\\*")) || peek.startsWith(QStringLiteral("\\fonttbl")) ||
           peek.startsWith(QStringLiteral("\\colortbl")) || peek.startsWith(QStringLiteral("\\stylesheet")) ||
           peek.startsWith(QStringLiteral("\\info")) || peek.startsWith(QStringLiteral("\\pict")))) {
        skipDepth = depth;
      }
      continue;
    }
    if (ch == QLatin1Char('}')) {
      if (skipDepth == depth)
        skipDepth = 0;
      if (depth > 0)
        --depth;
      continue;
    }
    if (skipDepth > 0)
      continue;

    if (ch == QLatin1Char('\r') || ch == QLatin1Char('\n'))
      continue;

    if (ch == QLatin1Char('\\') && i + 1 < n) {
      const QChar next = rtf.at(i + 1);
      if (next == QLatin1Char('\\') || next == QLatin1Char('{') || next == QLatin1Char('}')) {
        out += next;
        ++i;
        continue;
      }
      if (next == QLatin1Char('\'')) {
        // '\hh bytes belong to the current ANSI codepage (e.g. GBK for \ansicpg936); collect
        // the whole run so multi-byte characters decode correctly (docs review D10/DOCE3-02).
        QByteArray bytes;
        int j = i;
        while (j + 3 < n && rtf.at(j) == QLatin1Char('\\') && rtf.at(j + 1) == QLatin1Char('\'')) {
          bool ok = false;
          const int byteVal = rtf.mid(j + 2, 2).toInt(&ok, 16);
          if (!ok)
            break;
          bytes.append(static_cast<char>(byteVal));
          j += 4;
        }
        if (!bytes.isEmpty()) {
          out += decodeRtfByteRun(bytes, codepage);
          i = j - 1;
          continue;
        }
      }
      if (next == QLatin1Char('~')) {
        out += QLatin1Char(' ');
        ++i;
        continue;
      }
      // Parse control word
      int j = i + 1;
      while (j < n && rtf.at(j).isLetter())
        ++j;
      const QString word = rtf.mid(i + 1, j - i - 1);
      // Optional numeric parameter (may be negative)
      int k = j;
      if (k < n && rtf.at(k) == QLatin1Char('-'))
        ++k;
      while (k < n && rtf.at(k).isDigit())
        ++k;
      const QString param = rtf.mid(j, k - j);
      // Skip optional single trailing space delimiter
      if (k < n && rtf.at(k) == QLatin1Char(' '))
        ++k;
      i = k - 1;

      if (word == QStringLiteral("ansicpg") && !param.isEmpty()) {
        codepage = param.toInt();
      } else if (word == QStringLiteral("uc") && !param.isEmpty()) {
        ucSkip = qBound(0, param.toInt(), 4);
      } else if (word == QStringLiteral("par") || word == QStringLiteral("line")) {
        out += QLatin1Char('\n');
      } else if (word == QStringLiteral("tab")) {
        out += QLatin1Char('\t');
      } else if (word == QStringLiteral("u") && !param.isEmpty()) {
        int code = param.toInt();
        if (code < 0)
          code += 65536;
        out += QChar(code);
        // Skip the fallback replacement chars that follow \uN (e.g. '?').
        for (int s = 0; s < ucSkip && i + 1 < n; ++s) {
          const QChar fx = rtf.at(i + 1);
          if (fx == QLatin1Char('\\') || fx == QLatin1Char('{') || fx == QLatin1Char('}'))
            break;
          ++i;
        }
      } else if (word == QStringLiteral("bin") && !param.isEmpty()) {
        i = qMin(n - 1, i + param.toInt());
      }
      continue;
    }
    out += ch;
  }

  static const QRegularExpression multiBlankRe(QStringLiteral("\\n{3,}"));
  out.replace(multiBlankRe, QStringLiteral("\n\n"));
  return out.trimmed() + QLatin1Char('\n');
}
QString stripLatexToPlainText(const QString &tex) {
  QString s = tex;
  s.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
  const int beginIdx = s.indexOf(QStringLiteral("\\begin{document}"));
  if (beginIdx >= 0)
    s = s.mid(beginIdx + 16);
  const int endIdx = s.indexOf(QStringLiteral("\\end{document}"));
  if (endIdx >= 0)
    s = s.left(endIdx);

  // Strip unescaped % comments
  static const QRegularExpression commentRe(QStringLiteral("(?<!\\\\)%[^\\n]*"));
  s.remove(commentRe);
  // Line breaks
  s.replace(QStringLiteral("\\\\"), QStringLiteral("\n"));
  // Remove \begin{...} / \end{...}
  static const QRegularExpression envRe(QStringLiteral("\\\\(?:begin|end)\\{[^}]*\\}(?:\\[[^\\]]*\\])?"));
  s.remove(envRe);
  // Unwrap formatting/heading commands: \cmd[opt]{content} -> content
  static const QRegularExpression cmdArgRe(QStringLiteral("\\\\[a-zA-Z]+\\*?(?:\\[[^\\]]*\\])?\\{([^{}]*)\\}"));
  for (int pass = 0; pass < 4; ++pass) {
    const QString prev = s;
    s.replace(cmdArgRe, QStringLiteral("\\1"));
    if (s == prev)
      break;
  }
  // Remove remaining standalone commands (\item, \par, \noindent, etc.)
  static const QRegularExpression itemRe(QStringLiteral("\\\\item\\b\\s*"));
  s.replace(itemRe, QStringLiteral("- "));
  static const QRegularExpression cmdRe(QStringLiteral("\\\\[a-zA-Z]+\\*?"));
  s.remove(cmdRe);
  s.remove(QLatin1Char('{'));
  s.remove(QLatin1Char('}'));
  static const QRegularExpression multiBlankRe(QStringLiteral("\\n{3,}"));
  s.replace(multiBlankRe, QStringLiteral("\n\n"));
  return s.trimmed() + QLatin1Char('\n');
}
QString stripMarkupToPlainText(const QString &text, const QString &ext) {
  QString s = text;
  s.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));

  if (ext == QStringLiteral("org")) {
    static const QRegularExpression directiveRe(QStringLiteral("(?m)^#\\+[^\\n]*\\n?"));
    static const QRegularExpression headingRe(QStringLiteral("(?m)^\\*+\\s+"));
    static const QRegularExpression linkLabelRe(QStringLiteral("\\[\\[[^\\]]+\\]\\[([^\\]]+)\\]\\]"));
    static const QRegularExpression linkBareRe(QStringLiteral("\\[\\[([^\\]]+)\\]\\]"));
    static const QRegularExpression inlineRe(QStringLiteral("(?<!\\w)[*/=_~+]([^\\n*/=_~+]+)[*/=_~+](?!\\w)"));
    s.remove(directiveRe);
    s.remove(headingRe);
    s.replace(linkLabelRe, QStringLiteral("\\1"));
    s.replace(linkBareRe, QStringLiteral("\\1"));
    s.replace(inlineRe, QStringLiteral("\\1"));
  } else if (ext == QStringLiteral("adoc")) {
    static const QRegularExpression commentRe(QStringLiteral("(?m)^//[^\\n]*\\n?"));
    static const QRegularExpression attrRe(QStringLiteral("(?m)^:[a-zA-Z0-9_-]+:[^\\n]*\\n?"));
    static const QRegularExpression headingRe(QStringLiteral("(?m)^=+\\s+"));
    static const QRegularExpression linkRe(QStringLiteral("(?:https?://[^\\s\\[]+|link:[^\\[]+)\\[([^\\]]*)\\]"));
    static const QRegularExpression inlineRe(QStringLiteral("(?<!\\w)[*_`#]+([^\\n*_`#]+)[*_`#]+(?!\\w)"));
    s.remove(commentRe);
    s.remove(attrRe);
    s.remove(headingRe);
    s.replace(linkRe, QStringLiteral("\\1"));
    s.replace(inlineRe, QStringLiteral("\\1"));
  } else {
    // reStructuredText (.rst)
    static const QRegularExpression directiveRe(QStringLiteral("(?m)^\\.\\.\\s+[^\\n]*\\n?"));
    static const QRegularExpression underlineRe(QStringLiteral("(?m)^[=\\-~^\"`#*+]{3,}\\s*$\\n?"));
    static const QRegularExpression linkRe(QStringLiteral("`([^`<]+?)\\s*<[^>]+>`_"));
    static const QRegularExpression codeRe(QStringLiteral("``([^`]+)``"));
    static const QRegularExpression boldRe(QStringLiteral("\\*\\*([^*]+)\\*\\*"));
    static const QRegularExpression italicRe(QStringLiteral("\\*([^*\\n]+)\\*"));
    s.remove(directiveRe);
    s.remove(underlineRe);
    s.replace(linkRe, QStringLiteral("\\1"));
    s.replace(codeRe, QStringLiteral("\\1"));
    s.replace(boldRe, QStringLiteral("\\1"));
    s.replace(italicRe, QStringLiteral("\\1"));
  }

  static const QRegularExpression multiBlankRe(QStringLiteral("\\n{3,}"));
  s.replace(multiBlankRe, QStringLiteral("\n\n"));
  return s.trimmed() + QLatin1Char('\n');
}

} // namespace document

} // namespace FFChan
