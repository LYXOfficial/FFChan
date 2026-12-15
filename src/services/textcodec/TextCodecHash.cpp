#include "services/textcodec/TextCodecInternal.h"

#include <QCryptographicHash>
#include <QMessageAuthenticationCode>
#include <QStringList>

#include <zlib.h>

namespace FFChan::textcodec {
namespace {

struct AlgorithmSpec {
  const char *id;
  QCryptographicHash::Algorithm algorithm;
  int bits;
};

const AlgorithmSpec kDigests[] = {
    {"md4", QCryptographicHash::Md4, 128},
    {"md5", QCryptographicHash::Md5, 128},
    {"sha1", QCryptographicHash::Sha1, 160},
    {"sha224", QCryptographicHash::Sha224, 224},
    {"sha256", QCryptographicHash::Sha256, 256},
    {"sha384", QCryptographicHash::Sha384, 384},
    {"sha512", QCryptographicHash::Sha512, 512},
    {"sha3_256", QCryptographicHash::RealSha3_256, 256},
    {"sha3_512", QCryptographicHash::RealSha3_512, 512},
    {"blake2b256", QCryptographicHash::Blake2b_256, 256},
    {"blake2b512", QCryptographicHash::Blake2b_512, 512},
    {"blake2s256", QCryptographicHash::Blake2s_256, 256},
};

const AlgorithmSpec kHmacSpecs[] = {
    {"hmac_md5", QCryptographicHash::Md5, 128},
    {"hmac_sha1", QCryptographicHash::Sha1, 160},
    {"hmac_sha224", QCryptographicHash::Sha224, 224},
    {"hmac_sha256", QCryptographicHash::Sha256, 256},
    {"hmac_sha384", QCryptographicHash::Sha384, 384},
    {"hmac_sha512", QCryptographicHash::Sha512, 512},
};

HashRow makeRow(const QString &id, const QByteArray &digest, int bits, bool keyed) {
  HashRow row;
  row.id = id;
  row.hex = QString::fromLatin1(digest.toHex());
  row.base64 = QString::fromLatin1(digest.toBase64());
  row.bits = bits;
  row.keyed = keyed;
  return row;
}

QByteArray bigEndianBytes(quint32 value) {
  QByteArray bytes;
  bytes.reserve(4);
  for (int shift = 24; shift >= 0; shift -= 8)
    bytes.append(static_cast<char>((value >> static_cast<unsigned>(shift)) & 0xFF));
  return bytes;
}

quint32 crc32c(const QByteArray &bytes) {
  static quint32 table[256];
  static bool initialized = false;
  if (!initialized) {
    for (int i = 0; i < 256; ++i) {
      quint32 value = static_cast<quint32>(i);
      for (int bit = 0; bit < 8; ++bit)
        value = (value & 1) ? (0x82F63B78u ^ (value >> 1)) : (value >> 1);
      table[i] = value;
    }
    initialized = true;
  }
  quint32 crc = 0xFFFFFFFFu;
  for (const char raw : bytes)
    crc = table[(crc ^ static_cast<uchar>(raw)) & 0xFF] ^ (crc >> 8);
  return ~crc;
}

} // namespace

QVector<HashRow> computeHashes(const QByteArray &bytes, const QString &key) {
  QVector<HashRow> rows;
  rows.reserve(12 + (key.isEmpty() ? 0 : 6) + 3);
  for (const AlgorithmSpec &spec : kDigests) {
    const QByteArray digest = QCryptographicHash::hash(bytes, spec.algorithm);
    rows.append(makeRow(QString::fromLatin1(spec.id), digest, spec.bits, false));
  }

  uLong crc = crc32(0L, Z_NULL, 0);
  if (!bytes.isEmpty())
    crc = crc32(crc, reinterpret_cast<const Bytef *>(bytes.constData()), static_cast<uInt>(bytes.size()));
  rows.append(makeRow(QStringLiteral("crc32"), bigEndianBytes(static_cast<quint32>(crc)), 32, false));
  rows.append(makeRow(QStringLiteral("crc32c"), bigEndianBytes(crc32c(bytes)), 32, false));

  uLong adler = adler32(0L, Z_NULL, 0);
  if (!bytes.isEmpty())
    adler = adler32(adler, reinterpret_cast<const Bytef *>(bytes.constData()), static_cast<uInt>(bytes.size()));
  rows.append(makeRow(QStringLiteral("adler32"), bigEndianBytes(static_cast<quint32>(adler)), 32, false));

  if (!key.isEmpty()) {
    const QByteArray keyBytes = key.toUtf8();
    for (const AlgorithmSpec &spec : kHmacSpecs) {
      QMessageAuthenticationCode mac(spec.algorithm, keyBytes);
      mac.addData(bytes);
      rows.append(makeRow(QString::fromLatin1(spec.id), mac.result(), spec.bits, true));
    }
  }
  return rows;
}

} // namespace FFChan::textcodec
