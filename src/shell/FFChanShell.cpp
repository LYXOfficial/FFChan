// FFChanShell.dll — Windows 11 context-menu handler for FFChan.
//
// Explorer loads this in-process DLL for the modern (Windows 11) context menu.
// The classic menu ("Show more options" on Windows 11, the only menu on
// Windows 10) is served by the plain registry verbs FFChan.exe writes from its
// settings page, so this module only has to implement IExplorerCommand.
//
// It runs inside explorer.exe, therefore it stays dependency-free: system
// libraries only (no Qt, no CRT DLLs), no exceptions crossing a COM boundary,
// and the COM interfaces are declared locally (vtable-compatible with the
// Windows SDK) so the build never depends on a particular header version.
//
// The command simply launches FFChan.exe with the selected paths; FFChan
// forwards them to the running instance or opens them itself.

#include "FFChanShellGuids.h"
#include "FFChanShellInterfaces.h"

#include <shellapi.h>

#include <new>

// The exported entry points are listed in FFChanShell.def instead of being
// decorated with __declspec(dllexport): combaseapi.h already declares
// DllGetClassObject / DllCanUnloadNow as `STDAPI`, and MSVC rejects a dllexport
// definition of those (C2375 "redefinition; different linkage", on x64 and
// arm64 alike), while placing the attribute before the linkage specification
// only silences it by dropping the export. A module-definition file is the
// documented way to export an in-proc COM server and works for MSVC and MinGW.

