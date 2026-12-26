#include "shell_ext.h"
#include "prop_page.h"

#include <shellapi.h>
#include <shlwapi.h>
#include <strsafe.h>

#include <new>

namespace hashpeek {

// {7B4C9E21-3A5F-4D8E-9C12-6F8A1E4D2B90}
const CLSID CLSID_HashPeekExt = {
    0x7b4c9e21, 0x3a5f, 0x4d8e, { 0x9c, 0x12, 0x6f, 0x8a, 0x1e, 0x4d, 0x2b, 0x90 }
};

const wchar_t* kClsidString = L"{7B4C9E21-3A5F-4D8E-9C12-6F8A1E4D2B90}";

HINSTANCE g_hInstance = nullptr;
std::atomic<long> g_dllRefCount{0};

// ---------------------------------------------------------------------------
// CHashPeekExt
// ---------------------------------------------------------------------------
CHashPeekExt::CHashPeekExt() {
    g_dllRefCount.fetch_add(1, std::memory_order_relaxed);
}

CHashPeekExt::~CHashPeekExt() {
    g_dllRefCount.fetch_sub(1, std::memory_order_acq_rel);
}

IFACEMETHODIMP CHashPeekExt::QueryInterface(REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;

    if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IShellExtInit)) {
        *ppv = static_cast<IShellExtInit*>(this);
    } else if (IsEqualIID(riid, IID_IShellPropSheetExt)) {
        *ppv = static_cast<IShellPropSheetExt*>(this);
    } else {
        return E_NOINTERFACE;
    }

    AddRef();
    return S_OK;
}

IFACEMETHODIMP_(ULONG) CHashPeekExt::AddRef() {
    return static_cast<ULONG>(refCount_.fetch_add(1, std::memory_order_relaxed) + 1);
}

IFACEMETHODIMP_(ULONG) CHashPeekExt::Release() {
    long count = refCount_.fetch_sub(1, std::memory_order_acq_rel) - 1;
    if (count == 0) {
        delete this;
    }
    return static_cast<ULONG>(count);
}

IFACEMETHODIMP CHashPeekExt::Initialize(
    PCIDLIST_ABSOLUTE,
    IDataObject* pdtobj,
    HKEY) {
    if (!pdtobj) return E_INVALIDARG;

    FORMATETC fe{};
    fe.cfFormat = CF_HDROP;
    fe.ptd = nullptr;
    fe.dwAspect = DVASPECT_CONTENT;
    fe.lindex = -1;
    fe.tymed = TYMED_HGLOBAL;

    STGMEDIUM stm{};
    if (FAILED(pdtobj->GetData(&fe, &stm))) {
        return E_FAIL;
    }

    HRESULT hr = E_FAIL;
    HDROP hDrop = static_cast<HDROP>(GlobalLock(stm.hGlobal));
    if (hDrop) {
        UINT fileCount = DragQueryFileW(hDrop, 0xFFFFFFFFu, nullptr, 0);
        if (fileCount == 1) {
            UINT len = DragQueryFileW(hDrop, 0, nullptr, 0);
            if (len > 0) {
                std::wstring path(len + 1, L'\0');
                if (DragQueryFileW(hDrop, 0, path.data(), len + 1) > 0) {
                    path.resize(len);
                    DWORD attrs = GetFileAttributesW(path.c_str());
                    if (attrs != INVALID_FILE_ATTRIBUTES &&
                        (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0) {
                        filePath_ = std::move(path);
                        hr = S_OK;
                    }
                }
            }
        }
        GlobalUnlock(stm.hGlobal);
    }

    ReleaseStgMedium(&stm);
    return hr;
}

IFACEMETHODIMP CHashPeekExt::AddPages(LPFNSVADDPROPSHEETPAGE pfnAddPage, LPARAM lParam) {
    if (!pfnAddPage || filePath_.empty()) return E_FAIL;

    HPROPSHEETPAGE hPage = CreateHashPropertyPage(g_hInstance, filePath_);
    if (!hPage) return E_OUTOFMEMORY;

    if (!pfnAddPage(hPage, lParam)) {
        DestroyPropertySheetPage(hPage);
        return E_FAIL;
    }
    return S_OK;
}

IFACEMETHODIMP CHashPeekExt::ReplacePage(EXPPS, LPFNSVADDPROPSHEETPAGE, LPARAM) {
    return E_NOTIMPL;
}

// ---------------------------------------------------------------------------
// CHashPeekClassFactory
// ---------------------------------------------------------------------------
CHashPeekClassFactory::CHashPeekClassFactory() {
    g_dllRefCount.fetch_add(1, std::memory_order_relaxed);
}

CHashPeekClassFactory::~CHashPeekClassFactory() {
    g_dllRefCount.fetch_sub(1, std::memory_order_acq_rel);
}

IFACEMETHODIMP CHashPeekClassFactory::QueryInterface(REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;

    if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IClassFactory)) {
        *ppv = static_cast<IClassFactory*>(this);
        AddRef();
        return S_OK;
    }
    return E_NOINTERFACE;
}

