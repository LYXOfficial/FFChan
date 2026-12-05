// tests/win/ShellHandlerHost.cpp
//
// Win32 / Wine contract test host for FFChanShell.dll (the Windows 11
// context-menu IExplorerCommand handler).
//
// It loads FFChanShell.dll from its own directory, walks the COM contract,
// and prints one "PASS <name>" or "FAIL <name>: <detail>" line per check.
// Exit code is non-zero when anything fails.
//
// The FFChanShell::* declarations are the handler's own vtable-compatible
// copies (src/shell/FFChanShellInterfaces.h).  Because those copies also carry
// their own IIDs / enum values, this host additionally compares every one of
// them against the real Windows SDK values taken from <shobjidl.h> (INITGUID),
// so a drifted local header cannot silently make the suite green while the
// real Explorer would reject the handler.
//
// A stub FFChan.exe must sit next to the DLL for the Invoke tests.  It records
// GetCommandLineW() into the file named by the FFCHAN_TEST_OUT environment
// variable, which the host passes on to it through ShellExecuteW.
//
// Build with MinGW-w64:
//   x86_64-w64-mingw32-g++ -std=c++17 -O2 -Wall -Wextra -fno-exceptions
//     -fno-rtti -s -o ShellHandlerHost.exe tests/win/ShellHandlerHost.cpp
//     -I src/shell -lole32 -lshell32 -ladvapi32 -luser32 -luuid
//     -static -static-libgcc -static-libstdc++

#define INITGUID 1
#include "FFChanShellInterfaces.h"
#include "FFChanShellGuids.h"
#include <shobjidl.h>

#include <stdio.h>
#include <string.h>
#include <wchar.h>

namespace FS = FFChanShell;

