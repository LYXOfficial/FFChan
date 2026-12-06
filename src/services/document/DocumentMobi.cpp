// Kindle / Mobipocket (.mobi .azw .azw3) reader.
//
// The container is a PalmDB record database with optional PalmDOC/HUFF-CDIC
// compression and, for AZW3, a KF8 layer (FDST + skeleton/fragment indices).
// Reimplementing that is ~1500 lines of binary parsing, so the parsing itself is
// delegated to the vendored libmobi (see third_party/libmobi/README.md); this
// file is only the bridge into FFChan's document pipeline.
//
// Contract: produce the same HTML + plain text pair as extractEpubToHtmlAndText()
// so preview, PDF/OFD/image export, the HTML->Word bridge and the task queue all
// keep working unchanged. DRM-encrypted input is rejected — libmobi's encryption
// module is deliberately not vendored.
#include "core/Localization.h"
#include "services/document/DocumentInternals.h"

#include <QByteArray>
#include <QFile>
#include <QRegularExpression>
#include <QString>
#include <QTextDocument>

#include <cstdio>
#include <memory>

#include "mobi.h"

namespace FFChan {
namespace document {

namespace {

constexpr int kMaxMarkupParts = 5000;
constexpr int kMaxInlineImages = 50;
constexpr qint64 kMaxInlineImageBytes = 2LL * 1024 * 1024;
// EPUB caps per-image size and count only; a Kindle book can carry many more
// large scans, so also bound the aggregate we base64-inline into one HTML string.
constexpr qint64 kMaxInlineTotalBytes = 32LL * 1024 * 1024;

// libmobi only accepts a FILE*. On Windows the CRT's narrow fopen() uses the ANSI
// code page, which breaks non-ASCII book paths (the same reason ZipMini avoids
// miniz's stdio API), so open the wide path explicitly.
FILE *openMobiFile(const QString &path) {
#ifdef Q_OS_WIN
  return _wfopen(reinterpret_cast<const wchar_t *>(path.utf16()), L"rb");
#else
  return std::fopen(QFile::encodeName(path).constData(), "rb");
#endif
}

QString partText(const MOBIPart *part, qint64 maxBytes) {
  if (part == nullptr || part->data == nullptr || part->size == 0) {
    return QString();
  }
  const qint64 len = qMin<qint64>(static_cast<qint64>(part->size), maxBytes);
  if (len <= 0) {
    return QString();
  }
  return QString::fromUtf8(reinterpret_cast<const char *>(part->data), len);
}

bool isImagePart(const MOBIFiletype type) { return type == T_JPG || type == T_GIF || type == T_PNG || type == T_BMP; }

void setError(QString *errorOut, const QString &text) {
  if (errorOut != nullptr) {
    *errorOut = text;
  }
}

} // namespace

QString mobiDrmBlockedMessage() {
  return localizeText(QStringLiteral("该文件受 Kindle DRM 保护，无法读取内容；请改用无 DRM 的副本或 EPUB 版本"));
}

bool probeMobiEncryption(const QString &mobiPath, bool &encryptedOut) {
  encryptedOut = false;
  QFile file(mobiPath);
  if (!file.open(QIODevice::ReadOnly)) {
    return false;
  }
  // PalmDB header (78 bytes) is followed by 8-byte record entries; record 0 holds the
  // PalmDOC header whose two-byte encryption type sits at offset 12 ("MOBI" at 16).
  const QByteArray pdb = file.read(0x4E);
  if (pdb.size() < 0x4E) {
    return false;
  }
  // Keep every operand unsigned: quint8 promotes to int, and shifting a signed operand is both
  // flagged by clang-tidy and a sign-extension hazard for the high byte of the big-endian word.
  const auto readU16 = [](const QByteArray &buf, int offset) {
    const unsigned hi = static_cast<quint8>(buf[offset]);
    const unsigned lo = static_cast<quint8>(buf[offset + 1]);
    return static_cast<quint16>((hi << 8U) | lo);
  };
  const auto readU32 = [](const QByteArray &buf, int offset) {
    const auto b0 = static_cast<quint32>(static_cast<quint8>(buf[offset]));
    const auto b1 = static_cast<quint32>(static_cast<quint8>(buf[offset + 1]));
    const auto b2 = static_cast<quint32>(static_cast<quint8>(buf[offset + 2]));
    const auto b3 = static_cast<quint32>(static_cast<quint8>(buf[offset + 3]));
    return (b0 << 24U) | (b1 << 16U) | (b2 << 8U) | b3;
  };
  if (readU16(pdb, 0x4C) == 0) {
    return false;
  }
  const QByteArray firstRecord = file.read(8);
  if (firstRecord.size() < 8) {
    return false;
  }
  const quint32 record0Offset = readU32(firstRecord, 0);
  if (!file.seek(record0Offset)) {
    return false;
  }
  const QByteArray record0 = file.read(20);
  if (record0.size() < 20 || record0.mid(16, 4) != QByteArrayLiteral("MOBI")) {
    return false;
  }
  encryptedOut = readU16(record0, 12) != 0;
  return true;
}

MobiReadResult extractMobiToHtmlAndText(const QString &mobiPath, QString &htmlOut, QString &plainOut,
                                        bool includeImages, QString *errorOut) {
  htmlOut.clear();
  plainOut.clear();
  if (errorOut != nullptr) {
    errorOut->clear();
  }

  FILE *fp = openMobiFile(mobiPath);
  if (fp == nullptr) {
    setError(errorOut, localizeText(QStringLiteral("无法打开该电子书文件")));
    return MobiReadResult::Corrupt;
  }

  std::unique_ptr<MOBIData, void (*)(MOBIData *)> m(mobi_init(), &mobi_free);
  if (!m) {
    std::fclose(fp);
    setError(errorOut,
             localizeText(QStringLiteral("无法解析 MOBI/AZW 文档（文件可能已损坏、被截断或不是 Kindle 电子书）")));
    return MobiReadResult::Corrupt;
  }

  MOBI_RET ret = mobi_load_file(m.get(), fp);
  std::fclose(fp);
  if (ret != MOBI_SUCCESS) {
    setError(errorOut,
             localizeText(QStringLiteral("无法解析 MOBI/AZW 文档（文件可能已损坏、被截断或不是 Kindle 电子书）")));
    return MobiReadResult::Corrupt;
  }

  if (mobi_is_encrypted(m.get())) {
    setError(errorOut, mobiDrmBlockedMessage());
    return MobiReadResult::Encrypted;
  }

  // PalmDOC header carries the uncompressed text length, so the native-parser
  // budget can be enforced before libmobi decompresses anything.
  const qint64 textBytes = (m->rh != nullptr) ? static_cast<qint64>(m->rh->text_length) : 0;
  if (textBytes > kMaxTextInputBytes) {
    setError(errorOut, localizeText(QStringLiteral("文档内容过大（解压后约 %1 MB，内置解析上限 %2 MB）"))
                           .arg(textBytes / (1024 * 1024))
                           .arg(kMaxTextInputBytes / (1024 * 1024)));
    return MobiReadResult::TooLarge;
  }

  std::unique_ptr<MOBIRawml, void (*)(MOBIRawml *)> rawml(mobi_init_rawml(m.get()), &mobi_free_rawml);
  if (!rawml) {
    setError(errorOut,
             localizeText(QStringLiteral("无法解析 MOBI/AZW 文档（文件可能已损坏、被截断或不是 Kindle 电子书）")));
    return MobiReadResult::Corrupt;
  }

  // reconstruct=true rewrites recindex="…" (KF7) and kindle:embed:/kindle:flow:
  // (KF8) into stable "resourceNNNNN.ext" names, which is what lets the image
  // inlining below stay a simple token replacement.
  ret = mobi_parse_rawml(rawml.get(), m.get());
  if (ret == MOBI_FILE_ENCRYPTED) {
    setError(errorOut, mobiDrmBlockedMessage());
    return MobiReadResult::Encrypted;
  }
  if (ret != MOBI_SUCCESS) {
    setError(errorOut,
             localizeText(QStringLiteral("无法解析 MOBI/AZW 文档（文件可能已损坏、被截断或不是 Kindle 电子书）")));
    return MobiReadResult::Corrupt;
  }

  // Kindle books carry their stylesheets as separate flows/resources; fold them
  // into one <style> block exactly like the EPUB reader does.
  QString combinedCss = QStringLiteral("body{font-family:sans-serif;line-height:1.65;padding:20px;}"
                                       "img{max-width:100%;height:auto;}h1,h2,h3{margin:12px 0 6px;}"
                                       "p{margin:6px 0;}");
  constexpr qint64 kMaxCssBytes = 256 * 1024;
  for (const MOBIPart *part = rawml->flow; part != nullptr; part = part->next) {
    if (part->type == T_CSS) {
      const QString css = partText(part, kMaxCssBytes);
      if (!css.isEmpty()) {
        combinedCss += QLatin1Char('\n') + css;
      }
    }
  }
  for (const MOBIPart *part = rawml->resources; part != nullptr; part = part->next) {
    if (part->type == T_CSS) {
      const QString css = partText(part, kMaxCssBytes);
      if (!css.isEmpty()) {
        combinedCss += QLatin1Char('\n') + css;
      }
    }
  }

  static const QRegularExpression bodyRe(QStringLiteral("<body[^>]*>([\\s\\S]*?)</body>"),
                                         QRegularExpression::CaseInsensitiveOption);

  QString combinedBody;
  QStringList plainParts;
  int partCount = 0;
  for (const MOBIPart *part = rawml->markup; part != nullptr; part = part->next) {
    if (part->type != T_HTML) {
      continue;
    }
    if (++partCount > kMaxMarkupParts) {
      break;
    }
    const QString chapter = partText(part, kMaxTextInputBytes);
    if (chapter.isEmpty()) {
      continue;
    }
    const QRegularExpressionMatch match = bodyRe.match(chapter);
    QString body = match.hasMatch() ? match.captured(1) : chapter;
    body = sanitizeHtmlFragment(body);
    if (body.trimmed().isEmpty()) {
      continue;
    }

    // Plain text first: QTextDocument must not see the base64 image payloads.
    QTextDocument doc;
    doc.setHtml(body);
    QString plain = doc.toPlainText().trimmed();
    plain.remove(QChar(0xFFFC));
    if (!plain.isEmpty()) {
      plainParts << plain;
    }
    combinedBody += body + QStringLiteral("<hr/>");
  }

  if (combinedBody.isEmpty()) {
    setError(errorOut, localizeText(QStringLiteral("该 Kindle 电子书没有可提取的正文（可能是 Print Replica 版式书）")));
    return MobiReadResult::Unsupported;
  }

  if (includeImages) {
    int inlined = 0;
    qint64 inlinedBytes = 0;
    for (const MOBIPart *part = rawml->resources; part != nullptr; part = part->next) {
      if (inlined >= kMaxInlineImages || inlinedBytes >= kMaxInlineTotalBytes) {
        break;
      }
      if (!isImagePart(part->type) || part->data == nullptr) {
        continue;
      }
      if (part->size == 0 || static_cast<qint64>(part->size) > kMaxInlineImageBytes) {
        continue;
      }
      const MOBIFileMeta meta = mobi_get_filemeta_by_type(part->type);
      const QString token =
          QStringLiteral("resource%1.%2")
              .arg(QString::number(static_cast<qulonglong>(part->uid)).rightJustified(5, QLatin1Char('0')),
                   QString::fromLatin1(meta.extension));
      if (!combinedBody.contains(token)) {
        continue;
      }
      const QByteArray raw(reinterpret_cast<const char *>(part->data), static_cast<int>(part->size));
      const QString dataUri = QStringLiteral("data:%1;base64,%2")
                                  .arg(QString::fromLatin1(meta.mime_type), QString::fromLatin1(raw.toBase64()));
      combinedBody.replace(token, dataUri);
      ++inlined;
      inlinedBytes += static_cast<qint64>(part->size);
    }
  }

  plainOut = plainParts.join(QStringLiteral("\n\n"));
  if (!plainOut.isEmpty()) {
    plainOut += QLatin1Char('\n');
  }
  htmlOut = QStringLiteral(
                "<!DOCTYPE html><html><head><meta charset=\"utf-8\"><style>%1</style></head><body>%2</body></html>")
                .arg(combinedCss, combinedBody);
  return MobiReadResult::Ok;
}

} // namespace document
} // namespace FFChan