IFACEMETHODIMP_(ULONG) CHashPeekClassFactory::AddRef() {
    return static_cast<ULONG>(refCount_.fetch_add(1, std::memory_order_relaxed) + 1);
}

IFACEMETHODIMP_(ULONG) CHashPeekClassFactory::Release() {
    long count = refCount_.fetch_sub(1, std::memory_order_acq_rel) - 1;
    if (count == 0) {
        delete this;
    }
    return static_cast<ULONG>(count);
}

IFACEMETHODIMP CHashPeekClassFactory::CreateInstance(IUnknown* pUnkOuter, REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (pUnkOuter != nullptr) return CLASS_E_NOAGGREGATION;

    CHashPeekExt* ext = new (std::nothrow) CHashPeekExt();
    if (!ext) return E_OUTOFMEMORY;

    HRESULT hr = ext->QueryInterface(riid, ppv);
    ext->Release();
    return hr;
}

IFACEMETHODIMP CHashPeekClassFactory::LockServer(BOOL fLock) {
    if (fLock) {
        g_dllRefCount.fetch_add(1, std::memory_order_relaxed);
    } else {
        g_dllRefCount.fetch_sub(1, std::memory_order_acq_rel);
    }
    return S_OK;
}

// ---------------------------------------------------------------------------
// Registry Registration Helpers (supports both HKLM and per-user HKCU)
// ---------------------------------------------------------------------------
namespace {

HRESULT SetRegStringValue(HKEY hRoot, const wchar_t* subKey, const wchar_t* valueName, const wchar_t* data) {
    HKEY hKey = nullptr;
    LONG res = RegCreateKeyExW(hRoot, subKey, 0, nullptr, REG_OPTION_NON_VOLATILE,
                               KEY_WRITE, nullptr, &hKey, nullptr);
    if (res != ERROR_SUCCESS) return HRESULT_FROM_WIN32(res);

    DWORD cb = static_cast<DWORD>((wcslen(data) + 1) * sizeof(wchar_t));
    res = RegSetValueExW(hKey, valueName, 0, REG_SZ, reinterpret_cast<const BYTE*>(data), cb);
    RegCloseKey(hKey);
    return HRESULT_FROM_WIN32(res);
}

HRESULT RegisterInRoot(HKEY hRoot) {
    wchar_t modulePath[MAX_PATH] = {};
    if (GetModuleFileNameW(g_hInstance, modulePath, MAX_PATH) == 0) {
        return HRESULT_FROM_WIN32(GetLastError());
    }

    std::wstring clsidKey = std::wstring(L"Software\\Classes\\CLSID\\") + kClsidString;
    std::wstring inprocKey = clsidKey + L"\\InprocServer32";
    std::wstring handlerKey = L"Software\\Classes\\*\\shellex\\PropertySheetHandlers\\HashPeek";

    HRESULT hr = SetRegStringValue(hRoot, clsidKey.c_str(), nullptr, L"HashPeek Property Sheet Extension");
    if (FAILED(hr)) return hr;

    hr = SetRegStringValue(hRoot, inprocKey.c_str(), nullptr, modulePath);
    if (FAILED(hr)) return hr;

    hr = SetRegStringValue(hRoot, inprocKey.c_str(), L"ThreadingModel", L"Apartment");
    if (FAILED(hr)) return hr;

    hr = SetRegStringValue(hRoot, handlerKey.c_str(), nullptr, kClsidString);
    if (FAILED(hr)) return hr;

    // Also register under Shell Extensions\Approved when installing machine-wide
    if (hRoot == HKEY_LOCAL_MACHINE) {
        SetRegStringValue(
            HKEY_LOCAL_MACHINE,
            L"Software\\Microsoft\\Windows\\CurrentVersion\\Shell Extensions\\Approved",
            kClsidString,
            L"HashPeek Property Sheet Extension");
    }

    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    return S_OK;
}

HRESULT UnregisterInRoot(HKEY hRoot) {
    std::wstring clsidKey = std::wstring(L"Software\\Classes\\CLSID\\") + kClsidString;
    std::wstring handlerKey = L"Software\\Classes\\*\\shellex\\PropertySheetHandlers\\HashPeek";

    RegDeleteTreeW(hRoot, handlerKey.c_str());
    RegDeleteTreeW(hRoot, clsidKey.c_str());

    if (hRoot == HKEY_LOCAL_MACHINE) {
        HKEY hKey = nullptr;
        if (RegOpenKeyExW(
                HKEY_LOCAL_MACHINE,
                L"Software\\Microsoft\\Windows\\CurrentVersion\\Shell Extensions\\Approved",
                0, KEY_WRITE, &hKey) == ERROR_SUCCESS) {
            RegDeleteValueW(hKey, kClsidString);
            RegCloseKey(hKey);
        }
    }

    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    return S_OK;
}

} // namespace

} // namespace hashpeek

