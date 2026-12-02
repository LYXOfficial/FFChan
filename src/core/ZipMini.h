#pragma once

#include <QByteArray>
#include <QDataStream>
#include <QFile>
#include <QMap>
#include <QString>
#include <zlib.h>

namespace FFChan {

/**
 * @brief Lightweight, zero-bloat, cross-platform ZIP reader/writer backed by standard ZLIB.
 *        Enables native OOXML (.docx/.pptx/.xlsx) and ODF (.odt/.ods/.odp) parsing & writing
 *        on Linux, Windows, and macOS without requiring LibreOffice.
 */
class ZipMini {
public:
  static bool readAllEntries(const QString &zipPath, QMap<QString, QByteArray> &outEntries) {
    QFile f(zipPath);
    if (!f.open(QIODevice::ReadOnly)) return false;
    const QByteArray raw = f.readAll();
    const int n = raw.size();
    if (n < 22) return false;

    auto u16 = [&](int off) -> quint16 {
      const unsigned lo = static_cast<quint8>(raw[off]);
      const unsigned hi = static_cast<quint8>(raw[off + 1]);
      return static_cast<quint16>(lo | (hi << 8u));
    };
    auto u32 = [&](int off) -> quint32 {
      const quint32 b0 = static_cast<quint8>(raw[off]);
      const quint32 b1 = static_cast<quint8>(raw[off + 1]);
      const quint32 b2 = static_cast<quint8>(raw[off + 2]);
      const quint32 b3 = static_cast<quint8>(raw[off + 3]);
      return b0 | (b1 << 8u) | (b2 << 16u) | (b3 << 24u);
    };

    // Locate End of Central Directory (0x06054b50)
    int eocd = -1;
    const int minPos = qMax(0, n - 65557);
    for (int i = n - 22; i >= minPos; --i) {
      if (u32(i) == 0x06054b50u) {
        eocd = i;
        break;
      }
    }
    if (eocd < 0) return false;

    const quint16 entryCount = u16(eocd + 10);
    const quint32 cdOffset = u32(eocd + 16);
    int pos = static_cast<int>(cdOffset);

    for (int i = 0; i < entryCount && pos + 46 <= n; ++i) {
      if (u32(pos) != 0x02014b50u) break;
      const quint16 method = u16(pos + 10);
      const quint32 compSize = u32(pos + 20);
      const quint32 uncompSize = u32(pos + 24);
      const quint16 nameLen = u16(pos + 28);
      const quint16 extraLen = u16(pos + 30);
      const quint16 commentLen = u16(pos + 32);
      const quint32 localOff = u32(pos + 42);

      if (pos + 46 + nameLen > n) break;
      const QString name = QString::fromUtf8(raw.constData() + pos + 46, nameLen);
      pos += 46 + nameLen + extraLen + commentLen;

      if (name.endsWith('/')) continue;
      if (static_cast<int>(localOff) + 30 > n || u32(localOff) != 0x04034b50u) continue;
      const quint16 lNameLen = u16(localOff + 26);
      const quint16 lExtraLen = u16(localOff + 28);
      const int dataOff = static_cast<int>(localOff) + 30 + lNameLen + lExtraLen;
      if (dataOff + static_cast<int>(compSize) > n) continue;

      if (method == 0) {
        outEntries.insert(name, raw.mid(dataOff, compSize));
      } else if (method == 8) {
        QByteArray out(static_cast<int>(uncompSize), Qt::Uninitialized);
        z_stream zs{};
        zs.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(raw.constData() + dataOff));
        zs.avail_in = compSize;
        zs.next_out = reinterpret_cast<Bytef *>(out.data());
        zs.avail_out = uncompSize;
        if (inflateInit2(&zs, -MAX_WBITS) == Z_OK) {
          const int ret = inflate(&zs, Z_FINISH);
          inflateEnd(&zs);
          if (ret == Z_STREAM_END || ret == Z_OK) {
            outEntries.insert(name, out);
          }
        }
      }
    }
    return !outEntries.isEmpty();
  }

  static bool writeAllEntries(const QString &zipPath, const QMap<QString, QByteArray> &entries) {
    QFile f(zipPath);
    if (!f.open(QIODevice::WriteOnly)) return false;

    QDataStream out(&f);
    out.setByteOrder(QDataStream::LittleEndian);

    struct CdRec {
      QByteArray name;
      quint32 crc;
      quint32 compSize;
      quint32 uncompSize;
      quint32 offset;
      quint16 method;
    };
    QVector<CdRec> cds;

    for (auto it = entries.cbegin(); it != entries.cend(); ++it) {
      const QByteArray nameBytes = it.key().toUtf8();
      const QByteArray &plain = it.value();
      const quint32 crc = static_cast<quint32>(
          crc32(0L, reinterpret_cast<const Bytef *>(plain.constData()), static_cast<uInt>(plain.size())));

      // Deflate raw stream
      QByteArray comp;
      quint16 method = 0;
      uLongf destLen = compressBound(static_cast<uLong>(plain.size()));
      comp.resize(static_cast<int>(destLen));
      z_stream zs{};
      if (deflateInit2(&zs, Z_DEFAULT_COMPRESSION, Z_DEFLATED, -MAX_WBITS, 8, Z_DEFAULT_STRATEGY) == Z_OK) {
        zs.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(plain.data()));
        zs.avail_in = static_cast<uInt>(plain.size());
        zs.next_out = reinterpret_cast<Bytef *>(comp.data());
        zs.avail_out = static_cast<uInt>(comp.size());
        if (deflate(&zs, Z_FINISH) == Z_STREAM_END) {
          comp.resize(static_cast<int>(zs.total_out));
          method = 8;
        }
        deflateEnd(&zs);
      }
      const QByteArray &payload = (method == 8) ? comp : plain;
      const quint32 localOff = static_cast<quint32>(f.pos());

      // Local File Header
      out << quint32(0x04034b50u) << quint16(20) << quint16(0) << method
          << quint16(0) << quint16(0) << crc
          << quint32(payload.size()) << quint32(plain.size())
          << quint16(nameBytes.size()) << quint16(0);
      f.write(nameBytes);
      f.write(payload);

      cds.append({nameBytes, crc, static_cast<quint32>(payload.size()),
                  static_cast<quint32>(plain.size()), localOff, method});
    }

    const quint32 cdStart = static_cast<quint32>(f.pos());
    for (const CdRec &r : cds) {
      out << quint32(0x02014b50u) << quint16(20) << quint16(20) << quint16(0) << r.method
          << quint16(0) << quint16(0) << r.crc << r.compSize << r.uncompSize
          << quint16(r.name.size()) << quint16(0) << quint16(0)
          << quint16(0) << quint16(0) << quint32(0) << r.offset;
      f.write(r.name);
    }
    const quint32 cdSize = static_cast<quint32>(f.pos()) - cdStart;

    // EOCD
    out << quint32(0x06054b50u) << quint16(0) << quint16(0)
        << quint16(cds.size()) << quint16(cds.size())
        << cdSize << cdStart << quint16(0);
    f.close();
    return true;
  }
};

} // namespace FFChan
