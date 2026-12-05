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

constexpr GUID kIID_IUnknown = {0x00000000, 0x0000, 0x0000, {0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}};
constexpr GUID kIID_IClassFactory = {0x00000001, 0x0000, 0x0000, {0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}};
constexpr GUID kIID_IExplorerCommand = {0xa08ce4d0, 0xfa25, 0x44ab, {0xb5, 0x7c, 0xc7, 0xb1, 0xc3, 0x23, 0xe0, 0xb9}};
constexpr GUID kIID_IEnumExplorerCommand = {
    0xa88826f8, 0x186f, 0x4987, {0xaa, 0xde, 0xea, 0x0c, 0xef, 0x8f, 0xbf, 0xe8}};

// Raw vtable slots used by the test host to build fake selection objects
// without linking against the shell itself.
constexpr int kShellItemGetDisplayNameSlot = 5; // IUnknown(3) + BindToHandler + GetParent
constexpr int kShellItemArrayGetCountSlot = 8;  // IUnknown(3) + 5 methods
constexpr int kShellItemArrayGetItemAtSlot = 9;

} // namespace FFChanShell
