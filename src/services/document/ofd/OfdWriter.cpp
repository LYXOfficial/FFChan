#include "services/document/ofd/OfdWriter.h"

#include "core/Localization.h"
#include "core/ZipMini.h"
#include "services/document/DocumentInternals.h"

#include <QAbstractTextDocumentLayout>
#include <QBuffer>
#include <QDate>
#include <QDir>
#include <QFileInfo>
#include <QPainter>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextFragment>
#include <QTextLayout>
#include <QTextLine>
#include <QUuid>
#include <memory>

#ifdef FFCHAN_HAS_QT_PDF
#include <QPdfDocument>
#endif

namespace FFChan {
namespace document {
namespace ofd {

namespace {

QString buildOfdRootXml(const OfdDocInfo &info) {
  const QString docId = info.docId.isEmpty() ? QUuid::createUuid().toString(QUuid::Id128) : info.docId;
  const QString creator = info.creator.isEmpty() ? QStringLiteral("FFChan") : info.creator;
  const QString dateStr = info.creationDate.isEmpty() ? QDate::currentDate().toString(Qt::ISODate) : info.creationDate;
  QString extra;
  if (!info.title.isEmpty())
    extra += QStringLiteral("<ofd:Title>%1</ofd:Title>").arg(xmlEscapeText(info.title));
  if (!info.author.isEmpty())
    extra += QStringLiteral("<ofd:Author>%1</ofd:Author>").arg(xmlEscapeText(info.author));
  return QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
                        "<ofd:OFD xmlns:ofd=\"http://www.ofdspec.org/2016\" Version=\"1.0\" DocType=\"OFD\">"
                        "<ofd:DocBody>"
                        "<ofd:DocInfo>"
                        "<ofd:DocID>%1</ofd:DocID>"
                        "<ofd:Creator>%2</ofd:Creator>"
                        "<ofd:CreatorVersion>1.0</ofd:CreatorVersion>"
                        "<ofd:CreationDate>%3</ofd:CreationDate>"
                        "%4"
                        "</ofd:DocInfo>"
                        "<ofd:DocRoot>Doc_0/Document.xml</ofd:DocRoot>"
                        "</ofd:DocBody>"
                        "</ofd:OFD>")
      .arg(xmlEscapeText(docId), xmlEscapeText(creator), xmlEscapeText(dateStr), extra);
}

QString buildDocumentXml(int maxUnitId, const QSizeF &defaultSizeMm, bool hasPublicRes, bool hasDocRes,
                         const QString &pageRefsXml) {
  QString common = QStringLiteral("<ofd:CommonData>"
                                  "<ofd:MaxUnitID>%1</ofd:MaxUnitID>"
                                  "<ofd:PageArea><ofd:PhysicalBox>0 0 %2 %3</ofd:PhysicalBox></ofd:PageArea>")
                       .arg(maxUnitId)
                       .arg(defaultSizeMm.width(), 0, 'f', 3)
                       .arg(defaultSizeMm.height(), 0, 'f', 3);
  if (hasPublicRes)
    common += QStringLiteral("<ofd:PublicRes>PublicRes.xml</ofd:PublicRes>");
  if (hasDocRes)
    common += QStringLiteral("<ofd:DocumentRes>DocumentRes.xml</ofd:DocumentRes>");
  common += QStringLiteral("</ofd:CommonData>");
  return QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
                        "<ofd:Document xmlns:ofd=\"http://www.ofdspec.org/2016\">"
                        "%1"
                        "<ofd:Pages>%2</ofd:Pages>"
                        "</ofd:Document>")
      .arg(common, pageRefsXml);
}

struct FontKey {
  QString family;
  bool bold = false;
  bool italic = false;

