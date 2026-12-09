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
#include <yaml-cpp/yaml.h>

#ifdef FFCHAN_HAS_QT_PDF
#include <QPdfDocument>
#include <QPdfSelection>
#endif
#include "services/document/DocumentInternals.h"

namespace FFChan {

using namespace document;

bool DocumentService::tryWineOfficeConvert(const QString &inPath, const QString &inExt, const QString &outPath,
                                           const QString &outExt, QString &errorOut) const {
#if defined(Q_OS_LINUX)
  QString wineBin;
  QString winePrefix;
  QString wineOfficeName;
  {
    QMutexLocker locker(&m_engineMutex);
    wineBin = m_wineBin;
    winePrefix = m_winePrefix;
    wineOfficeName = m_wineOfficeName;
  }
  if (wineBin.isEmpty() || winePrefix.isEmpty() || wineOfficeName.isEmpty())
    return false;

  const bool isKingsoftFormat = inExt == QLatin1String("wps") || inExt == QLatin1String("wpt") ||
                                inExt == QLatin1String("et") || inExt == QLatin1String("ett") ||
                                inExt == QLatin1String("dps") || inExt == QLatin1String("dpt");
  if (isKingsoftFormat && !wineOfficeName.contains(QStringLiteral("WPS"), Qt::CaseInsensitive)) {
    return false;
  }

  // Do not feed PDF into Wine Word COM: Word PDF Reflow is unreliable under Wine and may open raw %PDF bytes as garbled
  // text.
  const bool wordFamily = isWordOoxml(inExt) || inExt == QLatin1String("doc") || inExt == QLatin1String("dot") ||
                          inExt == QLatin1String("rtf") || isOdfWord(inExt) || inExt == QLatin1String("wps") ||
                          inExt == QLatin1String("wpt") || inExt == QLatin1String("html") ||
                          inExt == QLatin1String("htm");
  const bool excelFamily = isExcelOoxml(inExt) || inExt == QLatin1String("xls") || inExt == QLatin1String("xlsb") ||
                           inExt == QLatin1String("xlt") || isOdfExcel(inExt) || inExt == QLatin1String("et") ||
                           inExt == QLatin1String("ett");
  const bool pptFamily = isPptOoxml(inExt) || inExt == QLatin1String("ppt") || inExt == QLatin1String("pps") ||
                         inExt == QLatin1String("pot") || isOdfPpt(inExt) || inExt == QLatin1String("dps") ||
                         inExt == QLatin1String("dpt");

  auto toWinePath = [&](const QString &posixPath) -> QString {
    const QString abs = QFileInfo(posixPath).absoluteFilePath();
    const QString wp = QStandardPaths::findExecutable(QStringLiteral("winepath"));
    if (!wp.isEmpty()) {
      QProcess p;
      QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
      env.insert(QStringLiteral("WINEPREFIX"), winePrefix);
      env.insert(QStringLiteral("WINEDEBUG"), QStringLiteral("-all"));
      p.setProcessEnvironment(env);
      p.start(wp, QStringList() << QStringLiteral("-w") << abs);
      if (p.waitForFinished(5000) && p.exitCode() == 0) {
        const QString out = QString::fromUtf8(p.readAllStandardOutput()).trimmed();
        if (!out.isEmpty())
          return out;
      }
    }
    QString fallback = QStringLiteral("Z:") + abs;
    fallback.replace(QLatin1Char('/'), QLatin1Char('\\'));
    return fallback;
  };

  // Stage input & output in C:\users\Public\Documents\ with pure-ASCII names to avoid
  // Wine Z:\ Protected View, C:\windows\temp restrictions, and Unicode/long-path COM issues.
  const QString wineTempDir = QDir(winePrefix).filePath(QStringLiteral("drive_c/users/Public/Documents"));
  QDir().mkpath(wineTempDir);
  static std::atomic<quint64> wineSeq{0};
  const QString tag = QStringLiteral("ffchan_%1_%2").arg(QCoreApplication::applicationPid()).arg(++wineSeq);
  const QString stageInPosix = QDir(wineTempDir).filePath(tag + QStringLiteral("_in.") + inExt);
  const QString stageOutPosix = QDir(wineTempDir).filePath(tag + QStringLiteral("_out.") + outExt);
  QFile::remove(stageInPosix);
  QFile::remove(stageOutPosix);
  if (!QFile::copy(inPath, stageInPosix)) {
    errorOut = localizeText(QStringLiteral("无法复制输入文件到 Wine 临时目录: %1")).arg(stageInPosix);
    return false;
  }
  struct StageCleanup {
    QString a, b;
    ~StageCleanup() {
      QFile::remove(a);
      QFile::remove(b);
    }
  } cleanup{stageInPosix, stageOutPosix};

  const QString winIn = QStringLiteral("C:\\users\\Public\\Documents\\%1_in.%2").arg(tag, inExt);
  const QString winOut = QStringLiteral("C:\\users\\Public\\Documents\\%1_out.%2").arg(tag, outExt);
  const QString visVal = QStringLiteral("False");
  QString vbs;

  if (wordFamily && m_hasWineWord) {
    const int fmt = wordComFormatId(outExt);
    if (fmt < 0)
      return false;
    const QString saveStep = (outExt == QLatin1String("pdf")) ? QStringLiteral("Err.Clear\r\n"
                                                                               "doc.ExportAsFixedFormat \"%1\", 17\r\n"
                                                                               "If Err.Number <> 0 Then\r\n"
                                                                               "  Err.Clear\r\n"
                                                                               "  doc.SaveAs2 \"%1\", 17\r\n"
                                                                               "  If Err.Number <> 0 Then\r\n"
                                                                               "    Err.Clear\r\n"
                                                                               "    doc.SaveAs \"%1\", 17\r\n"
                                                                               "  End If\r\n"
                                                                               "End If\r\n")
                                                                    .arg(winOut)
                                                              : QStringLiteral("Err.Clear\r\n"
                                                                               "doc.SaveAs2 \"%1\", %2\r\n"
                                                                               "If Err.Number <> 0 Then\r\n"
                                                                               "  Err.Clear\r\n"
                                                                               "  doc.SaveAs \"%1\", %2\r\n"
                                                                               "End If\r\n")
                                                                    .arg(winOut)
                                                                    .arg(fmt);
    vbs = QStringLiteral(
              "On Error Resume Next\r\n"
              "Dim app, docs, doc, code, i\r\n"
              "Set app = CreateObject(\"Word.Application\")\r\n"
              "If app Is Nothing Then Err.Clear : Set app = CreateObject(\"KWPS.Application\")\r\n"
              "If app Is Nothing Then\r\n"
              "  WScript.Echo \"ERR: CreateObject Word/KWPS failed: \" & Err.Number & \" \" & Err.Description\r\n"
              "  WScript.Quit 2\r\n"
              "End If\r\n"
              "app.Visible = %3\r\n"
              "app.DisplayAlerts = 0\r\n"
              "app.AutomationSecurity = 3\r\n"
              "For i = 1 To 15\r\n"
              "  Err.Clear\r\n"
              "  Set docs = app.Documents\r\n"
              "  If Not (docs Is Nothing) Then Exit For\r\n"
              "  WScript.Sleep 200\r\n"
              "Next\r\n"
              "Err.Clear\r\n"
              "Set doc = docs.Open(\"%1\", False, True, False)\r\n"
              "If doc Is Nothing Then\r\n"
              "  Err.Clear\r\n"
              "  docs.Open \"%1\"\r\n"
              "  If docs.Count > 0 Then Set doc = docs.Item(1)\r\n"
              "  If doc Is Nothing Then Set doc = app.ActiveDocument\r\n"
              "End If\r\n"
              "If doc Is Nothing Then\r\n"
              "  WScript.Echo \"ERR: Documents.Open failed: \" & Err.Number & \" \" & Err.Description & \" (count=\" & "
              "docs.Count & \")\"\r\n"
              "  app.Quit : WScript.Quit 3\r\n"
              "End If\r\n"
              "%2"
              "code = Err.Number\r\n"
              "If code <> 0 Then WScript.Echo \"ERR: Save/Export failed: \" & code & \" \" & Err.Description\r\n"
              "doc.Close False\r\n"
              "app.Quit\r\n"
              "If code <> 0 Then WScript.Quit 4\r\n")
              .arg(winIn, saveStep, visVal);
  } else if (excelFamily && m_hasWineExcel) {
    QString saveStep;
    if (outExt == QLatin1String("pdf")) {
      saveStep = QStringLiteral("Err.Clear\r\nwb.ExportAsFixedFormat 0, \"%1\"\r\n").arg(winOut);
    } else {
      const int fmt = excelComFormatId(outExt);
      if (fmt < 0)
        return false;
      saveStep = QStringLiteral("Err.Clear\r\nwb.SaveAs \"%1\", %2\r\n").arg(winOut).arg(fmt);
    }
    vbs = QStringLiteral(
              "On Error Resume Next\r\n"
              "Dim app, wbs, wb, code, i\r\n"
              "Set app = CreateObject(\"Excel.Application\")\r\n"
              "If app Is Nothing Then Err.Clear : Set app = CreateObject(\"KET.Application\")\r\n"
              "If app Is Nothing Then\r\n"
              "  WScript.Echo \"ERR: CreateObject Excel/KET failed: \" & Err.Number & \" \" & Err.Description\r\n"
              "  WScript.Quit 2\r\n"
              "End If\r\n"
              "app.Visible = False\r\n"
              "app.DisplayAlerts = False\r\n"
              "For i = 1 To 15\r\n"
              "  Err.Clear\r\n"
              "  Set wbs = app.Workbooks\r\n"
              "  If Not (wbs Is Nothing) Then Exit For\r\n"
              "  WScript.Sleep 200\r\n"
              "Next\r\n"
              "Err.Clear\r\n"
              "Set wb = wbs.Open(\"%1\", 0, True)\r\n"
              "If wb Is Nothing Then Err.Clear : Set wb = wbs.Open(\"%1\")\r\n"
              "If wb Is Nothing Then\r\n"
              "  WScript.Echo \"ERR: Workbooks.Open failed: \" & Err.Number & \" \" & Err.Description\r\n"
              "  app.Quit : WScript.Quit 3\r\n"
              "End If\r\n"
              "%2"
              "code = Err.Number\r\n"
              "If code <> 0 Then WScript.Echo \"ERR: Save/Export failed: \" & code & \" \" & Err.Description\r\n"
              "wb.Close False\r\n"
              "app.Quit\r\n"
              "If code <> 0 Then WScript.Quit 4\r\n")
              .arg(winIn, saveStep);
  } else if (pptFamily && m_hasWinePpt) {
    const int fmt = pptComFormatId(outExt);
    if (fmt < 0)
      return false;
    vbs = QStringLiteral(
              "On Error Resume Next\r\n"
              "Dim app, pres, p, code, i\r\n"
              "Set app = CreateObject(\"PowerPoint.Application\")\r\n"
              "If app Is Nothing Then Err.Clear : Set app = CreateObject(\"KWPP.Application\")\r\n"
              "If app Is Nothing Then\r\n"
              "  WScript.Echo \"ERR: CreateObject PowerPoint/KWPP failed: \" & Err.Number & \" \" & Err.Description\r\n"
              "  WScript.Quit 2\r\n"
              "End If\r\n"
              "For i = 1 To 15\r\n"
              "  Err.Clear\r\n"
              "  Set pres = app.Presentations\r\n"
              "  If Not (pres Is Nothing) Then Exit For\r\n"
              "  WScript.Sleep 200\r\n"
              "Next\r\n"
              "Err.Clear\r\n"
              "Set p = pres.Open(\"%1\", -1, 0, 0)\r\n"
              "If p Is Nothing Then Err.Clear : Set p = pres.Open(\"%1\")\r\n"
              "If p Is Nothing Then\r\n"
              "  WScript.Echo \"ERR: Presentations.Open failed: \" & Err.Number & \" \" & Err.Description\r\n"
              "  app.Quit : WScript.Quit 3\r\n"
              "End If\r\n"
              "Err.Clear\r\n"
              "p.SaveAs \"%2\", %3\r\n"
              "code = Err.Number\r\n"
              "If code <> 0 Then WScript.Echo \"ERR: SaveAs failed: \" & code & \" \" & Err.Description\r\n"
              "p.Close\r\n"
              "app.Quit\r\n"
              "If code <> 0 Then WScript.Quit 4\r\n")
              .arg(winIn, winOut)
              .arg(fmt);
  } else {
    return false;
  }

  QTemporaryDir tmpDir;
  if (!tmpDir.isValid())
    return false;
  const QString vbsPath = QDir(tmpDir.path()).filePath(QStringLiteral("convert.vbs"));
  QFile f(vbsPath);
  if (!f.open(QIODevice::WriteOnly))
    return false;
  // Write UTF-16LE with BOM so Wine cscript handles Unicode/Chinese paths accurately
  const unsigned char bom[2] = {0xFF, 0xFE};
  f.write(reinterpret_cast<const char *>(bom), 2);
  f.write(reinterpret_cast<const char *>(vbs.utf16()), vbs.size() * static_cast<qint64>(sizeof(char16_t)));
  f.close();

  const QString vbsWinPath = toWinePath(vbsPath);
  auto runCscript = [&](const QString &cscriptCmd, int &exitCodeOut, QString &outputOut) -> bool {
    QProcess proc;
    proc.setProcessChannelMode(QProcess::MergedChannels);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("WINEPREFIX"), winePrefix);
    env.insert(QStringLiteral("WINEDEBUG"), QStringLiteral("-all"));
    env.insert(QStringLiteral("DXVK_LOG_LEVEL"), QStringLiteral("none"));
    proc.setProcessEnvironment(engineEnvironment(env));
    proc.start(wineBin, QStringList() << cscriptCmd << QStringLiteral("//Nologo") << vbsWinPath);
    if (!proc.waitForStarted(15000)) {
      exitCodeOut = -1;
      outputOut = localizeText(QStringLiteral("无法启动 Wine: %1")).arg(proc.errorString());
      return false;
    }
    const int wineTimeoutMs = engineTimeoutMs(inPath, 90000);
    if (!waitForProcessCancellable(proc, wineTimeoutMs)) {
      killEngineTree(proc);
      proc.waitForFinished(2000);
      exitCodeOut = -1;
      outputOut = (m_shuttingDown.load() || m_abortConversion.load())
                      ? localizeText(QStringLiteral("已取消"))
                      : localizeText(QStringLiteral("Wine cscript 超时 (%1s)")).arg(wineTimeoutMs / 1000);
      return false;
    }
    exitCodeOut = proc.exitCode();
    outputOut = QString::fromUtf8(proc.readAllStandardOutput()).trimmed();
    return exitCodeOut == 0 && QFileInfo::exists(stageOutPosix) && QFileInfo(stageOutPosix).size() > 0;
  };

