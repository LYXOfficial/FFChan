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
#include <QDirIterator>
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
#include <QSettings>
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

namespace document {

bool isExecutableFile(const QString &path) {
  const QFileInfo fi(path);
  if (!fi.exists() || !fi.isFile())
    return false;
#if defined(Q_OS_WIN)
  return true;
#else
  return fi.isExecutable();
#endif
}

} // namespace document

void DocumentService::detectEnginesInternal(bool heavyProbe) {
  Q_UNUSED(heavyProbe);
  const QString portableRoot = AppPaths::dataDirectory();
  const QString appDir = QCoreApplication::applicationDirPath();
  const QStringList searchRoots = {portableRoot, appDir};

  auto findFirstExisting = [](const QStringList &candidates) -> QString {
    for (const QString &c : candidates) {
      // A directory or non-executable file must never be reported as a ready engine
      // (docs review D29/DOCE3-15).
      if (!c.isEmpty() && isExecutableFile(c))
        return c;
    }
    return QString();
  };

#if defined(Q_OS_WIN)
  auto findWingetExe = [](const QString &exeName, const QString &pkgPattern) -> QString {
    QString localApp = qEnvironmentVariable("LOCALAPPDATA").trimmed();
    if (localApp.isEmpty())
      localApp = QDir::homePath() + QStringLiteral("/AppData/Local");
    const QDir base(localApp);
    const QString linkExe = base.filePath(QStringLiteral("Microsoft/WinGet/Links/") + exeName);
    if (isExecutableFile(linkExe))
      return linkExe;
    const QDir pkgRoot(base.filePath(QStringLiteral("Microsoft/WinGet/Packages")));
    if (!pkgRoot.exists())
      return {};
    const QStringList pkgDirs = pkgRoot.entryList(QStringList{pkgPattern}, QDir::Dirs | QDir::NoDotAndDotDot);
    QString fallback;
    for (const QString &pkgName : pkgDirs) {
      QDirIterator it(pkgRoot.filePath(pkgName), QStringList{exeName}, QDir::Files, QDirIterator::Subdirectories);
      while (it.hasNext()) {
        const QString hit = it.next();
        if (!isExecutableFile(hit))
          continue;
        if (QFileInfo(hit).absolutePath().endsWith(QStringLiteral("/bin"), Qt::CaseInsensitive) ||
            QFileInfo(hit).absolutePath().endsWith(QStringLiteral("/program"), Qt::CaseInsensitive))
          return hit;
        if (fallback.isEmpty())
          fallback = hit;
      }
    }
    return fallback;
  };
#endif

  // 1. LibreOffice: manual path -> portable bundle -> PATH / system locations
  QString lo;
  const QString manualLo = getSetting("doc/libreoffice-path").trimmed();
  if (!manualLo.isEmpty() && isExecutableFile(manualLo)) {
    lo = manualLo;
  }
  if (lo.isEmpty()) {
    QStringList portableLo;
    for (const QString &root : searchRoots) {
      if (root.isEmpty())
        continue;
      const QDir d(root);
#if defined(Q_OS_WIN)
      portableLo << d.filePath(QStringLiteral("libreoffice/program/soffice.exe"))
                 << d.filePath(QStringLiteral("libreoffice/App/libreoffice/program/soffice.exe"));
#else
      portableLo << d.filePath(QStringLiteral("libreoffice/libreoffice.AppImage"))
                 << d.filePath(QStringLiteral("libreoffice/program/soffice"))
                 << d.filePath(QStringLiteral("libreoffice/soffice"));
#endif
    }
    lo = findFirstExisting(portableLo);
  }
  if (lo.isEmpty())
    lo = QStandardPaths::findExecutable(QStringLiteral("soffice"));
  if (lo.isEmpty())
    lo = QStandardPaths::findExecutable(QStringLiteral("libreoffice"));
#if defined(Q_OS_WIN)
  if (lo.isEmpty()) {
    QString localApp = qEnvironmentVariable("LOCALAPPDATA").trimmed();
    if (localApp.isEmpty())
      localApp = QDir::homePath() + QStringLiteral("/AppData/Local");
    const QStringList winCandidates = {QStringLiteral("C:/Program Files/LibreOffice/program/soffice.exe"),
                                       QStringLiteral("C:/Program Files (x86)/LibreOffice/program/soffice.exe"),
                                       localApp + QStringLiteral("/Programs/LibreOffice/program/soffice.exe")};
    lo = findFirstExisting(winCandidates);
  }
  if (lo.isEmpty())
    lo = findWingetExe(QStringLiteral("soffice.exe"), QStringLiteral("*libreoffice*"));
#elif defined(Q_OS_MAC)
  if (lo.isEmpty()) {
    // Finder installs land in /Applications, but a per-user install (and the
    // Homebrew cask for a non-admin account) drops the bundle into
    // ~/Applications; both are invisible to QStandardPaths::findExecutable()
    // because Contents/MacOS is not on PATH.
    const QString home = QDir::homePath();
    const QStringList macCandidates = {
        QStringLiteral("/Applications/LibreOffice.app/Contents/MacOS/soffice"),
        QDir(home).filePath(QStringLiteral("Applications/LibreOffice.app/Contents/MacOS/soffice")),
        QStringLiteral("/opt/homebrew/bin/soffice"),
        QStringLiteral("/usr/local/bin/soffice"),
    };
    lo = findFirstExisting(macCandidates);
  }
#endif

  // 2. Pandoc: manual path -> portable bundle -> PATH / system locations
  QString pd;
  const QString manualPd = getSetting("doc/pandoc-path").trimmed();
  if (!manualPd.isEmpty() && isExecutableFile(manualPd)) {
    pd = manualPd;
  }
  if (pd.isEmpty()) {
    QStringList portablePd;
    for (const QString &root : searchRoots) {
      if (root.isEmpty())
        continue;
      const QDir d(root);
#if defined(Q_OS_WIN)
      portablePd << d.filePath(QStringLiteral("pandoc/pandoc.exe"))
                 << d.filePath(QStringLiteral("pandoc/bin/pandoc.exe"));
#else
      portablePd << d.filePath(QStringLiteral("pandoc/bin/pandoc")) << d.filePath(QStringLiteral("pandoc/pandoc"));
#endif
    }
    pd = findFirstExisting(portablePd);
  }
  if (pd.isEmpty())
    pd = QStandardPaths::findExecutable(QStringLiteral("pandoc"));
#if defined(Q_OS_WIN)
  if (pd.isEmpty()) {
    const QString localApp = qEnvironmentVariable("LOCALAPPDATA");
    const QStringList winPandoc = {localApp + QStringLiteral("/Pandoc/pandoc.exe"),
                                   QStringLiteral("C:/Program Files/Pandoc/pandoc.exe")};
    pd = findFirstExisting(winPandoc);
  }
  if (pd.isEmpty())
    pd = findWingetExe(QStringLiteral("pandoc.exe"), QStringLiteral("*pandoc*"));
#elif defined(Q_OS_MAC)
  if (pd.isEmpty()) {
    // Finder-launched apps inherit a minimal PATH, so a Homebrew pandoc in
    // /usr/local/bin (Intel) or /opt/homebrew/bin (Apple Silicon) is invisible
    // to findExecutable().
    pd = findFirstExisting({QStringLiteral("/opt/homebrew/bin/pandoc"),
                            QStringLiteral("/usr/local/bin/pandoc")});
  }
#endif

  QString ppm = QStandardPaths::findExecutable(QStringLiteral("pdftoppm"));
#if defined(Q_OS_WIN)
  if (ppm.isEmpty())
    ppm = findWingetExe(QStringLiteral("pdftoppm.exe"), QStringLiteral("*poppler*"));
#endif

  QString officeName;
  bool hasWord = false;
  bool hasExcel = false;
  bool hasPpt = false;
#if defined(Q_OS_WIN)
  auto progIdExists = [](const QString &progId) {
    QSettings reg(QStringLiteral("HKEY_CLASSES_ROOT\\%1\\CLSID").arg(progId), QSettings::NativeFormat);
    return !reg.value(QStringLiteral(".")).toString().isEmpty();
  };
  const bool msWord = progIdExists(QStringLiteral("Word.Application"));
  const bool msExcel = progIdExists(QStringLiteral("Excel.Application"));
  const bool msPpt = progIdExists(QStringLiteral("PowerPoint.Application"));
  const bool wpsWord = progIdExists(QStringLiteral("KWPS.Application"));
  const bool wpsExcel = progIdExists(QStringLiteral("KET.Application"));
  const bool wpsPpt = progIdExists(QStringLiteral("KWPP.Application"));
  hasWord = msWord || wpsWord;
  hasExcel = msExcel || wpsExcel;
  hasPpt = msPpt || wpsPpt;
  if (msWord || msExcel || msPpt)
    officeName = QStringLiteral("Microsoft Office");
  else if (wpsWord || wpsExcel || wpsPpt)
    officeName = QStringLiteral("WPS Office");
#endif

  // 3. Wine Office / WPS & Linux native WPS (Linux only)
  QString wineBin;
  QString winePrefix;
  QString wineOfficeName;
  bool hasWineWord = false;
  bool hasWineExcel = false;
  bool hasWinePpt = false;
  bool wineComOk = false;
  QString linuxWpsPath;
  QString linuxWpsPython;
  bool hasLinuxWpsPyRpc = false;

#if defined(Q_OS_LINUX)
  // 3a. Wine binary
  const QString manualWineBin = getSetting("doc/wine-bin").trimmed();
  if (!manualWineBin.isEmpty() && isExecutableFile(manualWineBin)) {
    wineBin = manualWineBin;
  }
  if (wineBin.isEmpty())
    wineBin = QStandardPaths::findExecutable(QStringLiteral("wine"));
  if (wineBin.isEmpty())
    wineBin = QStandardPaths::findExecutable(QStringLiteral("wine64"));

  if (!wineBin.isEmpty()) {
    QStringList candidatePrefixes;
    const QString manualPrefix = getSetting("doc/wine-prefix").trimmed();
    if (!manualPrefix.isEmpty()) {
      candidatePrefixes << manualPrefix;
    } else {
      const QString envPrefix = qEnvironmentVariable("WINEPREFIX").trimmed();
      if (!envPrefix.isEmpty())
        candidatePrefixes << envPrefix;
      const QString home = QDir::homePath();
      candidatePrefixes << (home + QStringLiteral("/.wine"));
      const QStringList prefixContainers = {
          home + QStringLiteral("/.local/share/wineprefixes"),
          home + QStringLiteral("/.var/app/com.usebottles.bottles/data/bottles/bottles"),
          home + QStringLiteral("/.PlayOnLinux/wineprefix"),
      };
      for (const QString &container : prefixContainers) {
        const QDir cd(container);
        if (!cd.exists())
          continue;
        const QStringList subdirs = cd.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
        for (const QString &sub : subdirs) {
          candidatePrefixes << cd.filePath(sub);
        }
      }
    }

    // A ProgID key with no CLSID value (a broken Office repair / partial uninstall
    // leaves exactly that) makes VBScript CreateObject return 424. "The key
    // exists" is therefore not enough to call Wine Office usable.
    auto progIdRegistered = [](const QByteArray &regLower, const char *progId) -> bool {
      const QByteArray id(progId);
      for (const QByteArray &head :
           {QByteArray("[software\\\\classes\\\\") + id + QByteArray("\\\\clsid]"),
            QByteArray("[software\\\\classes\\\\wow6432node\\\\") + id + QByteArray("\\\\clsid]")}) {
        const int idx = regLower.indexOf(head);
        if (idx < 0)
          continue;
        int end = regLower.indexOf("\n[", idx + head.size());
        if (end < 0)
          end = regLower.size();
        if (regLower.mid(idx, end - idx).contains("@=\""))
          return true;
      }
      return false;
    };

    auto inspectWinePrefix = [&](const QString &prefixDir, QString &outName, bool &outWord, bool &outExcel,
                                 bool &outPpt, bool &outComOk) -> bool {
      const QDir pd(prefixDir);
      if (!pd.exists() || !pd.exists(QStringLiteral("drive_c")))
        return false;

      bool msW = false, msE = false, msP = false;
      bool wpsW = false, wpsE = false, wpsP = false;
      bool okMsW = false, okMsE = false, okMsP = false;
      bool okWpsW = false, okWpsE = false, okWpsP = false;

      // Fast check via system.reg + user.reg COM ProgIDs (covers 64-bit, Wow6432Node, and HKCU WPS)
      const QStringList regFiles = {
          pd.filePath(QStringLiteral("system.reg")),
          pd.filePath(QStringLiteral("user.reg")),
      };
      for (const QString &rf : regFiles) {
        QFile regFile(rf);
        if (!regFile.open(QIODevice::ReadOnly))
          continue;
        const QByteArray regLower = regFile.read(24 * 1024 * 1024).toLower();
        if (regLower.contains("word.application"))
          msW = true;
        if (regLower.contains("excel.application"))
          msE = true;
        if (regLower.contains("powerpoint.application"))
          msP = true;
        if (regLower.contains("kwps.application"))
          wpsW = true;
        if (regLower.contains("ket.application"))
          wpsE = true;
        if (regLower.contains("kwpp.application"))
          wpsP = true;
        okMsW = okMsW || progIdRegistered(regLower, "word.application");
        okMsE = okMsE || progIdRegistered(regLower, "excel.application");
        okMsP = okMsP || progIdRegistered(regLower, "powerpoint.application");
        okWpsW = okWpsW || progIdRegistered(regLower, "kwps.application");
        okWpsE = okWpsE || progIdRegistered(regLower, "ket.application");
        okWpsP = okWpsP || progIdRegistered(regLower, "kwpp.application");
      }

      // Fallback executable check in common Program Files & AppData folders
      if (!(msW || msE || msP || wpsW || wpsE || wpsP)) {
        const QStringList pfRoots = {
            pd.filePath(QStringLiteral("drive_c/Program Files")),
            pd.filePath(QStringLiteral("drive_c/Program Files (x86)")),
        };
        const QStringList msSubDirs = {
            QStringLiteral("Microsoft Office/root/Office16"), QStringLiteral("Microsoft Office/Office16"),
            QStringLiteral("Microsoft Office/Office15"),      QStringLiteral("Microsoft Office/Office14"),
            QStringLiteral("Microsoft Office/Office12"),
        };
        auto checkKingsoftRoot = [&](const QDir &ks) {
          if (!ks.exists())
            return;
          const QStringList subs = ks.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
          for (const QString &s : subs) {
            const QDir off6(ks.filePath(s + QStringLiteral("/office6")));
            if (!off6.exists())
              continue;
            if (off6.exists(QStringLiteral("wps.exe")))
              wpsW = true;
            if (off6.exists(QStringLiteral("et.exe")))
              wpsE = true;
            if (off6.exists(QStringLiteral("wpp.exe")))
              wpsP = true;
          }
        };
        for (const QString &pf : pfRoots) {
          for (const QString &sub : msSubDirs) {
            const QDir od(pf + QLatin1Char('/') + sub);
            if (!od.exists())
              continue;
            if (od.exists(QStringLiteral("WINWORD.EXE")))
              msW = true;
            if (od.exists(QStringLiteral("EXCEL.EXE")))
              msE = true;
            if (od.exists(QStringLiteral("POWERPNT.EXE")))
              msP = true;
          }
          checkKingsoftRoot(QDir(pf + QStringLiteral("/Kingsoft/WPS Office")));
        }
        const QDir usersDir(pd.filePath(QStringLiteral("drive_c/users")));
        if (usersDir.exists()) {
          const QStringList users = usersDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
          for (const QString &u : users) {
            checkKingsoftRoot(QDir(usersDir.filePath(u + QStringLiteral("/AppData/Local/Kingsoft/WPS Office"))));
          }
        }
      }

      // Only a registered CLSID is usable; install hints above still let the UI
      // show "installed but not registered" instead of pretending nothing is there.
      outWord = okMsW || okWpsW;
      outExcel = okMsE || okWpsE;
      outPpt = okMsP || okWpsP;
      outComOk = outWord || outExcel || outPpt;
      if (msW || msE || msP) {
        outName = QStringLiteral("Wine Microsoft Office");
        return true;
      }
      if (wpsW || wpsE || wpsP) {
        outName = QStringLiteral("Wine WPS Office");
        return true;
      }
      return false;
    };

    if (heavyProbe) { // reading system.reg/user.reg is expensive; defer it (D18)
      for (const QString &pref : candidatePrefixes) {
        QString name;
        bool w = false, e = false, p = false, comOk = false;
        if (inspectWinePrefix(pref, name, w, e, p, comOk)) {
          winePrefix = pref;
          wineOfficeName = std::move(name);
          hasWineWord = w;
          hasWineExcel = e;
          hasWinePpt = p;
          wineComOk = comOk;
          break;
        }
      }
    }
    if (winePrefix.isEmpty() && !manualPrefix.isEmpty() && QDir(manualPrefix).exists()) {
      winePrefix = manualPrefix;
    }
  }

  // 3b. Linux native WPS Office
  const QString manualLinuxWps = getSetting("doc/linux-wps-path").trimmed();
  if (!manualLinuxWps.isEmpty() && isExecutableFile(manualLinuxWps)) {
    linuxWpsPath = manualLinuxWps;
  }
  if (linuxWpsPath.isEmpty()) {
    linuxWpsPath = QStandardPaths::findExecutable(QStringLiteral("wps"));
  }
  if (linuxWpsPath.isEmpty()) {
    const QString home = QDir::homePath();
    const QStringList linuxWpsCandidates = {
        QStringLiteral("/opt/kingsoft/wps-office/office6/wps"),
        QStringLiteral("/usr/bin/wps"),
        QStringLiteral("/var/lib/flatpak/exports/bin/com.wps.Office"),
        home + QStringLiteral("/.local/share/flatpak/exports/bin/com.wps.Office"),
    };
    linuxWpsPath = findFirstExisting(linuxWpsCandidates);
  }
  if (!linuxWpsPath.isEmpty()) {
    QStringList pyCandidates;
    const QString venvPy = QDir(portableRoot).filePath(QStringLiteral("pywpsrpc-venv/bin/python"));
    if (QFileInfo::exists(venvPy))
      pyCandidates << venvPy;
    const QString sysPy3 = QStandardPaths::findExecutable(QStringLiteral("python3"));
    if (!sysPy3.isEmpty())
      pyCandidates << sysPy3;
    for (const QString &extra : {QStringLiteral("/usr/bin/python3"), QStringLiteral("/usr/local/bin/python3")}) {
      if (QFileInfo::exists(extra))
        pyCandidates << extra;
    }
    pyCandidates.removeDuplicates();
    if (heavyProbe) { // 3 s QProcess probe; skip during the startup fast path (D18)
      for (const QString &py : pyCandidates) {
        QProcess pyCheck;
        pyCheck.start(
            py, QStringList()
                    << QStringLiteral("-c")
                    << QStringLiteral(
                           "import importlib.util, sys; sys.exit(0 if importlib.util.find_spec('pywpsrpc') else 1)"));
        if (pyCheck.waitForFinished(3000) && pyCheck.exitStatus() == QProcess::NormalExit && pyCheck.exitCode() == 0) {
          hasLinuxWpsPyRpc = true;
          linuxWpsPython = py;
          break;
        }
      }
    }
  }
#endif

  // Commit the snapshot under the engine mutex; readers on worker threads copy it atomically
  // (review P1-2/R3-P1-21). Emit only after unlocking.
  bool changed = false;
  {
    QMutexLocker locker(&m_engineMutex);
    changed = (lo != m_libreOfficePath || pd != m_pandocPath || ppm != m_pdftoppmPath ||
               officeName != m_officeComName || hasWord != m_hasWordCom || hasExcel != m_hasExcelCom ||
               hasPpt != m_hasPptCom || wineBin != m_wineBin || winePrefix != m_winePrefix ||
               wineOfficeName != m_wineOfficeName || hasWineWord != m_hasWineWord || hasWineExcel != m_hasWineExcel ||
               hasWinePpt != m_hasWinePpt || wineComOk != m_wineOfficeComOk || linuxWpsPath != m_linuxWpsPath ||
               linuxWpsPython != m_linuxWpsPython || hasLinuxWpsPyRpc != m_hasLinuxWpsPyRpc);
    if (changed) {
      m_libreOfficePath = std::move(lo);
      m_pandocPath = std::move(pd);
      m_pdftoppmPath = std::move(ppm);
      m_officeComName = std::move(officeName);
      m_hasWordCom = hasWord;
      m_hasExcelCom = hasExcel;
      m_hasPptCom = hasPpt;
      m_wineBin = std::move(wineBin);
      m_winePrefix = std::move(winePrefix);
      m_wineOfficeName = std::move(wineOfficeName);
      m_wineOfficeComOk = wineComOk;
      m_hasWineWord = hasWineWord;
      m_hasWineExcel = hasWineExcel;
      m_hasWinePpt = hasWinePpt;
      m_linuxWpsPath = std::move(linuxWpsPath);
      m_linuxWpsPython = std::move(linuxWpsPython);
      m_hasLinuxWpsPyRpc = hasLinuxWpsPyRpc;
    }
  }
  if (changed)
    emit enginesChanged();
}

} // namespace FFChan
