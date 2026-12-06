// Vtable-compatible copies of the COM interfaces FFChanShell.dll implements or
// calls. They are declared locally (instead of relying on <shobjidl_core.h>)
// so the handler builds with any Windows SDK / MinGW header version and the
// Wine-based contract test can include the very same declarations.
//
// Windows only.
#pragma once

#include <windows.h>
#include <objbase.h>

namespace FFChanShell {

struct IBindCtx;
struct IEnumShellItems;
struct tagPROPERTYKEY;
using REFPROPERTYKEY = const tagPROPERTYKEY &;

enum SIGDN : unsigned long { SIGDN_FILESYSPATH = 0x80058000 };
using SFGAOF = unsigned long;
enum GETPROPERTYSTOREFLAGS : int;
enum EXPCMDSTATE : int { ECS_ENABLED = 0 };
enum EXPCMDFLAGS : int { ECF_DEFAULT = 0, ECF_HASSUBCOMMANDS = 1 };

// {43826D1E-E28F-4AED-85EC-D36C3E17C4FB}
struct IShellItem : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE BindToHandler(IBindCtx *pbc, REFGUID bhid, REFIID riid, void **ppv) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetParent(IShellItem **ppsi) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetDisplayName(SIGDN sigdnName, LPWSTR *ppszName) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetAttributes(SFGAOF sfgaoMask, SFGAOF *psfgaoAttribs) = 0;
  virtual HRESULT STDMETHODCALLTYPE Compare(IShellItem *psi, INT32 hint, int *piOrder) = 0;
};

// {B63EA76D-1F85-456F-A19C-4815E888B0D1}
struct IShellItemArray : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE BindToHandler(IBindCtx *pbc, REFGUID bhid, REFIID riid, void **ppvOut) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetPropertyStore(GETPROPERTYSTOREFLAGS flags, REFIID riid, void **ppv) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetPropertyDescriptionList(REFPROPERTYKEY keyType, REFIID riid, void **ppv) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetAttributes(SFGAOF sfgaoMask, SFGAOF *psfgaoAttribs) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetCount(DWORD *pdwNumItems) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetItemAt(DWORD dwIndex, IShellItem **ppsi) = 0;
  virtual HRESULT STDMETHODCALLTYPE EnumItems(IEnumShellItems **ppenumShellItems) = 0;
};

struct IEnumExplorerCommand;

// {A08CE4D0-FA25-44AB-B57C-C7B1C323E0B9}
struct IExplorerCommand : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE GetTitle(IShellItemArray *psiItemArray, LPWSTR *ppszName) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetIcon(IShellItemArray *psiItemArray, LPWSTR *ppszIcon) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetToolTip(IShellItemArray *psiItemArray, LPWSTR *ppszInfotip) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetCanonicalName(GUID *pguidCommandName) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetState(IShellItemArray *psiItemArray, BOOL fOkToBeSlow,
                                             EXPCMDSTATE *pCmdState) = 0;
  virtual HRESULT STDMETHODCALLTYPE Invoke(IShellItemArray *psiItemArray, IBindCtx *pbc) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetFlags(EXPCMDFLAGS *pFlags) = 0;
  virtual HRESULT STDMETHODCALLTYPE EnumSubCommands(IEnumExplorerCommand **ppEnum) = 0;
};

// {A88826F8-186F-4987-AADE-EA0CEF8FBFE8}
struct IEnumExplorerCommand : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE Next(ULONG celt, IExplorerCommand **pUICommand, ULONG *pceltFetched) = 0;
  virtual HRESULT STDMETHODCALLTYPE Skip(ULONG celt) = 0;
  virtual HRESULT STDMETHODCALLTYPE Reset() = 0;
  virtual HRESULT STDMETHODCALLTYPE Clone(IEnumExplorerCommand **ppenum) = 0;
};

// {FC4801A3-2BA9-11CF-A229-00AA003D7352}
struct IObjectWithSite : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE SetSite(IUnknown *pUnkSite) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetSite(REFIID riid, void **ppvSite) = 0;
};

// {6D5140C1-7436-11CE-8034-00AA006009FA}
struct IServiceProvider : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE QueryService(REFGUID guidService, REFIID riid, void **ppvObject) = 0;
};

