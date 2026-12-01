#pragma once
#include <windows.h>
#include <pdh.h>
#include "package_limit.h"
#include "session_plan.h"
#include "core_meter.h"

constexpr int MIN_WATTS = 10, MAX_WATTS = 50;

struct PowerSample {
    int mw = -1, target = 0, mhz = 0;
    DWORD error = 0;
    bool owned = false;
    bool hardware = false;
    bool burst = false;
    PackageLimit::Availability interfaceState = PackageLimit::Absent;
    int pl1mw = -1, pl2mw = -1;
    bool hybrid = false;
    int core = 0;
    DWORD coreError = 0;
    CoreActivity activity;
};
class PackagePower {
    PDH_HQUERY query = nullptr;
    PDH_HCOUNTER counter = nullptr;
    SessionPlan plan;
    CoreMeter cores;
    ULONGLONG lastReading = 0, lastChange = 0, lastProbe = 0;
    int average = -1;
    PackageLimit limits;
    void reportHardware();
    void reportPlan();
    void openMeter();
public:
    PowerSample data;
    void open();
    void setCore(int mode);
    DWORD releaseAll();
    bool ownsAnything() const { return limits.owned || plan.owned(); }
    int wattsFor(bool burst) const;
    void poll();
    void set(int watts);
    void selectMode(int mode);
    DWORD release();
    void close();
};
