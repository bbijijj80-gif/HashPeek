#pragma once

#include <windows.h>
#include <shlobj.h>
#include <atomic>
#include <string>

namespace hashpeek {

// {7B4C9E21-3A5F-4D8E-9C12-6F8A1E4D2B90}
extern const CLSID CLSID_HashPeekExt;
extern const wchar_t* kClsidString;

extern HINSTANCE g_hInstance;
extern std::atomic<long> g_dllRefCount;

class CHashPeekExt final : public IShellExtInit, public IShellPropSheetExt {
public:
    CHashPeekExt();
    ~CHashPeekExt();

    // IUnknown
    IFACEMETHODIMP QueryInterface(REFIID riid, void** ppv) override;
    IFACEMETHODIMP_(ULONG) AddRef() override;
    IFACEMETHODIMP_(ULONG) Release() override;

    // IShellExtInit
    IFACEMETHODIMP Initialize(
        PCIDLIST_ABSOLUTE pidlFolder,
        IDataObject* pdtobj,
        HKEY hkeyProgID) override;

    // IShellPropSheetExt
    IFACEMETHODIMP AddPages(LPFNSVADDPROPSHEETPAGE pfnAddPage, LPARAM lParam) override;
    IFACEMETHODIMP ReplacePage(EXPPS uPageID, LPFNSVADDPROPSHEETPAGE pfnReplaceWith, LPARAM lParam) override;

private:
    std::atomic<long> refCount_{1};
    std::wstring filePath_;
};

class CHashPeekClassFactory final : public IClassFactory {
public:
    CHashPeekClassFactory();
    ~CHashPeekClassFactory();

    // IUnknown
    IFACEMETHODIMP QueryInterface(REFIID riid, void** ppv) override;
    IFACEMETHODIMP_(ULONG) AddRef() override;
    IFACEMETHODIMP_(ULONG) Release() override;

    // IClassFactory
    IFACEMETHODIMP CreateInstance(IUnknown* pUnkOuter, REFIID riid, void** ppv) override;
    IFACEMETHODIMP LockServer(BOOL fLock) override;

private:
    std::atomic<long> refCount_{1};
};

} // namespace hashpeek
