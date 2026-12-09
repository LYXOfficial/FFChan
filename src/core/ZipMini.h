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
#include <memory>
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

  // Streaming ZIP writer backed by QSaveFile: entries are compressed and written
  // directly to disk one by one instead of keeping all payloads + the finalized
  // archive in heap memory at once. Also supports writing an uncompressed
  // entry first (required for ODF's `mimetype`).
  class StreamWriter {
  public:
    StreamWriter() = default;
    ~StreamWriter() { cancel(); }
    StreamWriter(const StreamWriter &) = delete;
    StreamWriter &operator=(const StreamWriter &) = delete;

    bool begin(const QString &zipPath) {
      cancel();
      m_saveFile = std::make_unique<QSaveFile>(zipPath);
      if (!m_saveFile->open(QIODevice::WriteOnly)) {
        m_saveFile.reset();
        return false;
      }
      std::memset(&m_zip, 0, sizeof(m_zip));
      m_zip.m_pWrite = &StreamWriter::writeCallback;
      m_zip.m_pIO_opaque = m_saveFile.get();
      if (!mz_zip_writer_init(&m_zip, 0)) {
        m_saveFile->cancelWriting();
        m_saveFile.reset();
        return false;
      }
      m_active = true;
      m_entryCount = 0;
      m_totalUncompressed = 0;
      return true;
    }

    bool addEntry(const QString &name, const QByteArray &data, bool storeUncompressed = false) {
      if (!m_active)
        return false;
      const QByteArray nameBytes = name.toUtf8();
      if (nameBytes.isEmpty() || nameBytes.size() > 65535 || m_entryCount >= kMaxEntryCount ||
          static_cast<qint64>(data.size()) > kMaxEntryUncompressed) {
        return false;
      }
      m_totalUncompressed += data.size();
      if (m_totalUncompressed > kMaxTotalUncompressed)
        return false;
      // miniz sets the UTF-8 name flag (bit 11) unless MZ_ZIP_FLAG_ASCII_FILENAME is passed.
      const mz_uint level = storeUncompressed ? MZ_NO_COMPRESSION : MZ_DEFAULT_COMPRESSION;
      if (!mz_zip_writer_add_mem(&m_zip, nameBytes.constData(), data.constData(), static_cast<size_t>(data.size()),
                                 level)) {
        return false;
      }
      ++m_entryCount;
      return true;
    }

    // Adds a STORED entry whose *local* header is written with the real sizes
    // and CRC up front (no data descriptor / general-purpose bit 3). ODF
    // requires this for the leading `mimetype` entry: readers such as
    // LibreOffice read that first local header directly and reject a streamed
    // header whose compressed/uncompressed sizes are zero.
    bool addStoredEntryWithKnownSize(const QString &name, const QByteArray &data) {
      if (!m_active)
        return false;
      const QByteArray nameBytes = name.toUtf8();
      if (nameBytes.isEmpty() || nameBytes.size() > 65535 || m_entryCount >= kMaxEntryCount ||
          static_cast<qint64>(data.size()) > kMaxEntryUncompressed) {
        return false;
      }
      m_totalUncompressed += data.size();
      if (m_totalUncompressed > kMaxTotalUncompressed)
        return false;
      // ASCII filename flag keeps the header flag word at 0 for the ASCII
      // package metadata names (no UTF-8 bit, matching what ODF producers emit).
      const mz_uint flags = static_cast<mz_uint>(MZ_NO_COMPRESSION) |
                            static_cast<mz_uint>(MZ_ZIP_FLAG_WRITE_HEADER_SET_SIZE) |
                            static_cast<mz_uint>(MZ_ZIP_FLAG_ASCII_FILENAME);
      // The callback only reads |data| for the duration of the synchronous call.
      auto *opaque = const_cast<QByteArray *>(&data);
      if (!mz_zip_writer_add_read_buf_callback(&m_zip, nameBytes.constData(), &readCallback, opaque,
                                               static_cast<mz_uint64>(data.size()), nullptr, nullptr, 0, flags, nullptr,
                                               0, nullptr, 0)) {
        return false;
      }
      ++m_entryCount;
      return true;
    }

    bool commit() {
      if (!m_active || !m_saveFile)
        return false;
      const bool finalized = mz_zip_writer_finalize_archive(&m_zip);
      mz_zip_writer_end(&m_zip);
      m_active = false;
      if (!finalized || !m_saveFile->flush()) {
        m_saveFile->cancelWriting();
        m_saveFile.reset();
        return false;
      }
      const QString targetPath = m_saveFile->fileName();
      if (!m_saveFile->commit()) {
        m_saveFile.reset();
        return false;
      }
      m_saveFile.reset();
      return QFileInfo::exists(targetPath) && QFileInfo(targetPath).size() > 0;
    }

    void cancel() {
      if (m_active) {
        mz_zip_writer_end(&m_zip);
        m_active = false;
      }
      if (m_saveFile) {
        m_saveFile->cancelWriting();
        m_saveFile.reset();
      }
      m_entryCount = 0;
      m_totalUncompressed = 0;
    }

  private:
    static size_t readCallback(void *opaque, mz_uint64 fileOfs, void *buf, size_t n) {
      const auto *bytes = static_cast<const QByteArray *>(opaque);
      if (!bytes || !buf)
        return 0;
      const auto size = static_cast<mz_uint64>(bytes->size());
      if (fileOfs >= size)
        return 0;
      const size_t available = static_cast<size_t>(size - fileOfs);
      const size_t take = n < available ? n : available;
      std::memcpy(buf, bytes->constData() + static_cast<qint64>(fileOfs), take);
      return take;
    }

    static size_t writeCallback(void *opaque, mz_uint64 fileOfs, const void *buf, size_t n) {
      auto *file = static_cast<QSaveFile *>(opaque);
      if (!file)
        return 0;
      if (static_cast<qint64>(fileOfs) != file->pos() && !file->seek(static_cast<qint64>(fileOfs)))
        return 0;
      const qint64 written = file->write(static_cast<const char *>(buf), static_cast<qint64>(n));
      return written > 0 ? static_cast<size_t>(written) : 0;
    }

    mz_zip_archive m_zip{};
    std::unique_ptr<QSaveFile> m_saveFile;
    bool m_active = false;
    int m_entryCount = 0;
    qint64 m_totalUncompressed = 0;
  };

  static bool writeAllEntries(const QString &zipPath, const QMap<QString, QByteArray> &entries) {
    StreamWriter writer;
    if (!writer.begin(zipPath))
      return false;
    for (auto it = entries.cbegin(); it != entries.cend(); ++it) {
      if (!writer.addEntry(it.key(), it.value(), false)) {
        writer.cancel();
        return false;
      }
    }
    return writer.commit();
  }
};

} // namespace FFChan
