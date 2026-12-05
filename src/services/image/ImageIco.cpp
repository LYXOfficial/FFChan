#include "core/Localization.h"
#include "services/ImageService.h"

#include <QBuffer>
#include <QDataStream>
#include <QImage>
#include <QList>
#include <QPainter>
#include <QSaveFile>

namespace FFChan {

bool ImageService::writeIcoFile(const QImage &baseImage, const QString &outputPath, const QList<int> &sizes,
                                const QString &algo, QString *outError) const {
  auto fail = [outError](const QString &message) {
    if (outError)
      *outError = message;
    return false;
  };
  if (baseImage.isNull() || sizes.isEmpty()) {
    return fail(localizeText(QStringLiteral("ICO 源图像为空")));
  }

  QImage squareBase = baseImage;
  if (baseImage.width() != baseImage.height()) {
    const int side = qMax(baseImage.width(), baseImage.height());
    squareBase = QImage(side, side, QImage::Format_ARGB32);
    if (squareBase.isNull())
      return fail(localizeText(QStringLiteral("ICO 图像分配失败")));
    squareBase.fill(Qt::transparent);
    QPainter p(&squareBase);
    p.drawImage((side - baseImage.width()) / 2, (side - baseImage.height()) / 2, baseImage);
    p.end();
  }

  struct IconFrame {
    int size;
    QByteArray pngData;
  };
  QList<IconFrame> frames;

  for (int sz : sizes) {
    const int clamped = qBound(16, sz, 256);
    QImage scaled = scaleWithAlgorithm(squareBase, clamped, clamped, algo);
    if (scaled.isNull())
      return fail(localizeText(QStringLiteral("ICO 尺寸缩放失败")));
    QByteArray bytes;
    QBuffer buf(&bytes);
    if (!buf.open(QIODevice::WriteOnly))
      return fail(localizeText(QStringLiteral("ICO 编码缓冲创建失败")));
    if (!scaled.save(&buf, "PNG"))
      return fail(localizeText(QStringLiteral("ICO 帧 PNG 编码失败")));
    frames.append({clamped, bytes});
  }

  // QSaveFile writes to a hidden temp file in the same directory and only
  // replaces the target on commit(), so a crash/disk-full failure can never
  // truncate a pre-existing icon.
  QSaveFile file(outputPath);
  if (!file.open(QIODevice::WriteOnly)) {
    return fail(localizeText(QStringLiteral("无法写入 ICO 文件：%1")).arg(file.errorString()));
  }

  QDataStream out(&file);
  out.setByteOrder(QDataStream::LittleEndian);

  out << quint16(0) << quint16(1) << quint16(frames.size());

  quint32 offset = 6 + 16 * static_cast<quint32>(frames.size());
  for (const IconFrame &f : frames) {
    const quint8 dim = (f.size >= 256) ? 0 : static_cast<quint8>(f.size);
    out << dim << dim << quint8(0) << quint8(0) << quint16(1) << quint16(32) << quint32(f.pngData.size()) << offset;
    offset += static_cast<quint32>(f.pngData.size());
  }

  for (const IconFrame &f : frames) {
    if (out.writeRawData(f.pngData.constData(), f.pngData.size()) != f.pngData.size()) {
      file.cancelWriting();
      return fail(localizeText(QStringLiteral("ICO 数据写入失败（磁盘空间不足？）")));
    }
  }
  if (out.status() != QDataStream::Ok) {
    file.cancelWriting();
    return fail(localizeText(QStringLiteral("ICO 数据写入失败")));
  }
  if (!file.commit()) {
    return fail(localizeText(QStringLiteral("无法保存 ICO 文件：%1")).arg(file.errorString()));
  }
  return true;
}

} // namespace FFChan
