#pragma once
#include <windows.h>

// Frequency and scheduling share one disposable copy of the user's active plan.
class SessionPlan {
    GUID original{};
    bool cloned = false, selected = false;
    DWORD prepare();
    DWORD change(bool scheduling, int value);
public:
    int mhz = 0, policy = 0; // policy: 0 inherits the base plan, 1 prefers P, 2 prefers E.
    bool owned() const { return cloned; }
    DWORD recover();
    DWORD checkActive() const;
    DWORD release();
    DWORD frequency(int value) { return change(false, value); }
    DWORD scheduling(int value) { return change(true, value); }
    bool supportsScheduling() const;
};
