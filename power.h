#pragma once
#include <windows.h>
#include <pdh.h>
#include "package_limit.h"

constexpr int MIN_WATTS = 10, MAX_WATTS = 50;

struct PowerSample {
    int mw = -1, target = 0, mhz = 0;
    DWORD error = 0;
    bool owned = false;
    bool hardware = false;
    bool burst = false;
    PackageLimit::Availability interfaceState = PackageLimit::Absent;
    int pl1mw = -1, pl2mw = -1;
};
class PackagePower {
    PDH_HQUERY query = nullptr;
    PDH_HCOUNTER counter = nullptr;
    GUID original{};
    DWORD ac[3]{}, dc[3]{};
    ULONGLONG lastReading = 0, lastChange = 0;
    int average = -1;
    bool selected = false;
    PackageLimit limits;
    void reportHardware();
    DWORD prepare();
    DWORD adjust(int mhz);
public:
    PowerSample data;
    void open();
    void poll();
    void set(int watts);
    void selectMode(int mode);
    DWORD release();
    void close();
};
