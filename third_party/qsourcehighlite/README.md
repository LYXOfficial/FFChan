# QSourceHighlite (vendored)

Qt/C++ syntax highlighter used by the code screenshot renderer
(`src/services/CodeShotService.cpp`) as the token source for languages it
supports; the pre-existing lightweight lexer stays as the fallback for formats
outside its language set (Markdown, TOML, Dockerfile, PowerShell, ...).

- Upstream: https://github.com/Waqar144/QSourceHighlite
- Commit: d78f0d4171580a18646b15425c449db3f2bb240a (master, 2024-09-25)
- License: MIT (see `LICENSE`)
- Files: `qsourcehighliter.{h,cpp}`, `languagedata.{h,cpp}`,
  `qsourcehighliterthemes.{h,cpp}` — unmodified upstream sources (upstream
  spells the class `QSourceHighliter`).

## Why vendored

- No new system dependency / shared-library soname for portable Linux and
  Windows builds, same policy as `third_party/miniz`.
- No configure-time network fetch; `OFFLINE=1` builds keep working.
- Small footprint: ~300 KB of source, compiled into `ffchan_core` with
  warnings disabled.

## Integration notes

- QSourceHighlite is a `QSyntaxHighlighter`, so `CodeShotService` runs it over
  an offscreen `QTextDocument` and converts the resulting `QTextLayout` format
  ranges back into the service's token/HTML model.
- It ships a single Monokai theme. FFChan keeps its own colour themes: the
  Monokai colours are only used to recover the *token role* (keyword, string,
  comment, number, type, builtin) from each format range, then the active
  FFChan theme supplies the final colour.
- Languages currently covered upstream: C, C++, C#, CSS, CMake, Go, HTML/XML,
  INI, Java, JavaScript/TypeScript, JSON, Lua, Make, PHP, Python, QML, Rust,
  SQL, Bash, YAML, Asm, V/Rhai/Vex. Everything else uses the built-in lexer.
- Do not patch the vendored sources; update the whole set and record the new
  commit here.
