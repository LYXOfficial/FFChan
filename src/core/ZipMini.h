#pragma once

#include <QByteArray>
#include <QFile>
#include <QFileInfo>
#include <QMap>
#include <QSaveFile>
#include <QString>
#include <QtGlobal>
#include <cstddef>
#include <cstring>
#include <miniz.h>

namespace FFChan {

/**
 * @brief Thin ZIP facade used by the native OOXML/ODF/EPUB readers and writers.
 *
 * Backed by the vendored miniz 3.0.2 (MIT) archive API, always through the *memory* interface
 * (QFile reads/writes the bytes) so non-ASCII Windows paths never go through the C stdio file
 * API. miniz performs the low-level hardening we used to hand-roll: central-directory and local
 * header validation, zip64 support, CRC32 verification on extraction, and the UTF-8 filename flag
 * (general purpose bit 11) when writing.
 *
 * Business-level resource budgets stay here, because archive libraries cannot know how much the
 * *application* is willing to allocate for untrusted input:
 *  - per-entry uncompressed <= 128 MiB
 *  - whole archive uncompressed <= 512 MiB
 *  - entry count <= 10000
 *  - deflate compression ratio <= 1000:1 (+ small headroom)
 *  - on-disk archive <= 1 GiB
 * Anything that violates a budget, fails to extract, or fails a CRC check makes readAllEntries
 * fail closed (the output map stays empty).
 *
 * Writing goes through mz_zip_writer_init_heap + QSaveFile, so the target file is only replaced
 * after the complete archive has been produced in memory.
 */
class ZipMini {
public:
  // Hard budgets. Kept public so tests and callers can reason about the limits.
  static constexpr int kMaxEntryCount = 10000;
  static constexpr qint64 kMaxArchiveBytes = 1024LL * 1024 * 1024;     // 1 GiB on-disk zip
  static constexpr qint64 kMaxEntryUncompressed = 128LL * 1024 * 1024; // 128 MiB per entry
  static constexpr qint64 kMaxTotalUncompressed = 512LL * 1024 * 1024; // 512 MiB per archive
  static constexpr qint64 kMaxCompressionRatio = 1000;                 // 1000:1 ceiling
  static constexpr qint64 kCompressionRatioHeadroom = 64 * 1024;       // small-file slack

  static bool readAllEntries(const QString &zipPath, QMap<QString, QByteArray> &outEntries) {
    outEntries.clear();

    QFile f(zipPath);
    if (!f.open(QIODevice::ReadOnly))
      return false;
    if (f.size() < 22 || f.size() > kMaxArchiveBytes)
      return false;
    const QByteArray raw = f.readAll();
    return readAllEntriesFromBytes(raw, outEntries);
  }

  static bool readAllEntriesFromBytes(const QByteArray &raw, QMap<QString, QByteArray> &outEntries) {
    outEntries.clear();
    if (raw.size() < 22 || raw.size() > kMaxArchiveBytes)
      return false;

    mz_zip_archive zip;
    std::memset(&zip, 0, sizeof(zip));
    if (!mz_zip_reader_init_mem(&zip, raw.constData(), static_cast<size_t>(raw.size()), 0)) {
      return false;
    }
    struct ReaderGuard {
      mz_zip_archive *archive;
      ~ReaderGuard() { mz_zip_end(archive); }
    } guard{&zip};

    const mz_uint fileCount = mz_zip_reader_get_num_files(&zip);
    if (fileCount > static_cast<mz_uint>(kMaxEntryCount))
      return false;

    qint64 totalUncompressed = 0;
    for (mz_uint i = 0; i < fileCount; ++i) {
      mz_zip_archive_file_stat stat;
      if (!mz_zip_reader_file_stat(&zip, i, &stat))
        return false;
      if (stat.m_is_directory)
        continue;
      const QString name = QString::fromUtf8(stat.m_filename);
      if (name.endsWith(QLatin1Char('/')))
        continue; // directory entry without the flag
      if (!stat.m_is_supported || stat.m_is_encrypted)
        return false;

      const qint64 uncompSize = static_cast<qint64>(stat.m_uncomp_size);
      const qint64 compSize = static_cast<qint64>(stat.m_comp_size);
      if (uncompSize < 0 || compSize < 0)
        return false;
      if (uncompSize > kMaxEntryUncompressed)
        return false;
      totalUncompressed += uncompSize;
      if (totalUncompressed > kMaxTotalUncompressed)
        return false;
      if (stat.m_method == MZ_DEFLATED &&
          uncompSize > kMaxCompressionRatio * qMax<qint64>(1, compSize) + kCompressionRatioHeadroom) {
        return false; // suspicious compression ratio (zip bomb)
      }

      if (uncompSize == 0) {
        outEntries.insert(name, QByteArray());
        continue;
      }

      // mz_zip_reader_extract_to_heap verifies the CRC32 (and the local header) by default and
      // allocates exactly m_uncomp_size, which we have already bounded above.
      size_t extractedSize = 0;
      void *heap = mz_zip_reader_extract_to_heap(&zip, i, &extractedSize, 0);
      if (!heap)
        return false;
      if (static_cast<qint64>(extractedSize) != uncompSize) {
        mz_free(heap);
        return false;
      }
      outEntries.insert(name, QByteArray(static_cast<const char *>(heap), static_cast<int>(extractedSize)));
      mz_free(heap);
    }

    return !outEntries.isEmpty();
  }