namespace {

// ---------------------------------------------------------------------------
// Test result bookkeeping
// ---------------------------------------------------------------------------

int g_passed = 0;
int g_failed = 0;

void pass(const char *name) {
  ++g_passed;
  printf("PASS %s\n", name);
  fflush(stdout);
}

void fail(const char *name, const char *detail) {
  ++g_failed;
  printf("FAIL %s: %s\n", name, detail != nullptr ? detail : "failed");
  fflush(stdout);
}

void expect(bool ok, const char *name, const char *detail) {
  if (ok)
    pass(name);
  else
    fail(name, detail);
}

void expectHr(const char *name, HRESULT actual, HRESULT expected) {
  if (actual == expected) {
    pass(name);
    return;
  }
  char buffer[128];
  sprintf(buffer, "expected 0x%08lX, got 0x%08lX", static_cast<unsigned long>(expected),
          static_cast<unsigned long>(actual));
  fail(name, buffer);
}

void expectSdkInt(const char *name, int actual, int expected) {
  if (actual == expected) {
    pass(name);
    return;
  }
  char buffer[128];
  sprintf(buffer, "handler returned 0x%X, Windows SDK defines 0x%X", static_cast<unsigned>(actual),
          static_cast<unsigned>(expected));
  fail(name, buffer);
}

void wideToUtf8(const wchar_t *text, char *out, int cch) {
  if (text == nullptr) {
    lstrcpynA(out, "(null)", cch);
    return;
  }
  if (WideCharToMultiByte(CP_UTF8, 0, text, -1, out, cch, nullptr, nullptr) == 0)
    lstrcpynA(out, "(unconvertible)", cch);
}

void expectTitle(const char *name, const wchar_t *actual, const wchar_t *expected) {
  if (actual != nullptr && lstrcmpW(actual, expected) == 0) {
    pass(name);
    return;
  }
  char got[1024];
  char want[1024];
  char detail[2200];
  wideToUtf8(actual, got, static_cast<int>(sizeof(got)));
  wideToUtf8(expected, want, static_cast<int>(sizeof(want)));
  sprintf(detail, "expected \"%s\", got \"%s\"", want, got);
  fail(name, detail);
}

void printSummary() {
  printf("SUMMARY: %d passed, %d failed\n", g_passed, g_failed);
  fflush(stdout);
}

// ---------------------------------------------------------------------------
// Small helpers
// ---------------------------------------------------------------------------

bool guidEquals(REFGUID a, REFGUID b) {
  return a.Data1 == b.Data1 && a.Data2 == b.Data2 && a.Data3 == b.Data3 &&
         memcmp(a.Data4, b.Data4, sizeof(a.Data4)) == 0;
}

bool guidIsZero(REFGUID value) {
  static const GUID kZero = {0, 0, 0, {0, 0, 0, 0, 0, 0, 0, 0}};
  return guidEquals(value, kZero);
}

bool endsWith(const wchar_t *text, const wchar_t *suffix) {
  if (text == nullptr || suffix == nullptr)
    return false;
  const size_t textLen = static_cast<size_t>(lstrlenW(text));
  const size_t suffixLen = static_cast<size_t>(lstrlenW(suffix));
  return textLen >= suffixLen && lstrcmpW(text + (textLen - suffixLen), suffix) == 0;
}

bool contains(const wchar_t *haystack, const wchar_t *needle) {
  return haystack != nullptr && needle != nullptr && wcsstr(haystack, needle) != nullptr;
}

bool pathJoin(wchar_t *out, DWORD cch, const wchar_t *dir, const wchar_t *name) {
  const DWORD dirLen = static_cast<DWORD>(lstrlenW(dir));
  const DWORD nameLen = static_cast<DWORD>(lstrlenW(name));
  if (dirLen + nameLen + 2 > cch)
    return false;
  lstrcpynW(out, dir, static_cast<int>(cch));
  lstrcatW(out, L"\\");
  lstrcatW(out, name);
  return true;
}

// ---------------------------------------------------------------------------
// Paths: the DLL and the stub exe live next to this host
// ---------------------------------------------------------------------------

wchar_t g_hostDir[32768];
wchar_t g_dllPath[32768];
wchar_t g_exePath[32768];
wchar_t g_outPath[32768];

bool buildPaths() {
  wchar_t module[32768];
  const DWORD length = GetModuleFileNameW(nullptr, module, static_cast<DWORD>(32768));
  if (length == 0 || length >= 32768)
    return false;
  DWORD slash = length;
  while (slash > 0 && module[slash - 1] != L'\\' && module[slash - 1] != L'/')
    --slash;
  if (slash <= 1)
    return false;
  module[slash - 1] = L'\0';
  lstrcpynW(g_hostDir, module, static_cast<int>(32768));
  return pathJoin(g_dllPath, 32768, g_hostDir, L"FFChanShell.dll") &&
         pathJoin(g_exePath, 32768, g_hostDir, L"FFChan.exe");
}

bool resolveOutputPath() {
  wchar_t fromEnvironment[32768];
  const DWORD length =
      GetEnvironmentVariableW(L"FFCHAN_TEST_OUT", fromEnvironment, static_cast<DWORD>(32768));
  if (length == 0 || length >= 32768) {
    // Default keeps the host runnable on its own.
    return pathJoin(g_outPath, 32768, g_hostDir, L"ffchan-shellhost-out.txt");
  }
  const bool absolute = (fromEnvironment[0] == L'\\' && fromEnvironment[1] == L'\\') ||
                        (fromEnvironment[0] != L'\0' && fromEnvironment[1] == L':');
  if (absolute) {
    lstrcpynW(g_outPath, fromEnvironment, static_cast<int>(32768));
    return true;
  }
  // A relative FFCHAN_TEST_OUT is resolved against the host directory so the
  // stub exe (whose working directory ShellExecuteW chooses) writes where the
  // host reads.
  return pathJoin(g_outPath, 32768, g_hostDir, fromEnvironment);
}

// ---------------------------------------------------------------------------
// Fake IShellItem / IShellItemArray (vtable-compatible with the local header)
// ---------------------------------------------------------------------------

class FakeShellItem final : public FS::IShellItem {
public:
  explicit FakeShellItem(const wchar_t *path) { lstrcpynW(m_path, path, 1024); }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppv) override {
    if (ppv == nullptr)
      return E_POINTER;
    if (guidEquals(riid, FS::kIID_IUnknown)) {
      *ppv = static_cast<FS::IShellItem *>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }

  ULONG STDMETHODCALLTYPE AddRef() override {
    return static_cast<ULONG>(InterlockedIncrement(&m_refs));
  }

  ULONG STDMETHODCALLTYPE Release() override {
    const LONG refs = InterlockedDecrement(&m_refs);
    if (refs == 0)
      delete this;
    return static_cast<ULONG>(refs);
  }

  HRESULT STDMETHODCALLTYPE BindToHandler(FS::IBindCtx *, REFGUID, REFIID, void **) override {
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE GetParent(FS::IShellItem **) override { return E_NOTIMPL; }

  HRESULT STDMETHODCALLTYPE GetDisplayName(FS::SIGDN, LPWSTR *ppszName) override {
    if (ppszName == nullptr)
      return E_POINTER;
    const size_t bytes =
        (static_cast<size_t>(lstrlenW(m_path)) + 1) * sizeof(wchar_t);
    auto *copy = static_cast<LPWSTR>(CoTaskMemAlloc(bytes));
    if (copy == nullptr)
      return E_OUTOFMEMORY;
    CopyMemory(copy, m_path, bytes);
    *ppszName = copy;
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE GetAttributes(FS::SFGAOF, FS::SFGAOF *) override {
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE Compare(FS::IShellItem *, INT32, int *) override {
    return E_NOTIMPL;
  }

private:
  volatile LONG m_refs = 1;
  wchar_t m_path[1024];
};

class FakeShellItemArray final : public FS::IShellItemArray {
public:
  FakeShellItemArray(FS::IShellItem **items, DWORD count) : m_count(count) {
    for (DWORD i = 0; i < count && i < 8; ++i)
      m_items[i] = items[i];
  }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppv) override {
    if (ppv == nullptr)
      return E_POINTER;
    if (guidEquals(riid, FS::kIID_IUnknown)) {
      *ppv = static_cast<FS::IShellItemArray *>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }

  ULONG STDMETHODCALLTYPE AddRef() override {
    return static_cast<ULONG>(InterlockedIncrement(&m_refs));
  }

  ULONG STDMETHODCALLTYPE Release() override {
    const LONG refs = InterlockedDecrement(&m_refs);
    if (refs == 0)
      delete this;
    return static_cast<ULONG>(refs);
  }

  HRESULT STDMETHODCALLTYPE BindToHandler(FS::IBindCtx *, REFGUID, REFIID, void **) override {
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE GetPropertyStore(FS::GETPROPERTYSTOREFLAGS, REFIID, void **) override {
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE GetPropertyDescriptionList(const FS::tagPROPERTYKEY &, REFIID,
                                                       void **) override {
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE GetAttributes(FS::SFGAOF, FS::SFGAOF *) override {
    return E_NOTIMPL;
  }

  HRESULT STDMETHODCALLTYPE GetCount(DWORD *pdwNumItems) override {
    if (pdwNumItems == nullptr)
      return E_POINTER;
    *pdwNumItems = m_count;
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE GetItemAt(DWORD dwIndex, FS::IShellItem **ppsi) override {
    if (ppsi == nullptr)
      return E_POINTER;
    if (dwIndex >= m_count) {
      *ppsi = nullptr;
      return E_INVALIDARG;
    }
    *ppsi = m_items[dwIndex];
    m_items[dwIndex]->AddRef();
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE EnumItems(FS::IEnumShellItems **) override { return E_NOTIMPL; }

private:
  volatile LONG m_refs = 1;
  FS::IShellItem *m_items[8] = {};
  DWORD m_count = 0;
};

// ---------------------------------------------------------------------------
// Stub-exe command line capture
// ---------------------------------------------------------------------------

bool readCommandLine(const wchar_t *path, wchar_t *out, DWORD cch, bool *complete) {
  *complete = false;
  HANDLE file = CreateFileW(path, GENERIC_READ,
                            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                            OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE)
    return false;
  DWORD bytes = 0;
  const DWORD capacity = (cch - 1) * static_cast<DWORD>(sizeof(wchar_t));
  const BOOL readOk = ReadFile(file, out, capacity, &bytes, nullptr);
  CloseHandle(file);
  if (!readOk || bytes < sizeof(wchar_t)) {
    out[0] = L'\0';
    return false;
  }
  DWORD count = bytes / static_cast<DWORD>(sizeof(wchar_t));
  if (count >= cch)
    count = cch - 1;
  out[count] = L'\0';
  *complete = (out[count - 1] == L'\n');
  return true;
}

bool waitForCommandLine(const wchar_t *path, wchar_t *out, DWORD cch, DWORD timeoutMs) {
  out[0] = L'\0';
  for (DWORD waited = 0; waited <= timeoutMs; waited += 100) {
    bool complete = false;
    if (readCommandLine(path, out, cch, &complete) && complete)
      return true;
    Sleep(100);
  }
  out[0] = L'\0';
  return false;
}

// ---------------------------------------------------------------------------
// Localized helper types
// ---------------------------------------------------------------------------

typedef HRESULT(STDAPICALLTYPE *DllGetClassObjectFn)(REFCLSID, REFIID, void **);
typedef HRESULT(STDAPICALLTYPE *DllCanUnloadNowFn)();

// ---------------------------------------------------------------------------
// Invoke end-to-end: one plain "Open with FFChan" command (no --action)
// ---------------------------------------------------------------------------

void runInvokeTests(FS::IExplorerCommand *command) {
  FakeShellItem *item1 = new FakeShellItem(L"C:\\FFChan Test\\a b.mp4");
  FakeShellItem *item2 = new FakeShellItem(L"C:\\Videos\\plain.mp4");
  FS::IShellItem *items[2] = {item1, item2};
  FakeShellItemArray array(items, 2);

  DeleteFileW(g_outPath);
  HRESULT hr = command->Invoke(&array, nullptr);
  expectHr("Invoke returns S_OK", hr, S_OK);
  wchar_t *commandLine = new wchar_t[32768];
  if (waitForCommandLine(g_outPath, commandLine, 32768, 15000)) {
    expect(!contains(commandLine, L"--action"), "Invoke does not pass --action",
           "the command unexpectedly contains a preset");
    expect(contains(commandLine, L"\"C:\\FFChan Test\\a b.mp4\""),
           "Invoke quotes the spaced path per MSVCRT rules",
           "the spaced path is not quoted exactly");
    expect(contains(commandLine, L"C:\\Videos\\plain.mp4"),
           "Invoke passes the second path", "the second path is missing");
    expect(!contains(commandLine, L"\"C:\\Videos\\plain.mp4\""),
           "Invoke leaves the space-free path unquoted",
           "the plain path was unnecessarily quoted");
  } else {
    fail("Invoke launches the stub FFChan.exe", "no command line was recorded");
  }
  delete[] commandLine;

  FakeShellItemArray empty(nullptr, 0);
  hr = command->Invoke(&empty, nullptr);
  expect(FAILED(hr), "Invoke with no items fails", "empty selection unexpectedly succeeded");

  // The DLL must refuse to launch a missing FFChan.exe.
  if (DeleteFileW(g_exePath)) {
    hr = command->Invoke(&array, nullptr);
    expectHr("Invoke with FFChan.exe removed returns ERROR_FILE_NOT_FOUND", hr,
             HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND));
  } else {
    fail("remove FFChan.exe for the missing-exe case", "DeleteFileW failed");
  }

  item1->Release();
  item2->Release();
}

// ---------------------------------------------------------------------------
// Localized title mode (run after "wine reg add ... Titles /v open")
// ---------------------------------------------------------------------------

void runLocalizedTest(DllGetClassObjectFn getClassObject, DllCanUnloadNowFn canUnloadNow) {
  ::IClassFactory *factory = nullptr;
  HRESULT hr =
      getClassObject(FS::kClsid, FS::kIID_IClassFactory, reinterpret_cast<void **>(&factory));
  if (hr != S_OK || factory == nullptr) {
    fail("localized: DllGetClassObject", "class factory unavailable");
    return;
  }

  FS::IExplorerCommand *command = nullptr;
  hr = factory->CreateInstance(nullptr, FS::kIID_IExplorerCommand,
                               reinterpret_cast<void **>(&command));
  if (hr != S_OK || command == nullptr) {
    fail("localized: CreateInstance", "command unavailable");
    factory->Release();
    return;
  }

  LPWSTR title = nullptr;
  hr = command->GetTitle(nullptr, &title);
  if (hr == S_OK)
    expectTitle("localized open title is \"Localized Open\"", title, L"Localized Open");
  else
    expectHr("localized GetTitle returns S_OK", hr, S_OK);
  CoTaskMemFree(title);

  command->Release();
  factory->Release();
  expect(canUnloadNow() == S_OK, "localized: DllCanUnloadNow is S_OK after release",
         "the DLL still reports S_FALSE");
}

} // namespace

// ---------------------------------------------------------------------------
// main
// ---------------------------------------------------------------------------

int main(int argc, char **argv) {
  bool localizedOnly = false;
  for (int i = 1; i < argc; ++i) {
    if (lstrcmpA(argv[i], "--localized") == 0)
      localizedOnly = true;
  }

  if (!buildPaths()) {
    printf("FAIL host setup: cannot determine the module directory\n");
    return 2;
  }
  if (!resolveOutputPath()) {
    printf("FAIL host setup: test output path is too long\n");
    return 2;
  }
  SetEnvironmentVariableW(L"FFCHAN_TEST_OUT", g_outPath);

  HMODULE dll = LoadLibraryW(g_dllPath);
  if (dll == nullptr) {
    char path[32768];
    wideToUtf8(g_dllPath, path, static_cast<int>(sizeof(path)));
    printf("FAIL LoadLibraryW(%s): error %lu\n", path, static_cast<unsigned long>(GetLastError()));
    return 2;
  }

  DllGetClassObjectFn getClassObject = nullptr;
  DllCanUnloadNowFn canUnloadNow = nullptr;
  {
    FARPROC rawGetClassObject = GetProcAddress(dll, "DllGetClassObject");
    FARPROC rawCanUnloadNow = GetProcAddress(dll, "DllCanUnloadNow");
    static_assert(sizeof(getClassObject) == sizeof(rawGetClassObject), "FARPROC size mismatch");
    static_assert(sizeof(canUnloadNow) == sizeof(rawCanUnloadNow), "FARPROC size mismatch");
    memcpy(&getClassObject, &rawGetClassObject, sizeof(getClassObject));
    memcpy(&canUnloadNow, &rawCanUnloadNow, sizeof(canUnloadNow));
  }
  if (getClassObject == nullptr || canUnloadNow == nullptr) {
    printf("FAIL exports: DllGetClassObject / DllCanUnloadNow missing\n");
    FreeLibrary(dll);
    return 2;
  }

  if (localizedOnly) {
    runLocalizedTest(getClassObject, canUnloadNow);
    printSummary();
    FreeLibrary(dll);
    return g_failed == 0 ? 0 : 1;
  }

  expect(canUnloadNow() == S_OK, "DllCanUnloadNow returns S_OK before any object exists",
         "returned S_FALSE");

  void *wrongOut = reinterpret_cast<void *>(static_cast<INT_PTR>(1));
  GUID wrongClsid = {0x11111111, 0x2222, 0x3333, {0x44, 0x55, 0x66, 0x77, 0x88, 0x99, 0xAA, 0xBB}};
  HRESULT hr = getClassObject(wrongClsid, FS::kIID_IClassFactory, &wrongOut);
  expectHr("DllGetClassObject with a wrong CLSID returns CLASS_E_CLASSNOTAVAILABLE", hr,
           CLASS_E_CLASSNOTAVAILABLE);
  expect(wrongOut == nullptr, "wrong CLSID leaves the out pointer null", "out pointer was written");

  ::IClassFactory *factory = nullptr;
  hr = getClassObject(FS::kClsid, FS::kIID_IClassFactory, reinterpret_cast<void **>(&factory));
  expectHr("DllGetClassObject(kClsid, IID_IClassFactory) returns S_OK", hr, S_OK);
  if (factory == nullptr) {
    printSummary();
    FreeLibrary(dll);
    return 1;
  }

  FS::IExplorerCommand *command = nullptr;
  hr = factory->CreateInstance(nullptr, FS::kIID_IExplorerCommand,
                               reinterpret_cast<void **>(&command));
  expectHr("CreateInstance(IID_IExplorerCommand) returns S_OK", hr, S_OK);
  if (command == nullptr) {
    factory->Release();
    printSummary();
    FreeLibrary(dll);
    return 1;
  }

  FS::IExplorerCommand *unknownView = nullptr;
  hr = command->QueryInterface(::IID_IUnknown, reinterpret_cast<void **>(&unknownView));
  expectHr("command QueryInterface(IID_IUnknown) returns S_OK", hr, S_OK);
  if (unknownView != nullptr)
    unknownView->Release();

  GUID randomIid = {0xDEADBEEF, 0xCAFE, 0xBABE, {0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08}};
  void *randomOut = reinterpret_cast<void *>(static_cast<INT_PTR>(1));
  hr = command->QueryInterface(randomIid, &randomOut);
  expectHr("command QueryInterface(random IID) returns E_NOINTERFACE", hr, E_NOINTERFACE);
  expect(randomOut == nullptr, "command QueryInterface(random IID) nulls the out pointer",
         "out pointer was written");

  FS::IExplorerCommand *sdkView = nullptr;
  hr = command->QueryInterface(::IID_IExplorerCommand, reinterpret_cast<void **>(&sdkView));
  expectHr("SDK ABI: QueryInterface(IID_IExplorerCommand) returns S_OK", hr, S_OK);
  if (sdkView != nullptr)
    sdkView->Release();

  LPWSTR title = nullptr;
  hr = command->GetTitle(nullptr, &title);
  if (hr == S_OK)
    expectTitle("GetTitle is \"Open with FFChan\"", title, L"Open with FFChan");
  else
    expectHr("GetTitle returns S_OK", hr, S_OK);
  CoTaskMemFree(title);

  LPWSTR icon = nullptr;
  hr = command->GetIcon(nullptr, &icon);
  if (hr == S_OK)
    expect(endsWith(icon, L"\\FFChan.exe,0"), "GetIcon ends with \\FFChan.exe,0",
           "unexpected icon path");
  else
    expectHr("GetIcon returns S_OK", hr, S_OK);
  CoTaskMemFree(icon);

  FS::EXPCMDFLAGS flags = static_cast<FS::EXPCMDFLAGS>(0x7F);
  hr = command->GetFlags(&flags);
  expectHr("GetFlags returns S_OK", hr, S_OK);
  expect(flags == FS::ECF_DEFAULT, "GetFlags == ECF_DEFAULT",
         "command unexpectedly advertises subcommands");
  expectSdkInt("SDK ABI: GetFlags == SDK ECF_DEFAULT (0x0)", static_cast<int>(flags),
               static_cast<int>(::ECF_DEFAULT));

  FS::EXPCMDSTATE state = static_cast<FS::EXPCMDSTATE>(0x7F);
  hr = command->GetState(nullptr, FALSE, &state);
  expectHr("GetState returns S_OK", hr, S_OK);
  expect(state == FS::ECS_ENABLED, "GetState == ECS_ENABLED", "command is not enabled");
  expectSdkInt("SDK ABI: GetState == SDK ECS_ENABLED (0x0)", static_cast<int>(state),
               static_cast<int>(::ECS_ENABLED));

  GUID canonical = {};
  hr = command->GetCanonicalName(&canonical);
  expectHr("GetCanonicalName returns S_OK", hr, S_OK);
  expect(!guidIsZero(canonical), "GetCanonicalName is a non-zero GUID", "GUID is all zeroes");

  FS::IEnumExplorerCommand *enumerator = reinterpret_cast<FS::IEnumExplorerCommand *>(
      static_cast<INT_PTR>(1));
  hr = command->EnumSubCommands(&enumerator);
  expectHr("EnumSubCommands returns E_NOTIMPL", hr, E_NOTIMPL);
  expect(enumerator == nullptr, "EnumSubCommands nulls the out pointer", "out pointer was written");

  hr = command->Invoke(nullptr, nullptr);
  expect(FAILED(hr), "Invoke(nullptr) fails", "null item array unexpectedly succeeded");

  runInvokeTests(command);

  command->Release();
  factory->Release();
  expect(canUnloadNow() == S_OK, "DllCanUnloadNow returns S_OK after all objects are released",
         "the DLL still reports S_FALSE (refcount leak)");

  printSummary();
  FreeLibrary(dll);
  return g_failed == 0 ? 0 : 1;
}
