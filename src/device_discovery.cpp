#include "device_discovery.h"

#include <functiondiscoverykeys_devpkey.h>
#include <propvarutil.h>
#include <algorithm>
#include <cwctype>

namespace kiwiears {

// {b3f8fa53-0004-438e-9003-51a46e139bfc}, 2 = PKEY_AudioEndpoint_Association / PnP Device Instance ID
static const PROPERTYKEY kPkeyDeviceInstanceIdAlt = {
    { 0xb3f8fa53, 0x0004, 0x438e, { 0x90, 0x03, 0x51, 0xa4, 0x6e, 0x13, 0x9b, 0xfc } }, 2
};

// {78c34fc8-104a-4aca-9ea4-524d52996e57}, 256 = DEVPKEY_Device_InstanceId
static const PROPERTYKEY kPkeyDevInstanceId = {
    { 0x78c34fc8, 0x104a, 0x4aca, { 0x9e, 0xa4, 0x52, 0x4d, 0x52, 0x99, 0x6e, 0x57 } }, 256
};

static std::wstring toUpper(std::wstring s) {
    std::transform(s.begin(), s.end(), s.begin(), [](wchar_t c) {
        return static_cast<wchar_t>(std::towupper(c));
    });
    return s;
}

static std::wstring getPropString(IPropertyStore* store, const PROPERTYKEY& key) {
    PROPVARIANT pv;
    PropVariantInit(&pv);
    std::wstring result;
    if (SUCCEEDED(store->GetValue(key, &pv))) {
        if (pv.vt == VT_LPWSTR && pv.pwszVal != nullptr) {
            result = pv.pwszVal;
        }
        PropVariantClear(&pv);
    }
    return result;
}

static bool findEndpoint(IMMDeviceEnumerator* enumerator, EDataFlow flow, DiscoveredEndpoint& out) {
    out.release();

    IMMDeviceCollection* collection = nullptr;
    HRESULT hr = enumerator->EnumAudioEndpoints(flow, DEVICE_STATE_ACTIVE, &collection);
    if (FAILED(hr) || !collection) {
        return false;
    }

    UINT count = 0;
    collection->GetCount(&count);

    DiscoveredEndpoint fallbackCandidate;

    for (UINT i = 0; i < count; ++i) {
        IMMDevice* dev = nullptr;
        if (FAILED(collection->Item(i, &dev)) || !dev) {
            continue;
        }

        IPropertyStore* store = nullptr;
        if (SUCCEEDED(dev->OpenPropertyStore(STGM_READ, &store)) && store) {
            std::wstring friendly  = getPropString(store, PKEY_Device_FriendlyName);
            std::wstring ifaceName = getPropString(store, PKEY_DeviceInterface_FriendlyName);
            std::wstring pnp1      = getPropString(store, kPkeyDeviceInstanceIdAlt);
            std::wstring pnp2      = getPropString(store, kPkeyDevInstanceId);
            store->Release();

            std::wstring pnp = !pnp1.empty() ? pnp1 : pnp2;
            std::wstring pnpUpper = toUpper(pnp);
            std::wstring ifaceUpper = toUpper(ifaceName);

            LPWSTR idStr = nullptr;
            std::wstring epId;
            if (SUCCEEDED(dev->GetId(&idStr)) && idStr) {
                epId = idStr;
                CoTaskMemFree(idStr);
            }

            bool vidPidMatch = (pnpUpper.find(L"VID_3302") != std::wstring::npos &&
                                pnpUpper.find(L"PID_20E3") != std::wstring::npos);

            if (vidPidMatch) {
                out.device = dev; // transfer ownership
                out.endpointId = epId;
                out.friendlyName = friendly;
                out.interfaceName = ifaceName;
                out.pnpId = pnp;
                out.matchedByVidPid = true;
                fallbackCandidate.release();
                collection->Release();
                return true;
            }

            if (!fallbackCandidate.device &&
                (ifaceUpper == L"AD1" || ifaceUpper.find(L"KIWI") != std::wstring::npos)) {
                fallbackCandidate.device = dev; // transfer ownership
                fallbackCandidate.endpointId = epId;
                fallbackCandidate.friendlyName = friendly;
                fallbackCandidate.interfaceName = ifaceName;
                fallbackCandidate.pnpId = pnp;
                fallbackCandidate.matchedByVidPid = false;
                continue;
            }
        }
        dev->Release();
    }

    collection->Release();

    if (fallbackCandidate.device) {
        out = fallbackCandidate;
        return true;
    }
    return false;
}

bool discoverAD1Devices(AD1Devices& outDevices) {
    outDevices.release();

    IMMDeviceEnumerator* enumerator = nullptr;
    HRESULT hr = CoCreateInstance(
        __uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
        __uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(&enumerator));
    if (FAILED(hr) || !enumerator) {
        return false;
    }

    bool gotRender = findEndpoint(enumerator, eRender, outDevices.render);
    findEndpoint(enumerator, eCapture, outDevices.capture);

    enumerator->Release();
    return gotRender;
}

} // namespace kiwiears
