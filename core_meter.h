#pragma once
#include <windows.h>
#include <pdh.h>

struct CoreActivity {
    static constexpr int capacity=64;
    static constexpr BYTE unknown=255;
    BYTE performance=0, total=0;
    BYTE busy[capacity]{};
    DWORD_PTR pMask=0,eMask=0;
};

class CoreMeter {
    PDH_HQUERY query=nullptr;
    struct Logical { PDH_HCOUNTER counter; BYTE physical; };
    Logical logical[CoreActivity::capacity]{};
    int count=0;
public:
    bool open(CoreActivity& sample);
    void poll(CoreActivity& sample);
    void close();
};