namespace FFChanShell {

namespace {

// ---------------------------------------------------------------------------
// Command identity
// ---------------------------------------------------------------------------

// One command: Explorer shows "Open with FFChan" directly, without a submenu.
constexpr GUID kCanonicalName = {0x7c3f9a52, 0x41d8, 0x4e6b, {0xb2, 0xa7, 0x5f, 0x0e, 0x8c, 0x1d, 0x9b, 0x34}};

constexpr size_t kMaxPath = 8192;
constexpr size_t kMaxArguments = 16384;
constexpr size_t kMaxTitle = 256;
constexpr DWORD kMaxItems = 32;

volatile LONG g_objectCount = 0;
HMODULE g_module = nullptr;

// ---------------------------------------------------------------------------
// Small Win32 string helpers (no CRT string functions on purpose)
// ---------------------------------------------------------------------------

size_t strLen(const wchar_t *text) { return static_cast<size_t>(lstrlenW(text)); }

bool copyString(wchar_t *out, size_t cch, const wchar_t *text) {
  const size_t len = strLen(text);
  if (len + 1 > cch)
    return false;
  CopyMemory(out, text, (len + 1) * sizeof(wchar_t));
  return true;
}

bool appendString(wchar_t *out, size_t cch, const wchar_t *text) {
  const size_t pos = strLen(out);
  const size_t len = strLen(text);
  if (pos + len + 1 > cch)
    return false;
  CopyMemory(out + pos, text, (len + 1) * sizeof(wchar_t));
  return true;
}

// Appends one command-line argument using the MSVCRT quoting rules (the same
// rules FFChan.exe uses for its registry verbs).
bool appendArgument(wchar_t *out, size_t cch, const wchar_t *arg) {
  size_t pos = strLen(out);
  if (pos > 0) {
    if (pos + 1 >= cch)
      return false;
    out[pos++] = L' ';
    out[pos] = L'\0';
  }
  const size_t len = strLen(arg);
  bool needsQuotes = len == 0;
  for (size_t i = 0; i < len && !needsQuotes; ++i)
    needsQuotes = arg[i] == L' ' || arg[i] == L'\t' || arg[i] == L'"';
  if (!needsQuotes) {
    if (pos + len + 1 > cch)
      return false;
    CopyMemory(out + pos, arg, (len + 1) * sizeof(wchar_t));
    return true;
  }
  if (pos + 2 > cch)
    return false;
  out[pos++] = L'"';
  size_t backslashes = 0;
  for (size_t i = 0; i < len; ++i) {
    const wchar_t ch = arg[i];
    if (ch == L'\\') {
      ++backslashes;
      continue;
    }
    const size_t extra = ch == L'"' ? backslashes * 2 + 1 : backslashes;
    if (pos + extra + 2 > cch)
      return false;
    for (size_t k = 0; k < extra; ++k)
      out[pos++] = L'\\';
    out[pos++] = ch;
    backslashes = 0;
  }
  if (pos + backslashes * 2 + 2 > cch)
    return false;
  for (size_t k = 0; k < backslashes * 2; ++k)
    out[pos++] = L'\\';
  out[pos++] = L'"';
  out[pos] = L'\0';
  return true;
}

LPWSTR allocString(const wchar_t *text) {
  const size_t bytes = (strLen(text) + 1) * sizeof(wchar_t);
  auto *copy = static_cast<LPWSTR>(CoTaskMemAlloc(bytes));
  if (copy != nullptr)
    CopyMemory(copy, text, bytes);
  return copy;
}

bool sameGuid(REFGUID a, REFGUID b) {
  if (a.Data1 != b.Data1 || a.Data2 != b.Data2 || a.Data3 != b.Data3)
    return false;
  for (int i = 0; i < 8; ++i) {
    if (a.Data4[i] != b.Data4[i])
      return false;
  }
  return true;
}

// "<directory of this DLL>"
bool exeDirPath(wchar_t *out, size_t cch) {
  wchar_t module[kMaxPath];
  const DWORD len = GetModuleFileNameW(g_module, module, static_cast<DWORD>(kMaxPath));
  if (len == 0 || len >= kMaxPath)
    return false;
  module[len] = L'\0'; // not terminated when truncated
  size_t slash = len;
  while (slash > 0 && module[slash - 1] != L'\\' && module[slash - 1] != L'/')
    --slash;
  if (slash == 0)
    return false;
  module[slash - 1] = L'\0';
  return copyString(out, cch, module);
}

// "<directory of this DLL>\FFChan.exe"
bool exePath(wchar_t *out, size_t cch) {
  return exeDirPath(out, cch) && appendString(out, cch, L"\\FFChan.exe");
}

// Localized titles are written by FFChan.exe into HKCU, so switching the UI
// language only needs a re-registration, never a rebuilt DLL.
bool readRegistryString(const wchar_t *subKey, const wchar_t *valueName, wchar_t *out, size_t cch) {
  HKEY key = nullptr;
  if (RegOpenKeyExW(HKEY_CURRENT_USER, subKey, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
    return false;
  DWORD type = 0;
  DWORD bytes = static_cast<DWORD>(cch * sizeof(wchar_t));
  const LSTATUS status = RegQueryValueExW(key, valueName, nullptr, &type, reinterpret_cast<LPBYTE>(out), &bytes);
  RegCloseKey(key);
  if (status == ERROR_SUCCESS && type == REG_SZ && bytes >= sizeof(wchar_t)) {
    out[bytes / sizeof(wchar_t) - 1] = L'\0';
    return out[0] != L'\0';
  }
  return false;
}

void readTitle(const wchar_t *valueName, const wchar_t *fallback, wchar_t *out, size_t cch) {
  out[0] = L'\0';
  if (readRegistryString(L"" FFCHAN_SHELL_APP_SUBKEY, valueName, out, cch))
    return;
  wchar_t subKey[160];
  if (copyString(subKey, 160, L"Software\\Classes\\CLSID\\" FFCHAN_SHELL_CLSID L"\\" FFCHAN_SHELL_TITLES_SUBKEY) &&
      readRegistryString(subKey, valueName, out, cch)) {
    return;
  }
  copyString(out, cch, fallback);
}

// On Directory\Background, Windows 11 passes a null or empty IShellItemArray;
// resolve the active Explorer folder through IObjectWithSite instead.
bool appendFolderFromSite(IUnknown *site, wchar_t *arguments, size_t cch) {
  if (site == nullptr)
    return false;
  IServiceProvider *sp = nullptr;
  if (FAILED(site->QueryInterface(kIID_IServiceProvider, reinterpret_cast<void **>(&sp))) || sp == nullptr)
    return false;
  IShellBrowser *browser = nullptr;
  const HRESULT browserResult =
      sp->QueryService(kSID_STopLevelBrowser, kIID_IShellBrowser, reinterpret_cast<void **>(&browser));
  sp->Release();
  if (FAILED(browserResult) || browser == nullptr)
    return false;
  IUnknown *viewUnknown = nullptr;
  const HRESULT viewResult = browser->QueryActiveShellView(&viewUnknown);
  browser->Release();
  if (FAILED(viewResult) || viewUnknown == nullptr)
    return false;
  IFolderView *folderView = nullptr;
  const HRESULT fvResult = viewUnknown->QueryInterface(kIID_IFolderView, reinterpret_cast<void **>(&folderView));
  viewUnknown->Release();
  if (FAILED(fvResult) || folderView == nullptr)
    return false;
  IShellItem *folderItem = nullptr;
  const HRESULT folderResult = folderView->GetFolder(kIID_IShellItem, reinterpret_cast<void **>(&folderItem));
  folderView->Release();
  if (FAILED(folderResult) || folderItem == nullptr)
    return false;
  LPWSTR path = nullptr;
  const bool ok = SUCCEEDED(folderItem->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path != nullptr &&
                  appendArgument(arguments, cch, path);
  if (path != nullptr)
    CoTaskMemFree(path);
  folderItem->Release();
  return ok;
}

bool launchWithDesktopBreakaway(const wchar_t *exe, const wchar_t *workDir, wchar_t *cmdLine, DWORD policy) {
  using InitAttrListFn = BOOL(WINAPI *)(void *, DWORD, DWORD, PSIZE_T);
  using UpdateAttrFn = BOOL(WINAPI *)(void *, DWORD, DWORD_PTR, PVOID, SIZE_T, PVOID, PSIZE_T);
  using DeleteAttrListFn = void(WINAPI *)(void *);

  const HMODULE kernel32 = GetModuleHandleW(L"kernel32.dll");
  if (kernel32 == nullptr)
    return false;
  const auto initAttr = reinterpret_cast<InitAttrListFn>(
      reinterpret_cast<void *>(GetProcAddress(kernel32, "InitializeProcThreadAttributeList")));
  const auto updateAttr = reinterpret_cast<UpdateAttrFn>(
      reinterpret_cast<void *>(GetProcAddress(kernel32, "UpdateProcThreadAttribute")));
  const auto deleteAttr = reinterpret_cast<DeleteAttrListFn>(
      reinterpret_cast<void *>(GetProcAddress(kernel32, "DeleteProcThreadAttributeList")));
  if (initAttr == nullptr || updateAttr == nullptr || deleteAttr == nullptr)
    return false;

  SIZE_T listSize = 0;
  initAttr(nullptr, 1, 0, &listSize);
  if (listSize == 0)
    return false;
  void *attrList = HeapAlloc(GetProcessHeap(), 0, listSize);
  if (attrList == nullptr)
    return false;

  bool launched = false;
  if (initAttr(attrList, 1, 0, &listSize)) {
    constexpr DWORD_PTR kProcThreadAttrDesktopAppPolicy = 0x00020012;
    constexpr DWORD kExtendedStartupInfoPresent = 0x00080000;
    struct StartupInfoExLocal {
      STARTUPINFOW startupInfo;
      void *attributeList;
    };
    if (updateAttr(attrList, 0, kProcThreadAttrDesktopAppPolicy, &policy, sizeof(policy), nullptr, nullptr)) {
      StartupInfoExLocal si{};
      si.startupInfo.cb = sizeof(si);
      si.startupInfo.dwFlags = STARTF_USESHOWWINDOW;
      si.startupInfo.wShowWindow = SW_SHOWNORMAL;
      si.attributeList = attrList;
      PROCESS_INFORMATION pi{};
      if (CreateProcessW(exe, cmdLine, nullptr, nullptr, FALSE, kExtendedStartupInfoPresent, nullptr, workDir,
                         &si.startupInfo, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        launched = true;
      }
    }
    deleteAttr(attrList);
  }
  HeapFree(GetProcessHeap(), 0, attrList);
  return launched;
}

// FFChanShell.dll runs inside a packaged COM surrogate (FFChan.Shell).
// Note: PROCESS_CREATION_DESKTOP_APP_BREAKAWAY_OVERRIDE (0x04) forces the
// immediate child *inside* the desktop app runtime environment — never combine
// it with ENABLE_PROCESS_TREE (0x01) when breaking away.
bool launchUnpackaged(const wchar_t *exe, const wchar_t *arguments) {
  constexpr size_t kCmdCch = kMaxPath + kMaxArguments + 4;
  wchar_t workDir[kMaxPath];
  const wchar_t *cwd = exeDirPath(workDir, kMaxPath) ? workDir : nullptr;
  auto *cmdLine = static_cast<wchar_t *>(HeapAlloc(GetProcessHeap(), 0, kCmdCch * sizeof(wchar_t)));
  bool launched = false;
  if (cmdLine != nullptr) {
    cmdLine[0] = L'\0';
    if (appendArgument(cmdLine, kCmdCch, exe) &&
        (arguments[0] == L'\0' || (appendString(cmdLine, kCmdCch, L" ") && appendString(cmdLine, kCmdCch, arguments)))) {
      // PROCESS_CREATION_DESKTOP_APP_BREAKAWAY_ENABLE_PROCESS_TREE (0x01)
      launched = launchWithDesktopBreakaway(exe, cwd, cmdLine, 0x01);
    }
    HeapFree(GetProcessHeap(), 0, cmdLine);
  }
  if (launched)
    return true;
  const HINSTANCE fallback = ShellExecuteW(nullptr, L"open", exe, arguments, cwd, SW_SHOWNORMAL);
  return reinterpret_cast<INT_PTR>(fallback) > 32;
}

// ---------------------------------------------------------------------------
// COM objects
// ---------------------------------------------------------------------------

class ExplorerCommand;

class ExplorerCommand final : public IExplorerCommand, public IObjectWithSite {
public:
  ExplorerCommand() { InterlockedIncrement(&g_objectCount); }
  ExplorerCommand(const ExplorerCommand &) = delete;
  ExplorerCommand &operator=(const ExplorerCommand &) = delete;
  ~ExplorerCommand() {
    if (m_site != nullptr)
      m_site->Release();
    InterlockedDecrement(&g_objectCount);
  }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppv) override;
  ULONG STDMETHODCALLTYPE AddRef() override;
  ULONG STDMETHODCALLTYPE Release() override;

  HRESULT STDMETHODCALLTYPE GetTitle(IShellItemArray *psiItemArray, LPWSTR *ppszName) override;
  HRESULT STDMETHODCALLTYPE GetIcon(IShellItemArray *psiItemArray, LPWSTR *ppszIcon) override;
  HRESULT STDMETHODCALLTYPE GetToolTip(IShellItemArray *psiItemArray, LPWSTR *ppszInfotip) override;
  HRESULT STDMETHODCALLTYPE GetCanonicalName(GUID *pguidCommandName) override;
  HRESULT STDMETHODCALLTYPE GetState(IShellItemArray *psiItemArray, BOOL fOkToBeSlow, EXPCMDSTATE *pCmdState) override;
  HRESULT STDMETHODCALLTYPE Invoke(IShellItemArray *psiItemArray, IBindCtx *pbc) override;
  HRESULT STDMETHODCALLTYPE GetFlags(EXPCMDFLAGS *pFlags) override;
  HRESULT STDMETHODCALLTYPE EnumSubCommands(IEnumExplorerCommand **ppEnum) override;

  HRESULT STDMETHODCALLTYPE SetSite(IUnknown *pUnkSite) override;
  HRESULT STDMETHODCALLTYPE GetSite(REFIID riid, void **ppvSite) override;

private:
  volatile LONG m_refs = 1;
  IUnknown *m_site = nullptr;
};

HRESULT STDMETHODCALLTYPE ExplorerCommand::QueryInterface(REFIID riid, void **ppv) {
  if (ppv == nullptr)
    return E_POINTER;
  if (sameGuid(riid, kIID_IUnknown) || sameGuid(riid, kIID_IExplorerCommand)) {
    *ppv = static_cast<IExplorerCommand *>(this);
    AddRef();
    return S_OK;
  }
  if (sameGuid(riid, kIID_IObjectWithSite)) {
    *ppv = static_cast<IObjectWithSite *>(this);
    AddRef();
    return S_OK;
  }
  *ppv = nullptr;
  return E_NOINTERFACE;
}

ULONG STDMETHODCALLTYPE ExplorerCommand::AddRef() { return static_cast<ULONG>(InterlockedIncrement(&m_refs)); }

ULONG STDMETHODCALLTYPE ExplorerCommand::Release() {
  const ULONG refs = static_cast<ULONG>(InterlockedDecrement(&m_refs));
  if (refs == 0)
    delete this;
  return refs;
}

HRESULT STDMETHODCALLTYPE ExplorerCommand::SetSite(IUnknown *pUnkSite) {
  if (m_site != nullptr)
    m_site->Release();
  m_site = pUnkSite;
  if (m_site != nullptr)
    m_site->AddRef();
  return S_OK;
}

HRESULT STDMETHODCALLTYPE ExplorerCommand::GetSite(REFIID riid, void **ppvSite) {
  if (ppvSite == nullptr)
    return E_POINTER;
  *ppvSite = nullptr;
  if (m_site == nullptr)
    return E_FAIL;
  return m_site->QueryInterface(riid, ppvSite);
}

HRESULT STDMETHODCALLTYPE ExplorerCommand::GetTitle(IShellItemArray *, LPWSTR *ppszName) {
  if (ppszName == nullptr)
    return E_POINTER;
  wchar_t title[kMaxTitle];
  readTitle(L"open", L"Open with FFChan", title, kMaxTitle);
  *ppszName = allocString(title);
  return *ppszName != nullptr ? S_OK : E_OUTOFMEMORY;
}

HRESULT STDMETHODCALLTYPE ExplorerCommand::GetIcon(IShellItemArray *, LPWSTR *ppszIcon) {
  if (ppszIcon == nullptr)
    return E_POINTER;
  wchar_t icon[kMaxPath + 8];
  if (!exePath(icon, kMaxPath) || !appendString(icon, kMaxPath + 8, L",0"))
    return E_FAIL;
  *ppszIcon = allocString(icon);
  return *ppszIcon != nullptr ? S_OK : E_OUTOFMEMORY;
}

HRESULT STDMETHODCALLTYPE ExplorerCommand::GetToolTip(IShellItemArray *, LPWSTR *) {
  return E_NOTIMPL; // no tooltip: Explorer then shows the title only
}

HRESULT STDMETHODCALLTYPE ExplorerCommand::GetCanonicalName(GUID *pguidCommandName) {
  if (pguidCommandName == nullptr)
    return E_POINTER;
  *pguidCommandName = kCanonicalName;
  return S_OK;
}

HRESULT STDMETHODCALLTYPE ExplorerCommand::GetState(IShellItemArray *, BOOL, EXPCMDSTATE *pCmdState) {
  if (pCmdState == nullptr)
    return E_POINTER;
  *pCmdState = ECS_ENABLED;
  return S_OK;
}

HRESULT STDMETHODCALLTYPE ExplorerCommand::Invoke(IShellItemArray *psiItemArray, IBindCtx *) {
  wchar_t arguments[kMaxArguments];
  arguments[0] = L'\0';
  DWORD added = 0;
  if (psiItemArray != nullptr) {
    DWORD count = 0;
    if (SUCCEEDED(psiItemArray->GetCount(&count))) {
      for (DWORD i = 0; i < count && added < kMaxItems; ++i) {
        IShellItem *item = nullptr;
        if (FAILED(psiItemArray->GetItemAt(i, &item)) || item == nullptr)
          continue;
        LPWSTR path = nullptr;
        if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path != nullptr) {
          if (appendArgument(arguments, kMaxArguments, path))
            ++added;
          CoTaskMemFree(path);
        }
        item->Release();
      }
    }
  }
  if (added == 0 && appendFolderFromSite(m_site, arguments, kMaxArguments))
    ++added;
  if (added == 0)
    return E_FAIL;

  wchar_t exe[kMaxPath];
  if (!exePath(exe, kMaxPath) || GetFileAttributesW(exe) == INVALID_FILE_ATTRIBUTES)
    return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
  return launchUnpackaged(exe, arguments) ? S_OK : E_FAIL;
}

HRESULT STDMETHODCALLTYPE ExplorerCommand::GetFlags(EXPCMDFLAGS *pFlags) {
  if (pFlags == nullptr)
    return E_POINTER;
  *pFlags = ECF_DEFAULT;
  return S_OK;
}

HRESULT STDMETHODCALLTYPE ExplorerCommand::EnumSubCommands(IEnumExplorerCommand **ppEnum) {
  if (ppEnum == nullptr)
    return E_POINTER;
  *ppEnum = nullptr;
  return E_NOTIMPL;
}

class ClassFactory final : public IClassFactory {
public:
  ClassFactory() { InterlockedIncrement(&g_objectCount); }
  ClassFactory(const ClassFactory &) = delete;
  ClassFactory &operator=(const ClassFactory &) = delete;
  ~ClassFactory() { InterlockedDecrement(&g_objectCount); }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppv) override {
    if (ppv == nullptr)
      return E_POINTER;
    if (sameGuid(riid, kIID_IUnknown) || sameGuid(riid, kIID_IClassFactory)) {
      *ppv = static_cast<IClassFactory *>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&m_refs)); }
  ULONG STDMETHODCALLTYPE Release() override {
    const ULONG refs = static_cast<ULONG>(InterlockedDecrement(&m_refs));
    if (refs == 0)
      delete this;
    return refs;
  }

  HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown *pUnkOuter, REFIID riid, void **ppv) override {
    if (ppv == nullptr)
      return E_POINTER;
    *ppv = nullptr;
    if (pUnkOuter != nullptr)
      return CLASS_E_NOAGGREGATION;
    auto *command = new (std::nothrow) ExplorerCommand();
    if (command == nullptr)
      return E_OUTOFMEMORY;
    const HRESULT result = command->QueryInterface(riid, ppv);
    command->Release();
    return result;
  }