// ---------------------------------------------------------------------------
// Standard DLL Entry Points
// ---------------------------------------------------------------------------
BOOL APIENTRY DllMain(HMODULE hModule, DWORD ulReason, LPVOID) {
    if (ulReason == DLL_PROCESS_ATTACH) {
        hashpeek::g_hInstance = hModule;
        DisableThreadLibraryCalls(hModule);
    }
    return TRUE;
}

STDAPI DllCanUnloadNow() {
    return (hashpeek::g_dllRefCount.load(std::memory_order_acquire) == 0) ? S_OK : S_FALSE;
}

STDAPI DllGetClassObject(REFCLSID rclsid, REFIID riid, LPVOID* ppv) {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;

    if (!IsEqualCLSID(rclsid, hashpeek::CLSID_HashPeekExt)) {
        return CLASS_E_CLASSNOTAVAILABLE;
    }

    auto* factory = new (std::nothrow) hashpeek::CHashPeekClassFactory();
    if (!factory) return E_OUTOFMEMORY;

    HRESULT hr = factory->QueryInterface(riid, ppv);
    factory->Release();
    return hr;
}

STDAPI DllRegisterServer() {
    // Try machine-wide first; if not elevated, seamlessly fall back to per-user HKCU.
    HRESULT hr = hashpeek::RegisterInRoot(HKEY_LOCAL_MACHINE);
    if (hr == HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED)) {
        hr = hashpeek::RegisterInRoot(HKEY_CURRENT_USER);
    }
    return hr;
}

STDAPI DllUnregisterServer() {
    hashpeek::UnregisterInRoot(HKEY_LOCAL_MACHINE);
    hashpeek::UnregisterInRoot(HKEY_CURRENT_USER);
    return S_OK;
}

STDAPI DllInstall(BOOL bInstall, LPCWSTR pszCmdLine) {
    bool perUser = (pszCmdLine != nullptr && _wcsicmp(pszCmdLine, L"user") == 0);
    HKEY root = perUser ? HKEY_CURRENT_USER : HKEY_LOCAL_MACHINE;
    if (bInstall) {
        HRESULT hr = hashpeek::RegisterInRoot(root);
        if (!perUser && hr == HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED)) {
            hr = hashpeek::RegisterInRoot(HKEY_CURRENT_USER);
        }
        return hr;
    } else {
        return hashpeek::UnregisterInRoot(root);
    }
}
