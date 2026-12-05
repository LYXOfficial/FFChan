// tests/win/StubFFChan.cpp
//
// Minimal stand-in for FFChan.exe used by ShellHandlerHost.exe.  It writes the
// raw wide command line it was launched with (GetCommandLineW()) to the file
// named by the FFCHAN_TEST_OUT environment variable, then exits 0.  The host
// waits for the trailing newline to know the write completed.
//
// Build with MinGW-w64:
//   x86_64-w64-mingw32-g++ -std=c++17 -O2 -Wall -Wextra -fno-exceptions
//     -fno-rtti -s -o FFChan.exe tests/win/StubFFChan.cpp
//     -static -static-libgcc -static-libstdc++

#include <windows.h>

int main() {
  wchar_t path[32768];
  const DWORD length = GetEnvironmentVariableW(L"FFCHAN_TEST_OUT", path,
                                               static_cast<DWORD>(32768));
  if (length == 0 || length >= 32768)
    return 2;

  const wchar_t *commandLine = GetCommandLineW();
  const DWORD commandChars = static_cast<DWORD>(lstrlenW(commandLine));

  HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                            FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE)
    return 3;

  DWORD written = 0;
  const DWORD commandBytes = commandChars * static_cast<DWORD>(sizeof(wchar_t));
  const BOOL commandOk = WriteFile(file, commandLine, commandBytes, &written, nullptr);

  const wchar_t newline = L'\n';
  DWORD newlineWritten = 0;
  const BOOL newlineOk = WriteFile(file, &newline, static_cast<DWORD>(sizeof(wchar_t)),
                                   &newlineWritten, nullptr);
  CloseHandle(file);

  if (!commandOk || written != commandBytes || !newlineOk ||
      newlineWritten != sizeof(wchar_t))
    return 4;
  return 0;
}
