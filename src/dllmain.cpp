#include "asio_abi.h"
#include "asio_driver.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <atomic>
#include <string>

namespace {

HMODULE g_hModule = nullptr;
std::atomic<LONG> g_dllRefCount{ 0 };

class KiwiEarsClassFactory final : public IClassFactory {
public:
    KiwiEarsClassFactory() { kiwiears::dllAddRef(); }
    ~KiwiEarsClassFactory() { kiwiears::dllRelease(); }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppvObject) override {
        if (!ppvObject) return E_POINTER;
        *ppvObject = nullptr;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IClassFactory)) {
            *ppvObject = static_cast<IClassFactory*>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override {
        return refCount_.fetch_add(1, std::memory_order_relaxed) + 1;
    }

    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG c = refCount_.fetch_sub(1, std::memory_order_acq_rel) - 1;
        if (c == 0) {
            delete this;
        }
        return c;
    }

    HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown* pUnkOuter, REFIID riid, void** ppvObject) override {
        if (!ppvObject) return E_POINTER;
        *ppvObject = nullptr;
        if (pUnkOuter != nullptr) return CLASS_E_NOAGGREGATION;

        auto* driver = new (std::nothrow) kiwiears::KiwiEarsAD1AsioDriver();
        if (!driver) return E_OUTOFMEMORY;

        HRESULT hr = driver->QueryInterface(riid, ppvObject);
        driver->Release();
        return hr;
    }

    HRESULT STDMETHODCALLTYPE LockServer(BOOL fLock) override {
        if (fLock) {
            kiwiears::dllAddRef();
        } else {
            kiwiears::dllRelease();
        }
        return S_OK;
    }

private:
    std::atomic<ULONG> refCount_{ 1 };
};

LONG setRegString(HKEY root, const wchar_t* subkey, const wchar_t* valueName, const wchar_t* data) {
    HKEY key = nullptr;
    DWORD disp = 0;
    LONG rc = RegCreateKeyExW(root, subkey, 0, nullptr, 0, KEY_WRITE, nullptr, &key, &disp);
    if (rc != ERROR_SUCCESS) return rc;
    rc = RegSetValueExW(key, valueName, 0, REG_SZ,
                        reinterpret_cast<const BYTE*>(data),
                        static_cast<DWORD>((wcslen(data) + 1) * sizeof(wchar_t)));
    RegCloseKey(key);
    return rc;
}

} // namespace

namespace kiwiears {

void dllAddRef() noexcept {
    g_dllRefCount.fetch_add(1, std::memory_order_relaxed);
}

void dllRelease() noexcept {
    g_dllRefCount.fetch_sub(1, std::memory_order_acq_rel);
}

} // namespace kiwiears

BOOL APIENTRY DllMain(HMODULE hModule, DWORD ul_reason_for_call, LPVOID /*lpReserved*/) {
    if (ul_reason_for_call == DLL_PROCESS_ATTACH) {
        g_hModule = hModule;
        DisableThreadLibraryCalls(hModule);
    }
    return TRUE;
}

STDAPI DllGetClassObject(REFCLSID rclsid, REFIID riid, LPVOID* ppv) {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (!IsEqualCLSID(rclsid, CLSID_KiwiEarsAD1ASIO)) {
        return CLASS_E_CLASSNOTAVAILABLE;
    }
    auto* factory = new (std::nothrow) KiwiEarsClassFactory();
    if (!factory) return E_OUTOFMEMORY;

    HRESULT hr = factory->QueryInterface(riid, ppv);
    factory->Release();
    return hr;
}

STDAPI DllCanUnloadNow() {
    return (g_dllRefCount.load(std::memory_order_acquire) == 0) ? S_OK : S_FALSE;
}

STDAPI DllRegisterServer() {
    wchar_t modulePath[MAX_PATH] = {};
    if (GetModuleFileNameW(g_hModule, modulePath, MAX_PATH) == 0) {
        return HRESULT_FROM_WIN32(GetLastError());
    }

    const std::wstring clsidKey  = std::wstring(L"CLSID\\") + kKiwiEarsAD1AsioClsidStr;
    const std::wstring inprocKey = clsidKey + L"\\InprocServer32";
    const std::wstring asioKey   = std::wstring(L"SOFTWARE\\ASIO\\") + kKiwiEarsAD1AsioRegName;

    LONG rc = setRegString(HKEY_CLASSES_ROOT, clsidKey.c_str(), nullptr, kKiwiEarsAD1AsioRegName);
    if (rc != ERROR_SUCCESS) return HRESULT_FROM_WIN32(rc);

    rc = setRegString(HKEY_CLASSES_ROOT, inprocKey.c_str(), nullptr, modulePath);
    if (rc != ERROR_SUCCESS) return HRESULT_FROM_WIN32(rc);

    rc = setRegString(HKEY_CLASSES_ROOT, inprocKey.c_str(), L"ThreadingModel", L"Apartment");
    if (rc != ERROR_SUCCESS) return HRESULT_FROM_WIN32(rc);

    rc = setRegString(HKEY_LOCAL_MACHINE, asioKey.c_str(), L"CLSID", kKiwiEarsAD1AsioClsidStr);
    if (rc != ERROR_SUCCESS) return HRESULT_FROM_WIN32(rc);

    rc = setRegString(HKEY_LOCAL_MACHINE, asioKey.c_str(), L"Description", kKiwiEarsAD1AsioRegName);
    if (rc != ERROR_SUCCESS) return HRESULT_FROM_WIN32(rc);

    return S_OK;
}

STDAPI DllUnregisterServer() {
    const std::wstring clsidKey = std::wstring(L"CLSID\\") + kKiwiEarsAD1AsioClsidStr;
    const std::wstring asioKey  = std::wstring(L"SOFTWARE\\ASIO\\") + kKiwiEarsAD1AsioRegName;

    RegDeleteTreeW(HKEY_CLASSES_ROOT, clsidKey.c_str());
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, asioKey.c_str());
    return S_OK;
}
