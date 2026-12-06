# libmobi (vendored)

Kindle / Mobipocket (`.mobi` `.azw` `.azw3` `.pdb` `.prc`) parser, version **0.12**.
Upstream: <https://github.com/bfabiszewski/libmobi> — LGPL-3.0-or-later, see `COPYING`.

Used by `src/services/document/DocumentMobi.cpp` to reconstruct DRM-free documents into
HTML + plain text, which then reuses the same output path as EPUB.

## What is vendored and what is not

Only the 13 C sources (plus their headers) needed to parse and reconstruct documents are
vendored, unmodified:

```
buffer compression debug index memory meta parse_rawml read structure util write
opf xmlwriter                       (internal xmlwriter replaces libxml2)
```

Deliberately **not** vendored:

| Omitted | Why |
|---|---|
| `encryption.c`, `sha1.c`, `randombytes.c` | DRM circumvention capability. FFChan only reads DRM-free files; encrypted input is reported as such. Do not add these back. |
| `miniz.c`, `miniz.h` | Compression goes through zlib (`ZLIB::ZLIB`, already a dependency). Using libmobi's bundled miniz would collide with `third_party/miniz` (`mz_*` symbols). |
| `tools/`, `test/` | Not needed at runtime. |

## Build contract (`src/CMakeLists.txt`)

- `USE_XMLWRITER` — internal OPF writer, no libxml2.
- `USE_ENCRYPTION` **not** defined.
- `USE_MINIZ` **not** defined (implies `<zlib.h>` + `uncompress`/`crc32`).
- Compiled as plain C with warnings off, like the other vendored C code.

## Upgrading

Replace the files above wholesale from a newer release, keep the same definition set, and
re-run a conversion smoke test on one `.mobi` and one `.azw3`. If a release starts relying on
`USE_ENCRYPTION` for parsing (it currently does not), stop and re-evaluate before upgrading.