  HRESULT STDMETHODCALLTYPE LockServer(BOOL fLock) override {
    if (fLock)
      InterlockedIncrement(&g_objectCount);
    else
      InterlockedDecrement(&g_objectCount);
    return S_OK;
  }

private:
  volatile LONG m_refs = 1;
};

} // namespace

} // namespace FFChanShell

extern "C" HRESULT STDAPICALLTYPE DllGetClassObject(REFCLSID rclsid, REFIID riid, void **ppv) {
  using namespace FFChanShell;
  if (ppv == nullptr)
    return E_POINTER;
  *ppv = nullptr;
  if (!sameGuid(rclsid, kClsid))
    return CLASS_E_CLASSNOTAVAILABLE;
  auto *factory = new (std::nothrow) ClassFactory();
  if (factory == nullptr)
    return E_OUTOFMEMORY;
  const HRESULT result = factory->QueryInterface(riid, ppv);
  factory->Release();
  return result;
}

extern "C" HRESULT STDAPICALLTYPE DllCanUnloadNow() { return FFChanShell::g_objectCount == 0 ? S_OK : S_FALSE; }

extern "C" BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID) {
  if (reason == DLL_PROCESS_ATTACH) {
    FFChanShell::g_module = instance;
    DisableThreadLibraryCalls(instance);
  }
  return TRUE;
}
