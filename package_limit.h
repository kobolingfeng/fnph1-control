#pragma once
#include <windows.h>
// Optional bounded Intel package-power operation through the official signed module.
class PackageLimit {
    HMODULE dll = nullptr;
    HANDLE handle = nullptr;
    using Execute = HRESULT (WINAPI*)(HANDLE,PCSTR,const ULONG64*,SIZE_T,ULONG64*,SIZE_T,PSIZE_T);
    Execute execute = nullptr;
    HRESULT (WINAPI* closeHandle)(HANDLE) = nullptr;
    unsigned unit = 0;
    ULONG64 before = 0, wanted = 0, tracked = 0;
    void reconcile(ULONG64 value);
    HRESULT limits(ULONG64& value);
    HRESULT commit(ULONG64 value);
public:
    enum Availability { Absent, Ready, Locked, Unavailable };
    Availability status = Absent;
    int pl1mw = -1, pl2mw = -1;
    bool owned = false;
    void open();
    HRESULT refresh();
    HRESULT apply(int watts,bool burst=false);
    bool controls(bool burst) const;
    HRESULT release();
    void close();
};
