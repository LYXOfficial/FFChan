#include "core/Localization.h"
#include "services/DocumentService.h"
#include "app/Settings.h"
#include "core/AppPaths.h"
#include "core/ToolOutputCleanup.h"
#include "core/ZipMini.h"

#include <QBuffer>
#include <QClipboard>
#include <QCoreApplication>
#include <QDateTime>
#include <QElapsedTimer>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPageLayout>
#include <QPageSize>
#include <QPointer>
#include <QStringConverter>
#include <QPainter>
#include <QPdfWriter>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QSysInfo>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QTextDocument>
#include <QTextStream>
#include <QThreadPool>
#include <QTimer>
#include <QUrl>
#include <QXmlStreamReader>
#include <QtMath>
#include <algorithm>
#include <atomic>
#include <utility>

#if !defined(Q_OS_WIN)
#include <csignal>
#endif
#include <yaml-cpp/yaml.h>

#ifdef FFCHAN_HAS_QT_PDF
#include <QPdfDocument>
#include <QPdfSelection>
#endif
#include "services/document/DocumentInternals.h"

namespace FFChan {

using namespace document;

QProcessEnvironment DocumentService::engineEnvironment(const QProcessEnvironment &base) const {
  QProcessEnvironment env = base;
  env.insert(QStringLiteral("FFCHAN_ENGINE_TOKEN"), m_engineToken);
  return env;
}

QProcessEnvironment DocumentService::engineEnvironment() const {
  return engineEnvironment(QProcessEnvironment::systemEnvironment());
}

void DocumentService::killEngineTree(QProcess &proc) const {
  const qint64 pid = proc.processId();
  // Sweep every process that inherited the engine token: grandchildren such as
  // soffice.bin (forked by oosplash) and the WPS automation server do not die
  // with their direct parent, and a leftover one burns a whole core forever.
  const QByteArray needle = m_engineToken.toUtf8();
  if (!needle.isEmpty()) {
    const qint64 self = QCoreApplication::applicationPid();
#if defined(Q_OS_WIN)
    if (pid > 0) {
      QProcess killer;
      killer.start(QStringLiteral("taskkill"), QStringList() << QStringLiteral("/F") << QStringLiteral("/T")
                                                             << QStringLiteral("/PID") << QString::number(pid));
      killer.waitForFinished(3000);
    }
#else
    const QDir procDir(QStringLiteral("/proc"));
    const QStringList entries = procDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &entry : entries) {
      bool ok = false;
      const qint64 other = entry.toLongLong(&ok);
      if (!ok || other == self)
        continue;
      QFile envFile(procDir.filePath(entry) + QStringLiteral("/environ"));
      if (!envFile.open(QIODevice::ReadOnly))
        continue;
      if (!envFile.readAll().contains(needle))
        continue;
      ::kill(static_cast<pid_t>(other), SIGKILL);
    }
    if (pid > 0)
      ::kill(static_cast<pid_t>(pid), SIGKILL);
#endif
  }
  if (proc.state() != QProcess::NotRunning)
    proc.kill();
}

