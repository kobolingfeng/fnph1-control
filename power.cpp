#include "power.h"
#include <powrprof.h>
#include <pdhmsg.h>

static GUID sessionPlan = {0x3591971c,0x2c01,0x4866,{0x85,0xe1,0x61,0xb5,0x9e,0x27,0x84,0x2f}};
static const GUID processor = {0x54533251,0x82be,0x4824,{0x96,0xc1,0x47,0xb6,0x0b,0x74,0x0d,0x00}};
static const wchar_t recoveryKey[] = L"SOFTWARE\\FNPH1 Control\\Session";
static GUID frequencySetting(int type) {
    GUID id = {0x75b0ae3f,0xbce0,0x45a7,{0x8c,0x89,0xc9,0x61,0x1c,0x25,0xe1,0x00}};
    id.Data4[7] = static_cast<BYTE>(type);
    return id;
}
static DWORD activePlan(GUID& id) {
    GUID* current = nullptr;
    DWORD e = PowerGetActiveScheme(nullptr,&current);
    if (!e) { id = *current; LocalFree(current); }
    return e;
}
static int bound(int n, int low, int high) { return n < low ? low : (n > high ? high : n); }

void PackagePower::open() {
    DWORD size = sizeof(original);
    if (RegGetValueW(HKEY_LOCAL_MACHINE,recoveryKey,L"PreviousPlan",RRF_RT_REG_BINARY,
            nullptr,&original,&size) == ERROR_SUCCESS && size == sizeof(original) && !InlineIsEqualGUID(original,sessionPlan)) {
        data.owned = true;
        data.error = release();
    }
    if (PdhOpenQueryW(nullptr,0,&query) == ERROR_SUCCESS &&
        PdhAddEnglishCounterW(query,L"\\Energy Meter(RAPL_Package0_PKG)\\Power",0,&counter) == ERROR_SUCCESS)
        PdhCollectQueryData(query);
    limits.open();
    data.hardware = !data.owned && limits.status == PackageLimit::Ready;
    reportHardware();
}
void PackagePower::reportHardware() {
    data.interfaceState=limits.status;
    data.pl1mw=limits.pl1mw; data.pl2mw=limits.pl2mw;
    if(data.hardware)data.owned=limits.owned;
}
DWORD PackagePower::prepare() {
    DWORD e = activePlan(original);
    if (e) return e;
    if (InlineIsEqualGUID(original,sessionPlan)) return ERROR_ALREADY_EXISTS;
    for (int i=0;i<3;++i) {
        GUID setting = frequencySetting(i);
        e = PowerReadACValueIndex(nullptr,&original,&processor,&setting,&ac[i]);
        if (!e) e = PowerReadDCValueIndex(nullptr,&original,&processor,&setting,&dc[i]);
        if (e) return e;
    }
    // Give the temporary plan a private identity. Never overwrite an existing plan.
    GUID* dest = &sessionPlan;
    e = PowerDuplicateScheme(nullptr,&original,&dest);
    if (e) return e;
    HKEY key = nullptr;
    e = RegCreateKeyExW(HKEY_LOCAL_MACHINE,recoveryKey,0,nullptr,0,KEY_SET_VALUE,nullptr,&key,nullptr);
    if (!e) {
        e = RegSetValueExW(key,L"PreviousPlan",0,REG_BINARY,reinterpret_cast<const BYTE*>(&original),sizeof(original));
        RegCloseKey(key);
    }
    if (e) { PowerDeleteScheme(nullptr,&sessionPlan); return e; }
    data.owned = true;
    wchar_t name[] = L"FEVM FNPH1 · 临时功耗目标";
    return PowerWriteFriendlyName(nullptr,&sessionPlan,nullptr,nullptr,reinterpret_cast<UCHAR*>(name),sizeof(name));
}
DWORD PackagePower::adjust(int mhz) {
    GUID current{};
    DWORD e = activePlan(current);
    if (e) return e;
    if (!InlineIsEqualGUID(current,selected ? sessionPlan : original)) return ERROR_CANCELLED;
    for (int i=0;i<3;++i) {
        GUID id = frequencySetting(i);
        DWORD cap = static_cast<DWORD>(mhz);
        DWORD a = ac[i] && ac[i] < cap ? ac[i] : cap;
        DWORD d = dc[i] && dc[i] < cap ? dc[i] : cap;
        e = PowerWriteACValueIndex(nullptr,&sessionPlan,&processor,&id,a);
        if (!e) e = PowerWriteDCValueIndex(nullptr,&sessionPlan,&processor,&id,d);
        if (e) return e;
    }
    e = activePlan(current);
    if (!e && !InlineIsEqualGUID(current,selected ? sessionPlan : original)) e = ERROR_CANCELLED;
    if (!e) e = PowerSetActiveScheme(nullptr,&sessionPlan);
    if (!e) {
        selected = true;
        data.mhz = mhz;
        lastChange = GetTickCount64();
    }
    return e;
}
DWORD PackagePower::release() {
    data.target = 0;
    if (data.hardware) {
        HRESULT hr=limits.release();
        reportHardware();
        return FAILED(hr)?static_cast<DWORD>(hr):0;
    }
    if (!data.owned) return 0;
    GUID now{};
    DWORD e = activePlan(now);
    if (!e && InlineIsEqualGUID(now,sessionPlan)) e = PowerSetActiveScheme(nullptr,&original);
    if (!e) {
        e = PowerDeleteScheme(nullptr,&sessionPlan);
        if (e == ERROR_FILE_NOT_FOUND) e = 0;
    }
    if (!e) {
        RegDeleteKeyValueW(HKEY_LOCAL_MACHINE,recoveryKey,L"PreviousPlan");
        data.owned = selected = false;
        data.mhz = 0;
        average = -1;
    }
    return e;
}
void PackagePower::set(int watts) {
    if (!watts) { data.error = release(); return; }
    if (watts < MIN_WATTS || watts > MAX_WATTS || data.mw < 0) { data.error = ERROR_INVALID_DATA; return; }
    if(data.hardware) {
        HRESULT hr=limits.apply(watts,data.burst);
        if(FAILED(hr) && hr!=E_INVALIDARG){HRESULT restored=limits.release(); if(FAILED(restored))hr=restored;}
        if(SUCCEEDED(hr))data.target=watts;
        else if(!limits.controls(data.burst))data.target=0;
        data.error=FAILED(hr)?static_cast<DWORD>(hr):0;
        reportHardware();
        return;
    }
    if (data.owned && !data.target) { data.error = release(); if (data.error) return; }
    DWORD e = data.owned ? 0 : prepare();
    if (!e) e = adjust(bound(900 + watts*55,900,4800));
    if (!e) { data.target = watts; average = data.mw; }
    else { DWORD recovery = release(); if (recovery) e = recovery; }
    data.error = e;
}
void PackagePower::selectMode(int mode) {
    if(mode<0||mode>2)return;
    if(mode && (FAILED(limits.refresh()) || limits.status!=PackageLimit::Ready)) {
        data.error=ERROR_NOT_SUPPORTED;reportHardware();return;
    }
    if(data.hardware!=(mode!=0)){
        data.error=release();
        if(data.error)return;
    }
    data.hardware=mode!=0; data.burst=mode==2;
    reportHardware();
    if(data.hardware)data.target=limits.controls(data.burst)?(data.burst?limits.pl2mw:limits.pl1mw)/1000:0;
    data.error=0;
}
void PackagePower::poll() {
    ULONGLONG now = GetTickCount64();
    if (lastReading && now-lastReading < 800) return;
    lastReading = now;
    PDH_FMT_COUNTERVALUE v{};
    data.mw = -1;
    if (counter && PdhCollectQueryData(query) == ERROR_SUCCESS &&
        PdhGetFormattedCounterValue(counter,PDH_FMT_LONG|PDH_FMT_NOCAP100,nullptr,&v) == ERROR_SUCCESS &&
        (v.CStatus == PDH_CSTATUS_VALID_DATA || v.CStatus == PDH_CSTATUS_NEW_DATA) &&
        v.longValue > 0 && v.longValue < 250000) data.mw = v.longValue;
    if (data.hardware) {
        HRESULT hr=limits.refresh();
        if(FAILED(hr) || (data.mw<0 && limits.owned)) {
            HRESULT restored=limits.release();
            data.error=FAILED(restored)?static_cast<DWORD>(restored):(FAILED(hr)?static_cast<DWORD>(hr):ERROR_NO_DATA);
            data.target=0;
        }
        reportHardware();
        return;
    }
    if (!data.target) return;
    GUID actual{};
    DWORD e = activePlan(actual);
    if (!e && !InlineIsEqualGUID(actual,sessionPlan)) e = ERROR_CANCELLED;
    if (!e && data.mw < 0) e = ERROR_NO_DATA;
    if (!e) {
        average = average < 0 ? data.mw : (average + 2*data.mw)/3;
        int errorMw = data.target*1000 - average;
        if (now-lastChange < 2000 || (errorMw >= -800 && errorMw <= 1200)) return;
        int delta = bound(errorMw/12,-700,500);
        int next = bound(((data.mhz + delta + 25)/50)*50,400,4800);
        if (next != data.mhz) e = adjust(next);
    }
    if (e) {
        DWORD recovery = release();
        data.error = recovery ? recovery : e;
    }
}
void PackagePower::close() {
    limits.close();
    if (query) PdhCloseQuery(query);
}