  int exitCode = 0;
  QString outText;
  bool converted = runCscript(QStringLiteral("cscript"), exitCode, outText);

  // On 64-bit prefixes running 32-bit Office/WPS, retry via 32-bit syswow64\cscript.exe
  if (!converted) {
    const QString wow64Cscript = QDir(winePrefix).filePath(QStringLiteral("drive_c/windows/syswow64/cscript.exe"));
    if (exitCode == 2 && QFileInfo::exists(wow64Cscript)) {
      int wowCode = 0;
      QString wowOut;
      if (runCscript(QStringLiteral("C:\\windows\\syswow64\\cscript.exe"), wowCode, wowOut)) {
        converted = true;
      } else {
        if (!wowOut.isEmpty())
          outText = std::move(wowOut);
        exitCode = wowCode;
      }
    }
  }

  if (converted) {
    QFile::remove(outPath);
    if (QFile::copy(stageOutPosix, outPath) && QFileInfo::exists(outPath) && QFileInfo(outPath).size() > 0) {
      return true;
    }
    errorOut = localizeText(QStringLiteral("无法将 Wine 转换结果写入目标路径: %1")).arg(outPath);
    return false;
  }

  errorOut =
      outText.isEmpty()
          ? localizeText(QStringLiteral("Wine Office 转换失败 (exit=%1, prefix=%2)")).arg(exitCode).arg(winePrefix)
          : localizeText(QStringLiteral("Wine Office 转换失败 (exit=%1): %2")).arg(exitCode).arg(outText);
  return false;
#else
  Q_UNUSED(inPath);
  Q_UNUSED(inExt);
  Q_UNUSED(outPath);
  Q_UNUSED(outExt);
  Q_UNUSED(errorOut);
  return false;
#endif
}
bool DocumentService::tryLinuxWpsConvert(const QString &inPath, const QString &inExt, const QString &outPath,
                                         const QString &outExt, QString &errorOut) const {
#if defined(Q_OS_LINUX)
  QString wpsPython;
  bool hasPyRpc = false;
  {
    QMutexLocker locker(&m_engineMutex);
    wpsPython = m_linuxWpsPython;
    hasPyRpc = !m_linuxWpsPath.isEmpty() && m_hasLinuxWpsPyRpc;
  }
  if (!hasPyRpc)
    return false;
  const QString py3 = wpsPython.isEmpty() ? QStandardPaths::findExecutable(QStringLiteral("python3")) : wpsPython;
  if (py3.isEmpty())
    return false;

  const bool wordFamily = isWordOoxml(inExt) || inExt == QLatin1String("doc") || inExt == QLatin1String("dot") ||
                          inExt == QLatin1String("rtf") || isOdfWord(inExt) || inExt == QLatin1String("wps") ||
                          inExt == QLatin1String("wpt") || inExt == QLatin1String("html") ||
                          inExt == QLatin1String("htm");
  const bool excelFamily = isExcelOoxml(inExt) || inExt == QLatin1String("xls") || inExt == QLatin1String("xlsb") ||
                           inExt == QLatin1String("xlt") || isOdfExcel(inExt) || inExt == QLatin1String("et") ||
                           inExt == QLatin1String("ett");
  const bool pptFamily = isPptOoxml(inExt) || inExt == QLatin1String("ppt") || inExt == QLatin1String("pps") ||
                         inExt == QLatin1String("pot") || isOdfPpt(inExt) || inExt == QLatin1String("dps") ||
                         inExt == QLatin1String("dpt");

  QString kind;
  int fmt = -1;
  if (wordFamily) {
    kind = QStringLiteral("wps");
    fmt = wordComFormatId(outExt);
  } else if (excelFamily) {
    kind = QStringLiteral("et");
    fmt = (outExt == QLatin1String("pdf")) ? 0 : excelComFormatId(outExt);
  } else if (pptFamily) {
    kind = QStringLiteral("wpp");
    fmt = pptComFormatId(outExt);
  }
  if (kind.isEmpty() || fmt < 0)
    return false;

  static const QString pyScript = QStringLiteral(
      "import os, sys\n"
      "kind, src, dst, out_ext, fmt = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4], int(sys.argv[5])\n"
      "def ok_file(p):\n"
      "    return os.path.exists(p) and os.path.getsize(p) > 0\n"
      "try:\n"
      "    if kind == 'wps':\n"
      "        from pywpsrpc.rpcwpsapi import createWpsRpcInstance\n"
      "        hr, rpc = createWpsRpcInstance()\n"
      "        if hr != 0 or rpc is None: print(f'createWpsRpcInstance failed: {hr}'); os._exit(2)\n"
      "        hr, app = rpc.getWpsApplication()\n"
      "        if hr != 0 or app is None: print(f'getWpsApplication failed: {hr}'); os._exit(2)\n"
      "        try: app.Visible = False\n"
      "        except Exception: pass\n"
      "        try: app.DisplayAlerts = 0\n"
      "        except Exception: pass\n"
      "        hr, doc = app.Documents.Open(src, ReadOnly=True)\n"
      "        if hr != 0 or doc is None: app.Quit(); print(f'Documents.Open failed: {hr}'); os._exit(3)\n"
      "        if out_ext == 'pdf': hr = doc.ExportAsFixedFormat(dst, 17)\n"
      "        else: hr = doc.SaveAs2(dst, FileFormat=fmt)\n"
      "        try: doc.Close(0)\n"
      "        except Exception: pass\n"
      "        try: app.Quit()\n"
      "        except Exception: pass\n"
      "        if not ok_file(dst): print(f'WPS save/export failed: {hr}'); os._exit(4)\n"
      "    elif kind == 'et':\n"
      "        from pywpsrpc.rpcetapi import createEtRpcInstance\n"
      "        hr, rpc = createEtRpcInstance()\n"
      "        if hr != 0 or rpc is None: print(f'createEtRpcInstance failed: {hr}'); os._exit(2)\n"
      "        hr, app = rpc.getEtApplication()\n"
      "        if hr != 0 or app is None: print(f'getEtApplication failed: {hr}'); os._exit(2)\n"
      "        try: app.Visible = False\n"
      "        except Exception: pass\n"
      "        try: app.DisplayAlerts = False\n"
      "        except Exception: pass\n"
      "        hr, wb = app.Workbooks.Open(src, ReadOnly=True)\n"
      "        if hr != 0 or wb is None: app.Quit(); print(f'Workbooks.Open failed: {hr}'); os._exit(3)\n"
      "        if out_ext == 'pdf': hr = wb.ExportAsFixedFormat(0, dst)\n"
      "        else: hr = wb.SaveAs(dst, FileFormat=fmt)\n"
      "        try: wb.Close(False)\n"
      "        except Exception: pass\n"
      "        try: app.Quit()\n"
      "        except Exception: pass\n"
      "        if not ok_file(dst): print(f'ET save/export failed: {hr}'); os._exit(4)\n"
      "    elif kind == 'wpp':\n"
      "        from pywpsrpc.rpcwppapi import createWppRpcInstance\n"
      "        hr, rpc = createWppRpcInstance()\n"
      "        if hr != 0 or rpc is None: print(f'createWppRpcInstance failed: {hr}'); os._exit(2)\n"
      "        hr, app = rpc.getWppApplication()\n"
      "        if hr != 0 or app is None: print(f'getWppApplication failed: {hr}'); os._exit(2)\n"
      "        try: app.Visible = 0\n"
      "        except Exception: pass\n"
      "        try: app.DisplayAlerts = 0\n"
      "        except Exception: pass\n"
      "        hr, p = app.Presentations.Open(src, ReadOnly=1, Untitled=0, WithWindow=0)\n"
      "        if hr != 0 or p is None: app.Quit(); print(f'Presentations.Open failed: {hr}'); os._exit(3)\n"
      "        hr = p.SaveAs(dst, fmt)\n"
      "        try: p.Close()\n"
      "        except Exception: pass\n"
      "        try: app.Quit()\n"
      "        except Exception: pass\n"
      "        if not ok_file(dst): print(f'WPP save failed: {hr}'); os._exit(4)\n"
      "    os._exit(0)\n"
      "except Exception as exc:\n"
      "    print(f'pywpsrpc error: {exc}')\n"
      "    os._exit(5)\n");

  QProcess proc;
  proc.setProcessChannelMode(QProcess::MergedChannels);
  proc.setProcessEnvironment(engineEnvironment());
  const QStringList pyArgs = {QStringLiteral("-c"),
                              pyScript,
                              kind,
                              QFileInfo(inPath).absoluteFilePath(),
                              QFileInfo(outPath).absoluteFilePath(),
                              outExt,
                              QString::number(fmt)};
  proc.start(py3, pyArgs);
  if (!proc.waitForStarted(15000)) {
    errorOut = localizeText(QStringLiteral("无法启动 Linux WPS 转换进程: %1")).arg(proc.errorString());
    return false;
  }
  const int wpsTimeoutMs = engineTimeoutMs(inPath);
  if (!waitForProcessCancellable(proc, wpsTimeoutMs)) {
    killEngineTree(proc);
    proc.waitForFinished(2000);
    errorOut = (m_shuttingDown.load() || m_abortConversion.load())
                   ? localizeText(QStringLiteral("已取消"))
                   : localizeText(QStringLiteral("Linux WPS 转换超时（%1 秒），已终止进程")).arg(wpsTimeoutMs / 1000);
    return false;
  }
  if (proc.exitStatus() == QProcess::CrashExit || proc.exitCode() != 0 || !QFileInfo::exists(outPath) ||
      QFileInfo(outPath).size() == 0) {
    const QString out = QString::fromUtf8(proc.readAllStandardOutput()).trimmed();
    if (!out.isEmpty()) {
      errorOut = out;
    } else if (proc.exitStatus() == QProcess::CrashExit) {
      errorOut = localizeText(QStringLiteral("Linux WPS 转换进程崩溃"));
    } else {
      errorOut = localizeText(QStringLiteral("Linux WPS 转换失败 (exit=%1)")).arg(proc.exitCode());
    }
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
