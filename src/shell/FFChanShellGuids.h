// Identity shared by FFChan.exe (which writes the registry from its settings
// page) and FFChanShell.dll (the COM handler behind the Windows 11 context
// menu). Kept in one header so both sides can never drift apart.
#pragma once

// Fixed CLSID of the FFChan Explorer command handler.
#define FFCHAN_SHELL_CLSID "{7C3F9A52-41D8-4E6B-B2A7-5F0E8C1D9B34}"
// The handler DLL, sparse package and signing cert always live next to FFChan.exe.
#define FFCHAN_SHELL_DLL "FFChanShell.dll"
#define FFCHAN_SHELL_MSIX "FFChanShell.msix"
#define FFCHAN_SHELL_CER "FFChanShell.cer"
// Sparse package identity declared in packaging/windows/AppxManifest.xml.in.
#define FFCHAN_SHELL_PACKAGE_NAME "FFChan.Shell"
#define FFCHAN_SHELL_PUBLISHER "CN=FFChan"
// Registry value name of the DLL's apartment threading model.
#define FFCHAN_SHELL_THREADING "Apartment"
// Per-user registry subkey holding the localized menu titles (written by
// FFChan, read by the DLL even when hosted in a packaged COM surrogate where
// Software\Classes\CLSID may be virtualized).
#define FFCHAN_SHELL_APP_SUBKEY "Software\\FFChan\\Shell"
// Legacy subkey of the CLSID kept as a fallback for localized menu titles.
#define FFCHAN_SHELL_TITLES_SUBKEY "Titles"

#if defined(_WIN32)
#include <guiddef.h>
namespace FFChanShell {
// {7C3F9A52-41D8-4E6B-B2A7-5F0E8C1D9B34}
constexpr GUID kClsid = {0x7c3f9a52, 0x41d8, 0x4e6b, {0xb2, 0xa7, 0x5f, 0x0e, 0x8c, 0x1d, 0x9b, 0x34}};
} // namespace FFChanShell
#endif
