#include "firmware.h"

static bool biosString(const wchar_t* field, const wchar_t* expected) {
    wchar_t value[96];
    DWORD size = sizeof(value);
    return RegGetValueW(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\BIOS", field,
                        RRF_RT_REG_SZ, nullptr, value, &size) == ERROR_SUCCESS &&
           lstrcmpiW(value, expected) == 0;
}

static HRESULT putByte(IWbemClassObject* obj, const wchar_t* field, BYTE value) {
    VARIANT v;
    VariantInit(&v);
    v.vt = VT_UI1;
    v.bVal = value;
    return obj->Put(field, 0, &v, 0);
}

HRESULT Firmware::input(IWbemClassObject* cls, const wchar_t* name,
                        const wchar_t* selector, IWbemClassObject** out) {
    IWbemClassObject* definition = nullptr;
    HRESULT hr = cls->GetMethod(name, 0, &definition, nullptr);
    if (SUCCEEDED(hr)) {
        hr = definition->SpawnInstance(0, out);
        definition->Release();
    }
    if (SUCCEEDED(hr)) hr = putByte(*out, selector, 1);
    return hr;
}

HRESULT Firmware::connect() {
    if (!biosString(L"SystemManufacturer", L"FEVM") ||
        !biosString(L"SystemProductName", L"FNPH1"))
        return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
    IWbemLocator* locator = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_WbemLocator, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_IWbemLocator, reinterpret_cast<void**>(&locator));
    if (FAILED(hr)) return hr;
    BSTR ns = SysAllocString(L"ROOT\\WMI");
    if (!ns) { locator->Release(); return E_OUTOFMEMORY; }
    hr = locator->ConnectServer(ns, nullptr, nullptr, nullptr, WBEM_FLAG_CONNECT_USE_MAX_WAIT,
                                nullptr, nullptr, &service);
    SysFreeString(ns);
    locator->Release();
    if (FAILED(hr)) return hr;
    hr = CoSetProxyBlanket(service, RPC_C_AUTHN_WINNT, RPC_C_AUTHZ_NONE, nullptr,
                           RPC_C_AUTHN_LEVEL_CALL, RPC_C_IMP_LEVEL_IMPERSONATE, nullptr, EOAC_NONE);
    if (FAILED(hr)) return hr;
    BSTR className = SysAllocString(L"PowerSwitchInterface");
    instance = SysAllocString(L"PowerSwitchInterface.InstanceName=\"ACPI\\\\PNP0C14\\\\IP3POWERSWITCH_0\"");
    IWbemClassObject* cls = nullptr;
    hr = className && instance ? service->GetObject(className, 0, nullptr, &cls, nullptr) : E_OUTOFMEMORY;
    SysFreeString(className);
    if (FAILED(hr)) return hr;
    hr = input(cls, L"GetFanControl", L"FanNumber", &readFan);
    if (SUCCEEDED(hr)) hr = input(cls, L"GetHwTemp", L"HwTempType", &readTemp);
    if (SUCCEEDED(hr)) hr = input(cls, L"SetFanControl", L"FanNumber", &writeFan);
    cls->Release();
    return hr;
}

void Firmware::close() {
    if (writeFan) writeFan->Release();
    if (readTemp) readTemp->Release();
    if (readFan) readFan->Release();
    if (service) service->Release();
    SysFreeString(instance);
    writeFan = readTemp = readFan = nullptr;
    service = nullptr;
    instance = nullptr;
}

HRESULT Firmware::method(const wchar_t* methodName, IWbemClassObject* args,
                         const wchar_t* field, DWORD* result) {
    BSTR name = SysAllocString(methodName);
    if (!name) return E_OUTOFMEMORY;
    IWbemClassObject* out = nullptr;
    HRESULT hr = service->ExecMethod(instance, name, 0, nullptr, args, &out, nullptr);
    SysFreeString(name);
    if (FAILED(hr)) return hr;
    if (!out) return E_UNEXPECTED;
    VARIANT v;
    VariantInit(&v);
    hr = out->Get(field, 0, &v, nullptr, nullptr);
    if (SUCCEEDED(hr)) {
        switch (v.vt) {
            case VT_UI1: *result = v.bVal; break;
            case VT_I4:  *result = static_cast<DWORD>(v.lVal); break;
            case VT_UI4: *result = v.ulVal; break;
            default: hr = DISP_E_TYPEMISMATCH;
        }
    }
    VariantClear(&v);
    out->Release();
    return hr;
}

HRESULT Firmware::sample(int& rpm, int& celsius) {
    rpm = celsius = -1;
    DWORD tach = 0, temps = 0;
    HRESULT hr = method(L"GetFanControl", readFan, L"FanDuty", &tach);
    if (FAILED(hr)) return hr;
    // One read packs both tach channels. FNPH1 has one fan, in the low word.
    if (tach == 0x7fffffff || LOWORD(tach) == 0xffff) return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
    rpm = LOWORD(tach);
    hr = method(L"GetHwTemp", readTemp, L"Temp", &temps);
    if (FAILED(hr)) return hr;
    int cpu = LOBYTE(LOWORD(temps));
    if (temps == 0x7fffffff || cpu < 1 || cpu > 125) return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
    celsius = cpu;
    return S_OK;
}

HRESULT Firmware::setDuty(int duty) {
    if (duty < MIN_DUTY || duty > AUTO_DUTY) return E_INVALIDARG;
    HRESULT hr = putByte(writeFan, L"FanDuty", static_cast<BYTE>(duty));
    DWORD status = 0xff;
    if (SUCCEEDED(hr)) hr = method(L"SetFanControl", writeFan, L"ResultStatus", &status);
    if (SUCCEEDED(hr) && status != 0) hr = HRESULT_FROM_WIN32(ERROR_GEN_FAILURE);
    return hr;
}