  bool operator<(const FontKey &o) const {
    if (family != o.family)
      return family < o.family;
    if (bold != o.bold)
      return bold < o.bold;
    return italic < o.italic;
  }
};

} // namespace

bool writeImagesToOfd(const QList<QPair<QSizeF, QImage>> &pages, const OfdDocInfo &info, const QString &outOfdPath,
                      QString &errorOut) {
  if (pages.isEmpty()) {
    errorOut = localizeText(QStringLiteral("没有可写入 OFD 的页面"));
    return false;
  }

  QMap<QString, QByteArray> files;
  files.insert(QStringLiteral("OFD.xml"), buildOfdRootXml(info).toUtf8());
  files.insert(QStringLiteral("Doc_0/PublicRes.xml"),
               QByteArrayLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
                                 "<ofd:Res xmlns:ofd=\"http://www.ofdspec.org/2016\" BaseLoc=\"Res\">"
                                 "<ofd:ColorSpaces>"
                                 "<ofd:ColorSpace ID=\"1\" Type=\"RGB\" BitsPerComponent=\"8\"/>"
                                 "</ofd:ColorSpaces>"
                                 "</ofd:Res>"));

  QString multiMediasXml;
  QString pageRefsXml;
  int nextId = 10;

  for (int i = 0; i < pages.size(); ++i) {
    const QSizeF mm = pages.at(i).first;
    const QImage &img = pages.at(i).second;
    if (img.isNull())
      continue;

    QByteArray pngBytes;
    QBuffer buf(&pngBytes);
    buf.open(QIODevice::WriteOnly);
    if (!img.save(&buf, "PNG")) {
      errorOut = localizeText(QStringLiteral("OFD 页面图像 PNG 编码失败"));
      return false;
    }
    buf.close();

    const int mmId = nextId++;
    const int pageId = nextId++;
    const int layerId = nextId++;
    const int imgObjId = nextId++;

    const QString mediaName = QStringLiteral("page_%1.png").arg(i + 1);
    files.insert(QStringLiteral("Doc_0/Res/%1").arg(mediaName), pngBytes);
    multiMediasXml += QStringLiteral("<ofd:MultiMedia ID=\"%1\" Type=\"Image\" Format=\"PNG\">"
                                     "<ofd:MediaFile>%2</ofd:MediaFile></ofd:MultiMedia>")
                          .arg(mmId)
                          .arg(mediaName);

    const QString wStr = QString::number(qMax(1.0, mm.width()), 'f', 3);
    const QString hStr = QString::number(qMax(1.0, mm.height()), 'f', 3);
    const QString contentXml =
        QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
                       "<ofd:Page xmlns:ofd=\"http://www.ofdspec.org/2016\">"
                       "<ofd:Area><ofd:PhysicalBox>0 0 %1 %2</ofd:PhysicalBox></ofd:Area>"
                       "<ofd:Content><ofd:Layer ID=\"%3\">"
                       "<ofd:ImageObject ID=\"%4\" Boundary=\"0 0 %1 %2\" CTM=\"%1 0 0 %2 0 0\" ResourceID=\"%5\"/>"
                       "</ofd:Layer></ofd:Content>"
                       "</ofd:Page>")
            .arg(wStr, hStr)
            .arg(layerId)
            .arg(imgObjId)
            .arg(mmId);
    const QString relPageLoc = QStringLiteral("Pages/Page_%1/Content.xml").arg(i);
    files.insert(QStringLiteral("Doc_0/%1").arg(relPageLoc), contentXml.toUtf8());
    pageRefsXml += QStringLiteral("<ofd:Page ID=\"%1\" BaseLoc=\"%2\"/>").arg(pageId).arg(relPageLoc);
  }

  if (pageRefsXml.isEmpty()) {
    errorOut = localizeText(QStringLiteral("OFD 页面生成为空"));
    return false;
  }

  files.insert(QStringLiteral("Doc_0/DocumentRes.xml"),
               QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
                              "<ofd:Res xmlns:ofd=\"http://www.ofdspec.org/2016\" BaseLoc=\"Res\">"
                              "<ofd:MultiMedias>%1</ofd:MultiMedias>"
                              "</ofd:Res>")
                   .arg(multiMediasXml)
                   .toUtf8());
  files.insert(QStringLiteral("Doc_0/Document.xml"),
               buildDocumentXml(nextId, pages.first().first, true, true, pageRefsXml).toUtf8());

  if (!ZipMini::writeAllEntries(outOfdPath, files)) {
    errorOut = localizeText(QStringLiteral("无法写入 OFD 压缩包: %1")).arg(outOfdPath);
    return false;
  }
  return true;
}

