#include "package_limit.h"
#include "power.h"

namespace {
constexpr ULONG64 field = 0xffffu; // PL1 watts field and enable flag only.
constexpr ULONG64 enable = 0x8000u, locked = 1ull<<63;
constexpr ULONG64 unitsRegister = 0x606, packageLimits = 0x610;
bool exactFNPH1() {
    const wchar_t* key=L"HARDWARE\\DESCRIPTION\\System\\BIOS";
    wchar_t buf[80];
    DWORD n=sizeof(buf);
    if(RegGetValueW(HKEY_LOCAL_MACHINE,key,L"SystemManufacturer",RRF_RT_REG_SZ,nullptr,buf,&n) ||
       lstrcmpiW(buf,L"FEVM")) return false;
    n=sizeof(buf);
    return !RegGetValueW(HKEY_LOCAL_MACHINE,key,L"SystemProductName",RRF_RT_REG_SZ,nullptr,buf,&n) &&
           !lstrcmpiW(buf,L"FNPH1");
}
}
void PackageLimit::open(){
    if(!exactFNPH1()) return;
    wchar_t path[MAX_PATH];DWORD bytes=sizeof(path);
    if(RegGetValueW(HKEY_LOCAL_MACHINE,L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\PawnIO",
            L"InstallLocation",RRF_RT_REG_SZ,nullptr,path,&bytes))return;
    status=Unavailable;
    int len=lstrlenW(path);
    if(len<3 || len>MAX_PATH-18 || path[1]!=L':' || path[2]!=L'\\')return;
    if(path[len-1]!=L'\\')lstrcatW(path,L"\\");
    lstrcatW(path,L"PawnIOLib.dll");
    dll=LoadLibraryExW(path,nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32);
    if(!dll)return;
    auto openHandle=reinterpret_cast<HRESULT(WINAPI*)(PHANDLE)>(GetProcAddress(dll,"pawnio_open"));
    auto load=reinterpret_cast<HRESULT(WINAPI*)(HANDLE,const BYTE*,SIZE_T)>(GetProcAddress(dll,"pawnio_load"));
    execute=reinterpret_cast<Execute>(GetProcAddress(dll,"pawnio_execute"));
    closeHandle=reinterpret_cast<decltype(closeHandle)>(GetProcAddress(dll,"pawnio_close"));
    if(!openHandle||!load||!execute||!closeHandle)return;
    HRSRC res=FindResourceW(nullptr,MAKEINTRESOURCEW(128),RT_RCDATA);
    if(!res)return;
    auto blob=static_cast<const BYTE*>(LockResource(LoadResource(nullptr,res)));
    if(!blob||FAILED(openHandle(&handle)))return;
    if(FAILED(load(handle,blob,SizeofResource(nullptr,res))))return;
    ULONG64 u=0;SIZE_T got=0;
    if(FAILED(execute(handle,"ioctl_read_msr",&unitsRegister,1,&u,1,&got))||got!=1)return;
    unit=1u<<(u&15);
    refresh();
}
HRESULT PackageLimit::limits(ULONG64& value) {
    if(!unit)return E_HANDLE;
    SIZE_T got=0;HRESULT hr=execute(handle,"ioctl_read_msr",&packageLimits,1,&value,1,&got);
    return SUCCEEDED(hr)&&got!=1 ? E_UNEXPECTED : hr;
}
HRESULT PackageLimit::commit(ULONG64 value) {
    const ULONG64 in[]={packageLimits,value};SIZE_T got=0;
    return execute(handle,"ioctl_write_msr",in,2,nullptr,0,&got);
}
HRESULT PackageLimit::refresh() {
    ULONG64 v=0;HRESULT hr=limits(v);
    if(FAILED(hr)){status=Unavailable;pl1mw=pl2mw=-1;return hr;}
    pl1mw=(v&enable)?static_cast<int>((v&0x7fff)*1000/unit):-1;
    pl2mw=((v>>32)&enable)?static_cast<int>(((v>>32)&0x7fff)*1000/unit):-1;
    status=(v&locked)?Locked:Ready;
    ULONG64 oldMask=tracked;
    reconcile(v);
    if(oldMask!=tracked)return HRESULT_FROM_WIN32(ERROR_CANCELLED);
    return S_OK;
}
void PackageLimit::reconcile(ULONG64 v) {
    for(unsigned shift=0;shift<=32;shift+=32){
        ULONG64 part=field<<shift;
        if((tracked&part)&&((v^wanted)&part))tracked&=~part;
    }
    owned=tracked!=0;
}
bool PackageLimit::controls(bool burst) const {
    return (tracked & (field<<(burst?32:0)))!=0;
}
HRESULT PackageLimit::apply(int watts,bool burstLimit) {
    if(watts<MIN_WATTS||watts>MAX_WATTS)return E_INVALIDARG;
    ULONG64 v=0;HRESULT hr=limits(v);if(FAILED(hr))return hr;
    if(v&locked){status=Locked;return HRESULT_FROM_WIN32(ERROR_WRITE_PROTECT);}
    ULONG64 priorMask=tracked;reconcile(v);
    if(priorMask!=tracked)return HRESULT_FROM_WIN32(ERROR_CANCELLED);
    unsigned shift=burstLimit?32u:0u;ULONG64 part=field<<shift;
    ULONG64 encoded=static_cast<ULONG64>(watts)*unit;
    ULONG64 peer=(v>>(burstLimit?0:32))&field;
    if(encoded>0x7fff || ((peer&enable) && (burstLimit?encoded<(peer&0x7fff):encoded>(peer&0x7fff))))
        return E_INVALIDARG;
    ULONG64 priorWanted=wanted;
    if(!(tracked&part))before=(before&~part)|(v&part);
    wanted=(wanted&~part)|((encoded|enable)<<shift);
    tracked|=part;owned=true;
    hr=commit((v&~part)|(wanted&part));
    ULONG64 actual=0;HRESULT check=limits(actual);
    if(SUCCEEDED(check) && !((actual^wanted)&part) && SUCCEEDED(hr))return refresh();
    if(SUCCEEDED(check) && ((actual^wanted)&part)){
        wanted=priorWanted;tracked=priorMask;reconcile(actual);
    }
    return FAILED(hr)?hr:(FAILED(check)?check:HRESULT_FROM_WIN32(ERROR_WRITE_FAULT));
}
HRESULT PackageLimit::release() {
    if(!owned)return S_OK;
    ULONG64 v=0;HRESULT hr=limits(v);if(FAILED(hr))return hr;
    reconcile(v); // Leave any fields changed by another controller alone.
    if((v^before)&tracked){
        if(v&locked)return HRESULT_FROM_WIN32(ERROR_WRITE_PROTECT);
        hr=commit((v&~tracked)|(before&tracked));
        if(FAILED(hr))return hr;
        hr=limits(v);
        if(FAILED(hr)||((v^before)&tracked))return FAILED(hr)?hr:HRESULT_FROM_WIN32(ERROR_WRITE_FAULT);
    }
    tracked=0;owned=false;refresh();return S_OK;
}
void PackageLimit::close() {
    if(handle && closeHandle)closeHandle(handle);
    if(dll)FreeLibrary(dll);
    handle=nullptr; dll=nullptr; unit=0; execute=nullptr; closeHandle=nullptr; status=Absent;
}