int DocumentService::engineTimeoutMs(const QString &inPath, int minimumMs) const {
  // Ordinary documents keep the historical 60 s budget. Parsing cost scales with
  // the *body* (a 26 MB .docx can carry a 304 MB document.xml and needs many
  // minutes), while media only adds I/O: a 100 MB PPTX that is all pictures
  // should not get a “huge” budget. So: +2 s per MiB of body above 32 MiB, plus
  // a gentle +0.5 s per MiB of non-body (media) above 64 MiB, capped at 10 min.
  // Legacy .doc/.ppt/.xls have no readable body, so the file size is the body.
  // A user-set fixed timeout (设置 → 文档引擎 → 转换超时) wins over the scaling.
  const int overrideSec = m_conversionTimeoutSec.load();
  if (overrideSec > 0)
    return overrideSec * 1000;
  constexpr qint64 kBodyBase = 32LL * 1024 * 1024;
  constexpr qint64 kMediaBase = 64LL * 1024 * 1024;
  constexpr int kBaseMs = 60000;
  constexpr int kMaxMs = 600000;
  const QFileInfo fi(inPath);
  const qint64 fileBytes = fi.isFile() ? fi.size() : 0;
  const qint64 body = documentBodyBytes(inPath);
  const qint64 parseBytes = body > 0 ? body : fileBytes;
  const qint64 mediaBytes = body > 0 ? qMax<qint64>(0, fileBytes - body) : 0;
  qint64 extraMs = 0;
  if (parseBytes > kBodyBase)
    extraMs += ((parseBytes - kBodyBase) / (1024 * 1024)) * 2000;
  if (mediaBytes > kMediaBase)
    extraMs += ((mediaBytes - kMediaBase) / (1024 * 1024)) * 500;
  return qMax(kBaseMs + static_cast<int>(qMin<qint64>(extraMs, kMaxMs - kBaseMs)), minimumMs);
}

bool DocumentService::waitForProcessCancellable(QProcess &proc, int timeoutMs) const {
  // P2-6: poll in short slices so shutdown or a queue cancel can abort a hung
  // external converter instead of blocking for the whole engine timeout.
  QElapsedTimer elapsed;
  elapsed.start();
  while (!proc.waitForFinished(100)) {
    if (m_shuttingDown.load() || m_abortConversion.load() || isConversionAborted() ||
        elapsed.elapsed() >= timeoutMs) {
      killEngineTree(proc);
      proc.waitForFinished(200);
      return false;
    }
  }
  return true;
}