bool writePdfToOfd(const QString &pdfPath, const QString &outOfdPath, QString &errorOut) {
  QList<QPair<QSizeF, QImage>> pages;
  const int safeDpi = 200;

#ifdef FFCHAN_HAS_QT_PDF
  QPdfDocument pdf;
  const QPdfDocument::Error err = pdf.load(pdfPath);
  if (err == QPdfDocument::Error::IncorrectPassword || err == QPdfDocument::Error::UnsupportedSecurityScheme) {
    errorOut = localizeText(QStringLiteral(
        "该 PDF 已加密或受权限保护，无法读取内容；请先用 PDF 阅读器解除保护并「另存为」无密码文件后重试"));
    return false;
  }
  if (err == QPdfDocument::Error::None && pdf.pageCount() > 0) {
    const int count = pdf.pageCount();
    const double scale = safeDpi / 72.0;
    qint64 estimatedPixels = 0;
    for (int i = 0; i < count; ++i) {
      const QSizeF ptSize = pdf.pagePointSize(i);
      const qint64 w = qMax<qint64>(1, qRound(ptSize.width() * scale));
      const qint64 h = qMax<qint64>(1, qRound(ptSize.height() * scale));
      estimatedPixels += w * h;
    }
    if (estimatedPixels > kMaxStitchPixels) {
      errorOut =
          localizeText(QStringLiteral("PDF 页面总像素超出导出上限（约 1 亿像素），请降低 DPI、减少页数或分批导出"));
      return false;
    }
    for (int i = 0; i < count; ++i) {
      const QSizeF ptSize = pdf.pagePointSize(i);
      const QSize pxSize(qMax(1, qRound(ptSize.width() * scale)), qMax(1, qRound(ptSize.height() * scale)));
      QImage rendered = pdf.render(i, pxSize);
      if (rendered.isNull())
        continue;
      QImage pageImg(rendered.size(), QImage::Format_RGB32);
      pageImg.fill(Qt::white);
      QPainter p(&pageImg);
      p.drawImage(0, 0, rendered);
      p.end();
      const QSizeF mmSize(qMax(1.0, ptSize.width() * kPtToMm), qMax(1.0, ptSize.height() * kPtToMm));
      pages << qMakePair(mmSize, pageImg);
    }
  }
#endif

  if (pages.isEmpty()) {
    const QString pdftoppm = QStandardPaths::findExecutable(QStringLiteral("pdftoppm"));
    if (!pdftoppm.isEmpty()) {
      QTemporaryDir tmpDir;
      if (tmpDir.isValid()) {
        const QString prefix = QDir(tmpDir.path()).filePath(QStringLiteral("page"));
        QProcess proc;
        proc.start(pdftoppm, QStringList() << QStringLiteral("-png") << QStringLiteral("-r") << QString::number(safeDpi)
                                           << pdfPath << prefix);
        if (proc.waitForStarted(10000) && proc.waitForFinished(45000) && proc.exitCode() == 0) {
          const QStringList files =
              QDir(tmpDir.path()).entryList(QStringList() << QStringLiteral("page-*.png"), QDir::Files, QDir::Name);
          qint64 totalPixels = 0;
          for (const QString &fn : files) {
            QImage img(QDir(tmpDir.path()).filePath(fn));
            if (img.isNull())
              continue;
            totalPixels += static_cast<qint64>(img.width()) * img.height();
            if (totalPixels > kMaxStitchPixels) {
              errorOut = localizeText(
                  QStringLiteral("PDF 页面总像素超出导出上限（约 1 亿像素），请降低 DPI、减少页数或分批导出"));
              return false;
            }
            const QSizeF mmSize(qMax(1.0, img.width() * 25.4 / safeDpi), qMax(1.0, img.height() * 25.4 / safeDpi));
            pages << qMakePair(mmSize, img);
          }
        }
      }
    }
  }

  if (pages.isEmpty()) {
    errorOut = localizeText(QStringLiteral("无法读取 PDF 以生成 OFD"));
    return false;
  }

  OfdDocInfo info;
  info.title = QFileInfo(pdfPath).completeBaseName();
  return writeImagesToOfd(pages, info, outOfdPath, errorOut);
}

