#pragma once
#include <windows.h>

// The first three values are also stored by v1.1.0 in the user's applied profile.
enum CoreMode { FollowSystem, PreferPerformance, PreferEfficiency, PerformanceOnly, EfficiencyOnly };

// Frequency and scheduling share one disposable copy of the user's active plan.
class SessionPlan {
    GUID original{};
    bool cloned = false, selected = false;
    DWORD prepare();
    DWORD change(bool scheduling, int value);
public:
    int mhz = 0, policy = FollowSystem;
    bool owned() const { return cloned; }
    DWORD recover();
    DWORD checkActive() const;
    DWORD release();
    DWORD frequency(int value) { return change(false, value); }
    DWORD scheduling(int value) {
        return value < FollowSystem || value > EfficiencyOnly ? ERROR_INVALID_PARAMETER : change(true, value);
    }
    bool supportsScheduling() const;
};