bool DocumentService::tryPandocConvert(const QString &inPath, const QString &outPath, QString &errorOut) const {
  const QString pandoc = pandocPathSnapshot();
  if (pandoc.isEmpty())
    return false;

  const QFileInfo outInfo(outPath);
  const QString outExt = outInfo.suffix().toLower();
  const QString inDir = QFileInfo(inPath).absolutePath();

  QStringList args;
  // --standalone is required for template-based writers (rtf/latex/rst/org/html): without it
  // Pandoc emits a body fragment (an RTF without the {\rtf1 header, for example) that cannot be
  // opened as a document and that validateConvertedOutput() rightly rejects.
  args << inPath << QStringLiteral("-o") << outPath << QStringLiteral("--standalone");
  // Make Pandoc actually land external resources instead of referencing files it never wrote
  // (docs review R3-P1-06/DOCE3-03).
  // The conversion writes to a hidden staging file; derive the media directory from the
  // *final* output base name so the published HTML keeps working after the atomic rename.
  QString outputBaseName = outInfo.completeBaseName();
  if (outputBaseName.startsWith(QLatin1Char('.')) && outputBaseName.contains(QStringLiteral(".ffchan-"))) {
    QString stripped = outputBaseName.mid(1);
    const int marker = stripped.indexOf(QStringLiteral(".ffchan-"));
    if (marker > 0)
      stripped = stripped.left(marker);
    if (!stripped.isEmpty())
      outputBaseName = std::move(stripped);
  }
  const bool mediaExtractTarget = outExt == QLatin1String("html") || outExt == QLatin1String("htm") ||
                                  outExt == QLatin1String("epub") || outExt == QLatin1String("odt") ||
                                  outExt == QLatin1String("md") || outExt == QLatin1String("markdown");
  if (mediaExtractTarget) {
    const QString mediaDir = outInfo.dir().filePath(outputBaseName + QStringLiteral("_files"));
    args << QStringLiteral("--extract-media") << mediaDir;
  }
  if (outExt == QLatin1String("docx") || outExt == QLatin1String("odt") || outExt == QLatin1String("pptx") ||
      outExt == QLatin1String("epub") || outExt == QLatin1String("html") || outExt == QLatin1String("htm")) {
    args << QStringLiteral("--resource-path") << inDir;
  }

  QProcess proc;
  proc.setProcessChannelMode(QProcess::SeparateChannels);
  proc.setProcessEnvironment(engineEnvironment());
  proc.start(pandoc, args);
  if (!proc.waitForStarted(10000)) {
    errorOut = localizeText(QStringLiteral("无法启动 Pandoc（%1）: %2")).arg(pandoc, proc.errorString());
    return false;
  }
  const int pandocTimeoutMs = engineTimeoutMs(inPath);
  if (!waitForProcessCancellable(proc, pandocTimeoutMs)) {
    // A hung Pandoc used to block the caller for 30 s and leave the child running
    // (docs review DOCE3-09/R3-P1-08).
    killEngineTree(proc);
    proc.waitForFinished(2000);
    errorOut = (m_shuttingDown.load() || m_abortConversion.load())
                   ? localizeText(QStringLiteral("已取消"))
                   : localizeText(QStringLiteral("Pandoc 转换超时（%1 秒），已终止进程")).arg(pandocTimeoutMs / 1000);
    return false;
  }
  const QString stderrText = cleanEngineOutput(QString::fromUtf8(proc.readAllStandardError()));
  if (proc.exitStatus() == QProcess::CrashExit) {
    errorOut = stderrText.isEmpty() ? localizeText(QStringLiteral("Pandoc 进程崩溃"))
                                    : localizeText(QStringLiteral("Pandoc 进程崩溃: %1")).arg(stderrText);
    return false;
  }
  if (proc.exitCode() != 0) {
    errorOut = stderrText.isEmpty()
                   ? localizeText(QStringLiteral("Pandoc 转换失败 (exit=%1)")).arg(proc.exitCode())
                   : localizeText(QStringLiteral("Pandoc 转换失败 (exit=%1): %2")).arg(proc.exitCode()).arg(stderrText);
    return false;
  }
  if (!QFileInfo::exists(outPath) || QFileInfo(outPath).size() <= 0) {
    errorOut = localizeText(QStringLiteral("Pandoc 未生成输出文件"));
    return false;
  }
  return true;
}
bool DocumentService::tryLibreOfficeConvert(const QString &inPath, const QString &inExt, const QString &outPath,
                                            const QString &outExt, QString &errorOut) const {
  const QString lo = libreOfficePathSnapshot();
  if (lo.isEmpty())
    return false;

  QTemporaryDir tmpDir;
  if (!tmpDir.isValid()) {
    errorOut = localizeText(QStringLiteral("无法创建 LibreOffice 转换临时目录"));
    return false;
  }

  // Isolated per-call user profile: converts no longer fight the user's running LibreOffice or
  // a concurrent FFChan conversion for the same profile lock. --norestore/--nolockcheck keep a
  // stale lock from the last crash out of the way (docs review D4/R3-P1-05/DOCE3-04).
  const QString profileUrl = QUrl::fromLocalFile(QDir(tmpDir.path()).filePath(QStringLiteral("lo_profile"))).toString();

  QStringList args;
  args << QStringLiteral("--headless") << QStringLiteral("--norestore") << QStringLiteral("--nolockcheck")
       << QStringLiteral("--nofirststartwizard");
  // PDF -> Word/Writer formats require writer_pdf_import so LibreOffice opens PDF in Writer instead of Draw
  const bool writerTarget = isWordOoxml(outExt) || outExt == QLatin1String("doc") || outExt == QLatin1String("dot") ||
                            isOdfWord(outExt) || outExt == QLatin1String("rtf");
  if (inExt == QLatin1String("pdf") && writerTarget) {
    args << QStringLiteral("--infilter=writer_pdf_import");
  }
  // HTML -> Word/Writer has the same trap: the default "HTML (StarWriter/Web)" module has no
  // Word export filter, so the conversion dies with "no export filter". Force Writer's own
  // HTML import (it also keeps inline data: images).
  if ((inExt == QLatin1String("html") || inExt == QLatin1String("htm")) && writerTarget) {
    args << QStringLiteral("--infilter=HTML (StarWriter)");
  }
  args << QStringLiteral("-env:UserInstallation=%1").arg(profileUrl);
  args << QStringLiteral("--convert-to") << outExt << QStringLiteral("--outdir") << tmpDir.path() << inPath;

  QProcess proc;
  proc.setProcessEnvironment(engineEnvironment());
  proc.start(lo, args);
  if (!proc.waitForStarted(15000)) {
    errorOut = localizeText(QStringLiteral("无法启动 LibreOffice（%1）: %2")).arg(lo, proc.errorString());
    return false;
  }
  const int loTimeoutMs = engineTimeoutMs(inPath);
  if (!waitForProcessCancellable(proc, loTimeoutMs)) {
    // Never leave an orphan soffice.bin behind: a timed-out conversion used to return while the
    // process kept running for hours (docs review R3-P1-05).
    killEngineTree(proc);
    proc.waitForFinished(2000);
    errorOut = (m_shuttingDown.load() || m_abortConversion.load())
                   ? localizeText(QStringLiteral("已取消"))
                   : localizeText(QStringLiteral("LibreOffice 转换超时（%1 秒），已终止进程")).arg(loTimeoutMs / 1000);
    return false;
  }
  const QString stderrText = cleanEngineOutput(QString::fromUtf8(proc.readAllStandardError()));
  if (proc.exitStatus() == QProcess::CrashExit) {
    errorOut = stderrText.isEmpty() ? localizeText(QStringLiteral("LibreOffice 进程崩溃"))
                                    : localizeText(QStringLiteral("LibreOffice 进程崩溃: %1")).arg(stderrText);
    return false;
  }
  if (proc.exitCode() != 0) {
    errorOut =
        stderrText.isEmpty()
            ? localizeText(QStringLiteral("LibreOffice 转换失败 (exit=%1)")).arg(proc.exitCode())
            : localizeText(QStringLiteral("LibreOffice 转换失败 (exit=%1): %2")).arg(proc.exitCode()).arg(stderrText);
    return false;
  }

  const QString expected = QDir(tmpDir.path()).filePath(QFileInfo(inPath).completeBaseName() + "." + outExt);
  if (!QFileInfo::exists(expected) || QFileInfo(expected).size() <= 0) {
    // Exit code 0 without output is what a locked/duplicate profile looks like.
    errorOut =
        localizeText(QStringLiteral("LibreOffice 未生成预期输出文件（可能被已运行的 LibreOffice 实例占用），请关闭 "
                                    "LibreOffice 后重试"));
    return false;
  }

  QFile::remove(outPath);
  if (!QFile::copy(expected, outPath)) {
    errorOut = localizeText(QStringLiteral("无法写入目标输出路径: %1")).arg(outPath);
    return false;
  }
  return true;
}
bool DocumentService::tryWindowsOfficeComConvert(const QString &inPath, const QString &inExt, const QString &outPath,
                                                 const QString &outExt, QString &errorOut) const {
#if defined(Q_OS_WIN)
  bool hasWordCom = false;
  bool hasExcelCom = false;
  bool hasPptCom = false;
  {
    QMutexLocker locker(&m_engineMutex);
    hasWordCom = m_hasWordCom;
    hasExcelCom = m_hasExcelCom;
    hasPptCom = m_hasPptCom;
  }
  if (!hasWordCom && !hasExcelCom && !hasPptCom)
    return false;
  const QString winIn =
      QDir::toNativeSeparators(QFileInfo(inPath).absoluteFilePath()).replace('\'', QStringLiteral("''"));
  const QString winOut =
      QDir::toNativeSeparators(QFileInfo(outPath).absoluteFilePath()).replace('\'', QStringLiteral("''"));

  const bool preferWps = inExt == QLatin1String("wps") || inExt == QLatin1String("wpt") ||
                         inExt == QLatin1String("et") || inExt == QLatin1String("ett") ||
                         inExt == QLatin1String("dps") || inExt == QLatin1String("dpt");

  const bool wordFamily = isWordOoxml(inExt) || inExt == "doc" || inExt == "dot" || inExt == "rtf" ||
                          isOdfWord(inExt) || inExt == "wps" || inExt == "wpt" || inExt == "html" ||
                          inExt == "htm" ||
                          (inExt == "pdf" && (isWordOoxml(outExt) || outExt == "doc" || outExt == "rtf"));
  const bool excelFamily = isExcelOoxml(inExt) || inExt == "xls" || inExt == "xlsb" || inExt == "xlt" ||
                           isOdfExcel(inExt) || inExt == "et" || inExt == "ett";
  const bool pptFamily = isPptOoxml(inExt) || inExt == "ppt" || inExt == "pps" || inExt == "pot" || isOdfPpt(inExt) ||
                         inExt == "dps" || inExt == "dpt";

  QString script;
  if (wordFamily && hasWordCom) {
    const int fmt = wordComFormatId(outExt);
    if (fmt < 0)
      return false;
    const QString progA = preferWps ? QStringLiteral("KWPS.Application") : QStringLiteral("Word.Application");
    const QString progB = preferWps ? QStringLiteral("Word.Application") : QStringLiteral("KWPS.Application");
    const QString saveStep =
        (outExt == QLatin1String("pdf") || outExt == QLatin1String("xps"))
            ? QStringLiteral("try { $doc.ExportAsFixedFormat('%1',%2) } catch { "
                             "try { $doc.SaveAs2('%1',%2) } catch { $doc.SaveAs('%1',%2) } }")
                  .arg(winOut)
                  .arg(fmt)
            : QStringLiteral("try { $doc.SaveAs2('%1',%2) } catch { $doc.SaveAs('%1',%2) }").arg(winOut).arg(fmt);
    script = QStringLiteral("$ErrorActionPreference='Stop'; $app=$null; $doc=$null; "
                            "try { "
                            "  try { $app=New-Object -ComObject %1 } catch { $app=New-Object -ComObject %2 }; "
                            "  $app.Visible=$false; try { $app.DisplayAlerts=0 } catch {}; "
                            "  $doc=$app.Documents.Open('%3',$false,$true); "
                            "  %4 "
                            "} finally { "
                            "  if ($doc) { try { $doc.Close($false) } catch {} }; "
                            "  if ($app) { try { $app.Quit() } catch {} } "
                            "}")
                 .arg(progA, progB, winIn, saveStep);
  } else if (excelFamily && hasExcelCom) {
    const QString progA = preferWps ? QStringLiteral("KET.Application") : QStringLiteral("Excel.Application");
    const QString progB = preferWps ? QStringLiteral("Excel.Application") : QStringLiteral("KET.Application");
    QString saveStep;
    if (outExt == QLatin1String("pdf") || outExt == QLatin1String("xps")) {
      const int fixedType = (outExt == QLatin1String("xps")) ? 1 : 0;
      saveStep = QStringLiteral("$wb.ExportAsFixedFormat(%1,'%2')").arg(fixedType).arg(winOut);
    } else {
      const int fmt = excelComFormatId(outExt);
      if (fmt < 0)
        return false;
      saveStep = QStringLiteral("$wb.SaveAs('%1',%2)").arg(winOut).arg(fmt);
    }
    script = QStringLiteral("$ErrorActionPreference='Stop'; $app=$null; $wb=$null; "
                            "try { "
                            "  try { $app=New-Object -ComObject %1 } catch { $app=New-Object -ComObject %2 }; "
                            "  $app.Visible=$false; try { $app.DisplayAlerts=$false } catch {}; "
                            "  $wb=$app.Workbooks.Open('%3',$null,$true); "
                            "  %4 "
                            "} finally { "
                            "  if ($wb) { try { $wb.Close($false) } catch {} }; "
                            "  if ($app) { try { $app.Quit() } catch {} } "
                            "}")
                 .arg(progA, progB, winIn, saveStep);
  } else if (pptFamily && hasPptCom) {
    const int fmt = pptComFormatId(outExt);
    if (fmt < 0)
      return false;
    const QString progA = preferWps ? QStringLiteral("KWPP.Application") : QStringLiteral("PowerPoint.Application");
    const QString progB = preferWps ? QStringLiteral("PowerPoint.Application") : QStringLiteral("KWPP.Application");
    script = QStringLiteral("$ErrorActionPreference='Stop'; $app=$null; $p=$null; "
                            "try { "
                            "  try { $app=New-Object -ComObject %1 } catch { $app=New-Object -ComObject %2 }; "
                            "  try { $app.DisplayAlerts=1 } catch {}; "
                            "  $p=$app.Presentations.Open('%3',$true,$false,$false); "
                            "  $p.SaveAs('%4',%5) "
                            "} finally { "
                            "  if ($p) { try { $p.Close() } catch {} }; "
                            "  if ($app) { try { $app.Quit() } catch {} } "
                            "}")
                 .arg(progA, progB, winIn, winOut)
                 .arg(fmt);
  } else {
    return false;
  }

  // Encode as UTF-16LE Base64 for PowerShell -EncodedCommand (100% immune to Unicode/symbol escaping)
  const QByteArray utf16Bytes(reinterpret_cast<const char *>(script.utf16()),
                              script.size() * static_cast<qsizetype>(sizeof(char16_t)));
  const QString encodedCmd = QString::fromLatin1(utf16Bytes.toBase64());

  QProcess proc;
  proc.setProcessChannelMode(QProcess::MergedChannels);
  proc.setProcessEnvironment(engineEnvironment());
  proc.start(QStringLiteral("powershell.exe"), QStringList()
                                                   << QStringLiteral("-NoProfile") << QStringLiteral("-NonInteractive")
                                                   << QStringLiteral("-ExecutionPolicy") << QStringLiteral("Bypass")
                                                   << QStringLiteral("-EncodedCommand") << encodedCmd);
  if (!proc.waitForStarted(15000)) {
    errorOut = localizeText(QStringLiteral("无法启动 PowerShell: %1")).arg(proc.errorString());
    return false;
  }
  // PDF Reflow, long Word documents and large inputs legitimately need more than
  // one minute: 3 minutes for PDF import, otherwise the size-scaled budget.
  const int comTimeoutMs = engineTimeoutMs(inPath, inExt == QLatin1String("pdf") ? 180000 : 0);
  if (!waitForProcessCancellable(proc, comTimeoutMs)) {
    killEngineTree(proc);
    proc.waitForFinished(2000);
    errorOut = (m_shuttingDown.load() || m_abortConversion.load())
                   ? localizeText(QStringLiteral("已取消"))
                   : localizeText(QStringLiteral("Office COM 转换超时（%1 秒），已终止进程")).arg(comTimeoutMs / 1000);
    return false;
  }
  if (proc.exitCode() != 0 || !QFileInfo::exists(outPath) || QFileInfo(outPath).size() == 0) {
    // PowerShell writes a CLIXML document to redirected stderr; decode it into a readable
    // message instead of dumping the XML into the task details pane.
    const QString output = cleanEngineOutput(QString::fromUtf8(proc.readAllStandardOutput()));
    errorOut =
        output.isEmpty() ? localizeText(QStringLiteral("Office COM 转换失败 (exit=%1)")).arg(proc.exitCode()) : output;
    return false;
  }
  return true;
#else
  Q_UNUSED(inPath);
  Q_UNUSED(inExt);
  Q_UNUSED(outPath);
  Q_UNUSED(outExt);
  Q_UNUSED(errorOut);
  return false;
#endif
}

} // namespace FFChan