bool writeTextDocToOfd(const QTextDocument &doc, const QString &title, const QString &outOfdPath, QString &errorOut) {
  constexpr double kPageW = 210.0;
  constexpr double kPageH = 297.0;
  constexpr double kMargin = 16.0;
  const double contentW_mm = kPageW - 2.0 * kMargin;
  const double contentH_mm = kPageH - 2.0 * kMargin;
  const double contentW_pt = contentW_mm * kMmToPt;

  std::unique_ptr<QTextDocument> cloned(doc.clone());
  cloned->setDocumentMargin(0.0);
  cloned->setTextWidth(contentW_pt);
  if (cloned->documentLayout())
    (void)cloned->documentLayout()->documentSize();

  QMap<FontKey, int> fontIds;
  QString fontsXml;
  int nextId = 10;
  auto ensureFontId = [&](const QFont &f) -> int {
    const QString fam = f.family().isEmpty() ? QStringLiteral("Noto Sans CJK SC") : f.family();
    const FontKey key{fam, f.bold(), f.italic()};
    auto it = fontIds.constFind(key);
    if (it != fontIds.cend())
      return it.value();
    const int id = nextId++;
    fontIds.insert(key, id);
    fontsXml += QStringLiteral("<ofd:Font ID=\"%1\" FontName=\"%2\" FamilyName=\"%2\" Bold=\"%3\" Italic=\"%4\"/>")
                    .arg(id)
                    .arg(xmlEscapeText(fam))
                    .arg(f.bold() ? QStringLiteral("true") : QStringLiteral("false"))
                    .arg(f.italic() ? QStringLiteral("true") : QStringLiteral("false"));
    return id;
  };

  QStringList pageBodies;
  pageBodies << QString();
  double curY_mm = kMargin;

  auto flushNewPage = [&]() {
    pageBodies << QString();
    curY_mm = kMargin;
  };

  for (QTextBlock block = cloned->begin(); block.isValid(); block = block.next()) {
    if (isConversionAborted()) {
      errorOut = localizeText(QStringLiteral("转换已取消或超时"));
      return false;
    }
    const QTextLayout *layout = block.layout();
    const QString blockText = block.text();
    const int lineCount = layout ? layout->lineCount() : 0;
    if (lineCount == 0) {
      curY_mm += 4.5;
      if (curY_mm > kMargin + contentH_mm)
        flushNewPage();
      continue;
    }

    // Map character offsets to fragments for font/color styling
    struct FragSpan {
      int start = 0;
      int len = 0;
      QTextCharFormat fmt;
    };
    QList<FragSpan> spans;
    for (QTextBlock::iterator it = block.begin(); !it.atEnd(); ++it) {
      const QTextFragment frag = it.fragment();
      if (frag.isValid()) {
        spans << FragSpan{frag.position() - block.position(), frag.length(), frag.charFormat()};
      }
    }

    for (int li = 0; li < lineCount; ++li) {
      const QTextLine line = layout->lineAt(li);
      const double lineH_mm = qMax(3.8, line.height() * kPtToMm);
      const double ascent_mm = qMax(2.8, line.ascent() * kPtToMm);
      if (curY_mm + lineH_mm > kMargin + contentH_mm && !pageBodies.last().isEmpty()) {
        flushNewPage();
      }

      const int lineStart = line.textStart();
      const int lineEnd = lineStart + line.textLength();
      double curX_mm = kMargin + line.x() * kPtToMm;

      auto emitSegment = [&](const QString &segText, const QTextCharFormat &cf) {
        if (segText.isEmpty())
          return;
        QFont f = cf.font();
        const double ptSize = (f.pointSizeF() > 0.0) ? f.pointSizeF() : 10.5;
        const double mmSize = qBound(2.0, ptSize * kPtToMm, 36.0);
        const int fontId = ensureFontId(f);
        const QFontMetricsF fm(f);
        const double segW_mm = qMax(1.0, fm.horizontalAdvance(segText) * kPtToMm);
        const QColor fg = (cf.foreground().style() != Qt::NoBrush) ? cf.foreground().color() : QColor(Qt::black);
        const int objId = nextId++;

        pageBodies.last() +=
            QStringLiteral("<ofd:TextObject ID=\"%1\" Boundary=\"%2 %3 %4 %5\" Font=\"%6\" Size=\"%7\" Weight=\"%8\" "
                           "Italic=\"%9\">"
                           "<ofd:FillColor Value=\"%10 %11 %12\"/>"
                           "<ofd:TextCode X=\"0\" Y=\"%13\">%14</ofd:TextCode>"
                           "</ofd:TextObject>")
                .arg(objId)
                .arg(curX_mm, 0, 'f', 3)
                .arg(curY_mm, 0, 'f', 3)
                .arg(segW_mm, 0, 'f', 3)
                .arg(lineH_mm, 0, 'f', 3)
                .arg(fontId)
                .arg(mmSize, 0, 'f', 3)
                .arg(f.bold() ? 700 : 400)
                .arg(f.italic() ? QStringLiteral("true") : QStringLiteral("false"))
                .arg(fg.red())
                .arg(fg.green())
                .arg(fg.blue())
                .arg(ascent_mm, 0, 'f', 3)
                .arg(xmlEscapeText(segText));
        curX_mm += segW_mm;
      };

      if (spans.isEmpty()) {
        emitSegment(blockText.mid(lineStart, line.textLength()), block.charFormat());
      } else {
        for (const FragSpan &sp : spans) {
          const int s = qMax(lineStart, sp.start);
          const int e = qMin(lineEnd, sp.start + sp.len);
          if (e > s)
            emitSegment(blockText.mid(s, e - s), sp.fmt);
        }
      }
      curY_mm += lineH_mm * 1.12;
    }
    curY_mm += 1.6;
  }

  if (fontsXml.isEmpty()) {
    fontsXml = QStringLiteral("<ofd:Font ID=\"%1\" FontName=\"Noto Sans CJK SC\" FamilyName=\"Noto Sans CJK SC\"/>")
                   .arg(nextId++);
  }

  QMap<QString, QByteArray> files;
  OfdDocInfo info;
  info.title = title;
  files.insert(QStringLiteral("OFD.xml"), buildOfdRootXml(info).toUtf8());
  files.insert(QStringLiteral("Doc_0/PublicRes.xml"),
               QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
                              "<ofd:Res xmlns:ofd=\"http://www.ofdspec.org/2016\">"
                              "<ofd:ColorSpaces>"
                              "<ofd:ColorSpace ID=\"1\" Type=\"RGB\" BitsPerComponent=\"8\"/>"
                              "</ofd:ColorSpaces>"
                              "<ofd:Fonts>%1</ofd:Fonts>"
                              "</ofd:Res>")
                   .arg(fontsXml)
                   .toUtf8());

  QString pageRefsXml;
  for (int i = 0; i < pageBodies.size(); ++i) {
    const int pageId = nextId++;
    const int layerId = nextId++;
    const QString relPageLoc = QStringLiteral("Pages/Page_%1/Content.xml").arg(i);
    const QString contentXml = QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
                                              "<ofd:Page xmlns:ofd=\"http://www.ofdspec.org/2016\">"
                                              "<ofd:Area><ofd:PhysicalBox>0 0 210 297</ofd:PhysicalBox></ofd:Area>"
                                              "<ofd:Content><ofd:Layer ID=\"%1\">%2</ofd:Layer></ofd:Content>"
                                              "</ofd:Page>")
                                   .arg(layerId)
                                   .arg(pageBodies.at(i));
    files.insert(QStringLiteral("Doc_0/%1").arg(relPageLoc), contentXml.toUtf8());
    pageRefsXml += QStringLiteral("<ofd:Page ID=\"%1\" BaseLoc=\"%2\"/>").arg(pageId).arg(relPageLoc);
  }

  files.insert(QStringLiteral("Doc_0/Document.xml"),
               buildDocumentXml(nextId, QSizeF(kPageW, kPageH), true, false, pageRefsXml).toUtf8());

  if (!ZipMini::writeAllEntries(outOfdPath, files)) {
    errorOut = localizeText(QStringLiteral("无法写入 OFD 压缩包: %1")).arg(outOfdPath);
    return false;
  }
  return true;
}

} // namespace ofd
} // namespace document
} // namespace FFChan