// {00000114-0000-0000-C000-000000000046}
struct IOleWindow : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE GetWindow(HWND *phwnd) = 0;
  virtual HRESULT STDMETHODCALLTYPE ContextSensitiveHelp(BOOL fEnterMode) = 0;
};

// {000214E2-0000-0000-C000-000000000046} (only slots up to QueryActiveShellView are needed)
struct IShellBrowser : public IOleWindow {
  virtual HRESULT STDMETHODCALLTYPE InsertMenusSB(HMENU hmenuShared, void *lpMenuWidths) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetMenuSB(HMENU hmenuShared, void *holemenuRes, HWND hwndActiveObject) = 0;
  virtual HRESULT STDMETHODCALLTYPE RemoveMenusSB(HMENU hmenuShared) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetStatusTextSB(LPCWSTR pszStatusText) = 0;
  virtual HRESULT STDMETHODCALLTYPE EnableModelessSB(BOOL fEnable) = 0;
  virtual HRESULT STDMETHODCALLTYPE TranslateAcceleratorSB(MSG *pmsg, WORD wID) = 0;
  virtual HRESULT STDMETHODCALLTYPE BrowseObject(const void *pidl, UINT wFlags) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetViewStateStream(DWORD grfMode, IUnknown **ppStrm) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetControlWindow(UINT id, HWND *phwnd) = 0;
  virtual HRESULT STDMETHODCALLTYPE SendControlMsg(UINT id, UINT uMsg, WPARAM wParam, LPARAM lParam,
                                                   LRESULT *pret) = 0;
  virtual HRESULT STDMETHODCALLTYPE QueryActiveShellView(IUnknown **ppshv) = 0;
};

// {CDE725B0-CCC9-4519-917E-325D72FAB4CE} (only slots up to GetFolder are needed)
struct IFolderView : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE GetCurrentViewMode(UINT *pViewMode) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetCurrentViewMode(UINT ViewMode) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetFolder(REFIID riid, void **ppv) = 0;
};

constexpr GUID kIID_IUnknown = {0x00000000, 0x0000, 0x0000, {0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}};
constexpr GUID kIID_IClassFactory = {0x00000001, 0x0000, 0x0000, {0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}};
constexpr GUID kIID_IShellItem = {0x43826d1e, 0xe28f, 0x4aed, {0x85, 0xec, 0xd3, 0x6c, 0x3e, 0x17, 0xc4, 0xfb}};
constexpr GUID kIID_IExplorerCommand = {0xa08ce4d0, 0xfa25, 0x44ab, {0xb5, 0x7c, 0xc7, 0xb1, 0xc3, 0x23, 0xe0, 0xb9}};
constexpr GUID kIID_IEnumExplorerCommand = {
    0xa88826f8, 0x186f, 0x4987, {0xaa, 0xde, 0xea, 0x0c, 0xef, 0x8f, 0xbf, 0xe8}};
constexpr GUID kIID_IObjectWithSite = {0xfc4801a3, 0x2ba9, 0x11cf, {0xa2, 0x29, 0x00, 0xaa, 0x00, 0x3d, 0x73, 0x52}};
constexpr GUID kIID_IServiceProvider = {0x6d5140c1, 0x7436, 0x11ce, {0x80, 0x34, 0x00, 0xaa, 0x00, 0x60, 0x09, 0xfa}};
constexpr GUID kSID_STopLevelBrowser = {0x4c96be40, 0x915c, 0x11cf, {0x99, 0xd3, 0x00, 0xaa, 0x00, 0x4a, 0xe8, 0x37}};
constexpr GUID kIID_IShellBrowser = {0x000214e2, 0x0000, 0x0000, {0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}};
constexpr GUID kIID_IFolderView = {0xcde725b0, 0xccc9, 0x4519, {0x91, 0x7e, 0x32, 0x5d, 0x72, 0xfa, 0xb4, 0xce}};

// Raw vtable slots used by the test host to build fake selection objects
// without linking against the shell itself.
constexpr int kShellItemGetDisplayNameSlot = 5; // IUnknown(3) + BindToHandler + GetParent
constexpr int kShellItemArrayGetCountSlot = 8;  // IUnknown(3) + 5 methods
constexpr int kShellItemArrayGetItemAtSlot = 9;

} // namespace FFChanShell
