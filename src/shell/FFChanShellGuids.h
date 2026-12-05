// Identity shared by FFChan.exe (which writes the registry from its settings
// page) and FFChanShell.dll (the COM handler behind the Windows 11 context
// menu). Kept in one header so both sides can never drift apart.
#pragma once

// Fixed CLSID of the FFChan Explorer command handler.
#define FFCHAN_SHELL_CLSID "{7C3F9A52-41D8-4E6B-B2A7-5F0E8C1D9B34}"
// The handler DLL always lives next to FFChan.exe.
#define FFCHAN_SHELL_DLL "FFChanShell.dll"
// Registry value name of the DLL's apartment threading model.
#define FFCHAN_SHELL_THREADING "Apartment"
// Subkey of the CLSID that holds the localized menu titles (written by FFChan,
// read by the DLL): only the "open" entry is used now.
#define FFCHAN_SHELL_TITLES_SUBKEY "Titles"

#if defined(_WIN32)
#include <guiddef.h>
namespace FFChanShell {
// {7C3F9A52-41D8-4E6B-B2A7-5F0E8C1D9B34}
constexpr GUID kClsid = {0x7c3f9a52, 0x41d8, 0x4e6b, {0xb2, 0xa7, 0x5f, 0x0e, 0x8c, 0x1d, 0x9b, 0x34}};
} // namespace FFChanShell
#endif
