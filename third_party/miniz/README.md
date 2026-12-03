# miniz 3.0.2 (vendored)

Single-library ZIP/deflate implementation used by `src/core/ZipMini.h` for OOXML
(`.docx` / `.pptx` / `.xlsx`) and ODF/EPUB containers.

- Upstream: https://github.com/richgel999/miniz
- Version: 3.0.2 (tag)
- License: MIT (see `LICENSE` in this directory)
- Files: `miniz.{h,c}`, `miniz_common.h`, `miniz_tdef.{h,c}`, `miniz_tinfl.{h,c}`,
  `miniz_zip.{h,c}` — unmodified upstream sources.

## Why vendored

- No new system package / shared-library soname for the portable Linux and
  Windows builds (same reason `FFCHAN_BUNDLE_YAMLCPP` exists).
- No configure-time network fetch, so `OFFLINE=1` builds keep working.
- A mature, fuzzed reader removes the class of parser bugs that the previous
  hand-written inflate loop invited; business-level archive budgets (entry
  size, total size, entry count, compression ratio) are still enforced by
  `ZipMini` because a library cannot know the application's resource limits.

## Usage rules

- Read archives through the memory API (`mz_zip_reader_init_mem`) after loading
  the file with `QFile`. Do not use the `*_file` APIs: they go through `fopen`,
  which cannot open non-ASCII paths on Windows.
- Write archives through `mz_zip_writer_init_heap` / `mz_zip_writer_add_mem` /
  `mz_zip_writer_finalize_heap_archive`, then let `ZipMini` persist the buffer
  atomically (`QSaveFile`).
- Do not patch the vendored sources; update the whole set when upgrading and
  record the new version here.

## Local adaptations

- `miniz_export.h` is a hand-written static-link shim matching the amalgamated
  upstream build (`MINIZ_EXPORT` etc. expand to nothing). Upstream generates it
  with CMake's `generate_export_header()`; we do not want that build step.
- The four `.c` files are compiled with `-DMINIZ_NO_STDIO`. The application only
  uses the memory APIs, so the `fopen`/`stat` paths are unnecessary and cannot
  open non-ASCII Windows paths anyway. This also keeps the linked object smaller.
