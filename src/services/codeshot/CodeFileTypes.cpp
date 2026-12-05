#include "services/CodeShotService.h"
#include "services/codeshot/CodeShotInternal.h"

#include <QFile>
#include <QFileInfo>
#include <QHash>

namespace FFChan {
namespace codeshot {

QString languageForPath(const QString &path) {
  const QFileInfo info(path);
  const QString fileName = info.fileName().toLower();

  // Files whose name (not suffix) identifies the language.
  static const QHash<QString, QString> byFileName = {
      {QStringLiteral("dockerfile"), QStringLiteral("dockerfile")},
      {QStringLiteral("containerfile"), QStringLiteral("dockerfile")},
      {QStringLiteral("cmakelists.txt"), QStringLiteral("cmake")},
      {QStringLiteral("makefile"), QStringLiteral("makefile")},
      {QStringLiteral("gnumakefile"), QStringLiteral("makefile")},
      {QStringLiteral(".env"), QStringLiteral("ini")},
  };
  const auto byName = byFileName.constFind(fileName);
  if (byName != byFileName.constEnd())
    return byName.value();
  // Dockerfile.dev / Dockerfile.prod style names.
  if (fileName.startsWith(QStringLiteral("dockerfile.")))
    return QStringLiteral("dockerfile");

  const QString suffix = info.suffix().toLower();
  static const QHash<QString, QString> bySuffix = {
      {QStringLiteral("c"), QStringLiteral("c")},
      {QStringLiteral("h"), QStringLiteral("cpp")},
      {QStringLiteral("cc"), QStringLiteral("cpp")},
      {QStringLiteral("cpp"), QStringLiteral("cpp")},
      {QStringLiteral("cxx"), QStringLiteral("cpp")},
      {QStringLiteral("hpp"), QStringLiteral("cpp")},
      {QStringLiteral("hxx"), QStringLiteral("cpp")},
      {QStringLiteral("m"), QStringLiteral("cpp")},
      {QStringLiteral("mm"), QStringLiteral("cpp")},
      {QStringLiteral("py"), QStringLiteral("python")},
      {QStringLiteral("pyw"), QStringLiteral("python")},
      {QStringLiteral("js"), QStringLiteral("javascript")},
      {QStringLiteral("mjs"), QStringLiteral("javascript")},
      {QStringLiteral("cjs"), QStringLiteral("javascript")},
      {QStringLiteral("jsx"), QStringLiteral("javascript")},
      {QStringLiteral("dart"), QStringLiteral("javascript")},
      {QStringLiteral("ts"), QStringLiteral("typescript")},
      {QStringLiteral("tsx"), QStringLiteral("typescript")},
      {QStringLiteral("java"), QStringLiteral("java")},
      {QStringLiteral("scala"), QStringLiteral("java")},
      {QStringLiteral("cs"), QStringLiteral("csharp")},
      {QStringLiteral("go"), QStringLiteral("go")},
      {QStringLiteral("rs"), QStringLiteral("rust")},
      {QStringLiteral("kt"), QStringLiteral("kotlin")},
      {QStringLiteral("kts"), QStringLiteral("kotlin")},
      {QStringLiteral("swift"), QStringLiteral("swift")},
      {QStringLiteral("php"), QStringLiteral("php")},
      {QStringLiteral("rb"), QStringLiteral("ruby")},
      {QStringLiteral("html"), QStringLiteral("html")},
      {QStringLiteral("htm"), QStringLiteral("html")},
      {QStringLiteral("vue"), QStringLiteral("html")},
      {QStringLiteral("svelte"), QStringLiteral("html")},
      {QStringLiteral("xml"), QStringLiteral("xml")},
      {QStringLiteral("svg"), QStringLiteral("xml")},
      {QStringLiteral("xaml"), QStringLiteral("xml")},
      {QStringLiteral("css"), QStringLiteral("css")},
      {QStringLiteral("scss"), QStringLiteral("css")},
      {QStringLiteral("sass"), QStringLiteral("css")},
      {QStringLiteral("less"), QStringLiteral("css")},
      {QStringLiteral("json"), QStringLiteral("json")},
      {QStringLiteral("toml"), QStringLiteral("toml")},
      {QStringLiteral("yaml"), QStringLiteral("yaml")},
      {QStringLiteral("yml"), QStringLiteral("yaml")},
      {QStringLiteral("ini"), QStringLiteral("ini")},
      {QStringLiteral("cfg"), QStringLiteral("ini")},
      {QStringLiteral("conf"), QStringLiteral("ini")},
      {QStringLiteral("env"), QStringLiteral("ini")},
      {QStringLiteral("cmake"), QStringLiteral("cmake")},
      {QStringLiteral("mk"), QStringLiteral("makefile")},
      {QStringLiteral("mak"), QStringLiteral("makefile")},
      {QStringLiteral("make"), QStringLiteral("makefile")},
      {QStringLiteral("dockerfile"), QStringLiteral("dockerfile")},
      {QStringLiteral("ps1"), QStringLiteral("powershell")},
      {QStringLiteral("psm1"), QStringLiteral("powershell")},
      {QStringLiteral("psd1"), QStringLiteral("powershell")},
      {QStringLiteral("sh"), QStringLiteral("shell")},
      {QStringLiteral("bash"), QStringLiteral("shell")},
      {QStringLiteral("zsh"), QStringLiteral("shell")},
      {QStringLiteral("fish"), QStringLiteral("shell")},
      {QStringLiteral("sql"), QStringLiteral("sql")},
      {QStringLiteral("md"), QStringLiteral("markdown")},
      {QStringLiteral("markdown"), QStringLiteral("markdown")},
  };
  const auto it = bySuffix.constFind(suffix);
  return it == bySuffix.constEnd() ? QStringLiteral("plain") : it.value();
}

} // namespace codeshot

using namespace codeshot;

QString CodeShotService::languageForPath(const QString &path) const { return codeshot::languageForPath(path); }

bool CodeShotService::isCodeFile(const QString &path) const {
  // "plain" is the fallback for files the highlighter does not recognise (e.g.
  // .txt), so those keep their existing document/media routing. Everything the
  // lexer knows about is a code-shot candidate, even when an office format
  // (Markdown/HTML/XML/JSON/YAML) could also open it: dragging such a file
  // should prefer the code screenshot UI.
  return !path.isEmpty() && codeshot::languageForPath(path) != QStringLiteral("plain");
}

QVariantMap CodeShotService::readCodeFile(const QString &path) const {
  QVariantMap result;
  result.insert(QStringLiteral("ok"), false);

  const QFileInfo info(path);
  if (path.isEmpty() || !info.exists() || !info.isFile()) {
    result.insert(QStringLiteral("errorKey"), QStringLiteral("codeShot.openError.notFound"));
    return result;
  }
  constexpr qint64 kMaxCodeFileBytes = 512 * 1024;
  if (info.size() > kMaxCodeFileBytes) {
    result.insert(QStringLiteral("errorKey"), QStringLiteral("codeShot.openError.tooLarge"));
    return result;
  }

  QFile file(path);
  if (!file.open(QIODevice::ReadOnly)) {
    result.insert(QStringLiteral("errorKey"), QStringLiteral("codeShot.openError.unreadable"));
    return result;
  }
  const QByteArray data = file.readAll();
  if (data.contains('\0')) {
    result.insert(QStringLiteral("errorKey"), QStringLiteral("codeShot.openError.binary"));
    return result;
  }

  result.insert(QStringLiteral("ok"), true);
  result.insert(QStringLiteral("text"), QString::fromUtf8(data));
  result.insert(QStringLiteral("language"), codeshot::languageForPath(path));
  result.insert(QStringLiteral("fileName"), info.fileName());
  result.insert(QStringLiteral("size"), info.size());
  return result;
}

} // namespace FFChan
