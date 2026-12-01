#include "session_plan.h"
#include <powrprof.h>

namespace {
GUID temporary = {0x3591971c,0x2c01,0x4866,{0x85,0xe1,0x61,0xb5,0x9e,0x27,0x84,0x2f}};
constexpr GUID processor = {0x54533251,0x82be,0x4824,{0x96,0xc1,0x47,0xb6,0x0b,0x74,0x0d,0x00}};
constexpr GUID policies[] = {
    {0x93b8b6dc,0x0698,0x4d1c,{0x9e,0xe4,0x06,0x44,0xe9,0x00,0xc8,0x5d}},
    {0xbae08b81,0x2d5e,0x4688,{0xad,0x6a,0x13,0x24,0x33,0x56,0x65,0x4b}}
};
constexpr wchar_t recoveryKey[] = L"SOFTWARE\\FNPH1 Control\\Session";
GUID frequencySetting(int i) {
    GUID id = {0x75b0ae3f,0xbce0,0x45a7,{0x8c,0x89,0xc9,0x61,0x1c,0x25,0xe1,0x00}};
    id.Data4[7] = static_cast<BYTE>(i);
    return id;
}
DWORD activePlan(GUID& id) {
    GUID* current = nullptr;
    DWORD e = PowerGetActiveScheme(nullptr,&current);
    if (!e) { id = *current; LocalFree(current); }
    return e;
}
}
bool SessionPlan::supportsScheduling() const {
    DWORD size = 0;
    GetLogicalProcessorInformationEx(RelationProcessorCore,nullptr,&size);
    if (!size) return false;
    auto buf = static_cast<BYTE*>(HeapAlloc(GetProcessHeap(),0,size));
    if (!buf) return false;
    bool hybrid = false;
    if (GetLogicalProcessorInformationEx(RelationProcessorCore,
            reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buf),&size)) {
        int first = -1;
        for (DWORD pos = 0; pos < size;) {
            auto row = reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buf+pos);
            if (!row->Size || row->Size > size-pos) break;
            int type = row->Processor.EfficiencyClass;
            if (first < 0) first = type;
            if (type != first) { hybrid = true; break; }
            pos += row->Size;
        }
    }
    HeapFree(GetProcessHeap(),0,buf);
    GUID base{};
    if (!hybrid || activePlan(base)) return false;
    DWORD value;
    for (const GUID& id : policies)
        if (PowerReadACValueIndex(nullptr,&base,&processor,&id,&value) ||
            PowerReadDCValueIndex(nullptr,&base,&processor,&id,&value)) return false;
    return true;
}
DWORD SessionPlan::recover() {
    DWORD size = sizeof(original);
    if (!RegGetValueW(HKEY_LOCAL_MACHINE,recoveryKey,L"PreviousPlan",RRF_RT_REG_BINARY,
            nullptr,&original,&size) && size == sizeof(original) && !InlineIsEqualGUID(original,temporary)) {
        cloned = true;
        return release();
    }
    return 0;
}
DWORD SessionPlan::checkActive() const {
    GUID active{};
    DWORD e = activePlan(active);
    if (!e && !InlineIsEqualGUID(active,selected ? temporary : original)) e = ERROR_CANCELLED;
    return e;
}
DWORD SessionPlan::prepare() {
    if (cloned) return checkActive();
    DWORD e = activePlan(original);
    if (e) return e;
    if (InlineIsEqualGUID(original,temporary)) return ERROR_ALREADY_EXISTS;
    GUID* dest = &temporary;
    e = PowerDuplicateScheme(nullptr,&original,&dest);
    if (e) return e;
    cloned = true;
    HKEY key = nullptr;
    e = RegCreateKeyExW(HKEY_LOCAL_MACHINE,recoveryKey,0,nullptr,0,KEY_SET_VALUE,nullptr,&key,nullptr);
    if (!e) {
        e = RegSetValueExW(key,L"PreviousPlan",0,REG_BINARY,reinterpret_cast<const BYTE*>(&original),sizeof(original));
        RegCloseKey(key);
    }
    wchar_t name[] = L"FEVM FNPH1 · 会话电源方案";
    if (!e) e = PowerWriteFriendlyName(nullptr,&temporary,nullptr,nullptr,reinterpret_cast<UCHAR*>(name),sizeof(name));
    return e;
}
DWORD SessionPlan::release() {
    if (!cloned) return 0;
    GUID active{};
    DWORD e = activePlan(active);
    if (!e && InlineIsEqualGUID(active,temporary)) e = PowerSetActiveScheme(nullptr,&original);
    if (!e) {
        e = PowerDeleteScheme(nullptr,&temporary);
        if (e == ERROR_FILE_NOT_FOUND) e = 0;
    }
    if (!e) {
        RegDeleteKeyValueW(HKEY_LOCAL_MACHINE,recoveryKey,L"PreviousPlan");
        cloned = selected = false;
        mhz = policy = 0;
    }
    return e;
}
DWORD SessionPlan::change(bool scheduling, int value) {
    if (!value && !(scheduling ? mhz : policy)) return release();
    if (!value && !(scheduling ? policy : mhz)) return 0;
    DWORD e = prepare();
    int count = scheduling ? 2 : 3;
    for (int i=0; !e && i<count; ++i) {
        GUID id = scheduling ? policies[i] : frequencySetting(i);
        DWORD ac = 0, dc = 0;
        e = PowerReadACValueIndex(nullptr,&original,&processor,&id,&ac);
        if (!e) e = PowerReadDCValueIndex(nullptr,&original,&processor,&id,&dc);
        if (e) break;
        DWORD requested = static_cast<DWORD>(value);
        if (scheduling && value != FollowSystem) {
            // SCHEDPOLICY and SHORTSCHEDPOLICY use the same Windows indices.
            constexpr DWORD windowsPolicy[] = {0, 2, 4, 1, 3};
            ac = dc = windowsPolicy[value];
        }
        if (!scheduling && value) {
            if (!ac || ac > requested) ac = requested;
            if (!dc || dc > requested) dc = requested;
        }
        e = PowerWriteACValueIndex(nullptr,&temporary,&processor,&id,ac);
        if (!e) e = PowerWriteDCValueIndex(nullptr,&temporary,&processor,&id,dc);
    }
    if (!e) e = checkActive();
    if (!e) e = PowerSetActiveScheme(nullptr,&temporary);
    if (e) {
        // A partial update is discarded along with the clone. Never write the base plan.
        DWORD cleanup = release();
        return cleanup ? cleanup : e;
    }
    selected = true;
    (scheduling ? policy : mhz) = value;
    return 0;
}
