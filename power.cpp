#include "power.h"
#include <powrprof.h>
#include <pdhmsg.h>

static int bound(int n, int low, int high) { return n < low ? low : (n > high ? high : n); }

void PackagePower::open() {
    data.error = plan.recover();
    data.hybrid = cores.open(data.activity) && plan.supportsScheduling();
    openMeter();
    lastProbe=GetTickCount64();
    limits.open();
    data.hardware = limits.status == PackageLimit::Ready;
    reportHardware();
}
void PackagePower::openMeter() {
    if (query) PdhCloseQuery(query);
    query = nullptr; counter = nullptr;
    if (!PdhOpenQueryW(nullptr,0,&query) &&
        !PdhAddEnglishCounterW(query,L"\\Energy Meter(RAPL_Package0_PKG)\\Power",0,&counter))
        PdhCollectQueryData(query);
}
int PackagePower::wattsFor(bool burst) const {
    return limits.controls(burst) ? (burst ? limits.pl2mw : limits.pl1mw)/1000 : 0;
}
void PackagePower::reportPlan() {
    data.core = plan.policy;
    data.mhz = plan.mhz;
    if (!data.hardware) {
        data.owned = plan.mhz != 0;
        if (!data.owned) data.target = 0;
    }
}
void PackagePower::setCore(int mode) {
    data.coreError = data.hybrid ? plan.scheduling(mode) : ERROR_NOT_SUPPORTED;
    reportPlan();
}
DWORD PackagePower::releaseAll() {
    DWORD e = plan.release();
    HRESULT hr = limits.release();
    reportPlan(); reportHardware();
    if (!data.owned) data.target = 0;
    data.coreError = e;
    return data.error = e ? e : static_cast<DWORD>(hr);
}
void PackagePower::reportHardware() {
    data.interfaceState=limits.status;
    data.pl1mw=limits.pl1mw; data.pl2mw=limits.pl2mw;
    if(data.hardware)data.owned=limits.owned;
}
DWORD PackagePower::release() {
    DWORD e = data.hardware ? static_cast<DWORD>(limits.release()) : plan.frequency(0);
    if (!e) { data.target = 0; average = -1; }
    reportPlan(); reportHardware();
    return e;
}
void PackagePower::set(int watts) {
    if (!watts) { data.error = release(); return; }
    if (watts < MIN_WATTS || watts > MAX_WATTS || (!data.hardware && data.mw < 0)) { data.error = ERROR_INVALID_DATA; return; }
    if(data.hardware) {
        HRESULT hr=limits.apply(watts,data.burst);
        if(FAILED(hr) && hr!=E_INVALIDARG && hr!=HRESULT_FROM_WIN32(ERROR_CANCELLED)){HRESULT restored=limits.release(); if(FAILED(restored))hr=restored;}
        if(SUCCEEDED(hr))data.target=watts;
        else if(!limits.controls(data.burst))data.target=0;
        data.error=FAILED(hr)?static_cast<DWORD>(hr):0;
        reportHardware();
        return;
    }
    if (data.owned && !data.target) { data.error = release(); if (data.error) return; }
    DWORD e = plan.frequency(bound(900 + watts*55,900,4800));
    reportPlan();
    lastChange = GetTickCount64();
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
    reportPlan();
    if(data.hardware)data.target=wattsFor(data.burst);
    data.error=0;
}
void PackagePower::poll() {
    ULONGLONG now = GetTickCount64();
    if (lastReading && now-lastReading < 800) return;
    lastReading = now;
    cores.poll(data.activity);
    PDH_FMT_COUNTERVALUE v{};
    data.mw = -1;
    if (counter && PdhCollectQueryData(query) == ERROR_SUCCESS &&
        PdhGetFormattedCounterValue(counter,PDH_FMT_LONG|PDH_FMT_NOCAP100,nullptr,&v) == ERROR_SUCCESS &&
        (v.CStatus == PDH_CSTATUS_VALID_DATA || v.CStatus == PDH_CSTATUS_NEW_DATA) &&
        v.longValue >= 0 && v.longValue < 250000) data.mw = v.longValue;
    if (now-lastProbe >= 10000) {
        lastProbe = now;
        if (data.mw < 0) openMeter();
        if (!limits.owned && (limits.status==PackageLimit::Unavailable || limits.status==PackageLimit::Absent)) {
            limits.close(); limits.open();
        }
    }
    if (plan.owned()) {
        DWORD e = plan.checkActive();
        if (e == ERROR_CANCELLED) {
            DWORD cleanup = plan.release();
            data.coreError = data.error = cleanup ? cleanup : e;
            reportPlan();
        }
    }
    if (data.hardware) {
        HRESULT hr=limits.refresh();
        if (hr==HRESULT_FROM_WIN32(ERROR_CANCELLED)) data.error=static_cast<DWORD>(hr);
        reportHardware();
        if (limits.status==PackageLimit::Ready) data.target=wattsFor(data.burst);
        return;
    }
    reportHardware();
    if (!data.target) return;
    // Keep the last applied cap through meter gaps. Resume feedback on a fresh sample.
    if (data.mw < 0) { average = -1; return; }
    average = average < 0 ? data.mw : (average + 2*data.mw)/3;
    int errorMw = data.target*1000 - average;
    if (now-lastChange < 2000 || (errorMw >= -800 && errorMw <= 1200)) return;
    int delta = bound(errorMw/12,-700,500);
    int next = bound(((data.mhz + delta + 25)/50)*50,400,4800);
    if (next == data.mhz) return;
    DWORD e = plan.frequency(next);
    reportPlan();
    lastChange = now;
    if (e) {
        DWORD recovery = release();
        data.error = recovery ? recovery : e;
    }
}
void PackagePower::close() {
    cores.close();
    limits.close();
    if (query) PdhCloseQuery(query);
}