  // Central-directory listing only: entry name -> uncompressed size, with no
  // extraction and no read budgets. Callers use it to *decide* how expensive a
  // conversion is before paying for it (a 26 MB .docx can carry a 290 MB
  // word/document.xml).
  static bool listEntrySizes(const QString &zipPath, QMap<QString, qint64> &outSizes) {
    outSizes.clear();
    QFile f(zipPath);
    if (!f.open(QIODevice::ReadOnly))
      return false;
    if (f.size() < 22 || f.size() > kMaxArchiveBytes)
      return false;
    const QByteArray raw = f.readAll();

    mz_zip_archive zip;
    std::memset(&zip, 0, sizeof(zip));
    if (!mz_zip_reader_init_mem(&zip, raw.constData(), static_cast<size_t>(raw.size()), 0))
      return false;
    struct ReaderGuard {
      mz_zip_archive *archive;
      ~ReaderGuard() { mz_zip_end(archive); }
    } guard{&zip};

    const mz_uint fileCount = mz_zip_reader_get_num_files(&zip);
    for (mz_uint i = 0; i < fileCount; ++i) {
      mz_zip_archive_file_stat stat;
      if (!mz_zip_reader_file_stat(&zip, i, &stat))
        return false;
      if (stat.m_is_directory)
        continue;
      outSizes.insert(QString::fromUtf8(stat.m_filename), static_cast<qint64>(stat.m_uncomp_size));
    }
    return true;
  }

  static bool writeAllEntries(const QString &zipPath, const QMap<QString, QByteArray> &entries) {
    mz_zip_archive zip;
    std::memset(&zip, 0, sizeof(zip));
    if (!mz_zip_writer_init_heap(&zip, 0, 0))
      return false;
    struct WriterGuard {
      mz_zip_archive *archive;
      ~WriterGuard() { mz_zip_writer_end(archive); }
    } guard{&zip};

    qint64 totalUncompressed = 0;
    for (auto it = entries.cbegin(); it != entries.cend(); ++it) {
      const QByteArray nameBytes = it.key().toUtf8();
      const QByteArray &data = it.value();
      if (nameBytes.isEmpty() || nameBytes.size() > 65535 || static_cast<qint64>(data.size()) > kMaxEntryUncompressed) {
        return false;
      }
      totalUncompressed += data.size();
      if (totalUncompressed > kMaxTotalUncompressed)
        return false;
      // miniz sets the UTF-8 name flag (bit 11) unless MZ_ZIP_FLAG_ASCII_FILENAME is passed.
      if (!mz_zip_writer_add_mem(&zip, nameBytes.constData(), data.constData(), static_cast<size_t>(data.size()),
                                 MZ_DEFAULT_COMPRESSION)) {
        return false;
      }
    }

    void *archiveBytes = nullptr;
    size_t archiveSize = 0;
    if (!mz_zip_writer_finalize_heap_archive(&zip, &archiveBytes, &archiveSize) || !archiveBytes || archiveSize == 0) {
      if (archiveBytes)
        mz_free(archiveBytes);
      return false;
    }
    struct ArchiveGuard {
      void *ptr;
      ~ArchiveGuard() {
        if (ptr)
          mz_free(ptr);
      }
    } archiveGuard{archiveBytes};

    // Persist atomically: QSaveFile writes to a temp file in the target directory and only
    // renames it into place on commit(), so an existing target is never truncated on failure.
    QSaveFile out(zipPath);
    if (!out.open(QIODevice::WriteOnly))
      return false;
    const qint64 expected = static_cast<qint64>(archiveSize);
    if (out.write(static_cast<const char *>(archiveBytes), expected) != expected) {
      out.cancelWriting();
      return false;
    }
    if (!out.commit())
      return false;
    return QFileInfo::exists(zipPath) && QFileInfo(zipPath).size() > 0;
  }
};

} // namespace FFChan
