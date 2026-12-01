#include <initializer_list>
#include "preferences.h"
#include "session_plan.h"
#include <taskschd.h>
#include <sddl.h>
#include <aclapi.h>
#include <shlobj.h>
#include <shlwapi.h>

namespace preferences {
constexpr wchar_t key[]=L"Software\\FEVM\\FNPH1 Console";
Profile loadProfile(){
    Profile value{};
    DWORD n=sizeof(value);
    if(RegGetValueW(HKEY_CURRENT_USER,key,L"AppliedProfileV1",RRF_RT_REG_BINARY,nullptr,&value,&n) ||
       n!=sizeof(value))return {};
    if(value.fan && (value.fan<30 || value.fan>100))value.fan=0;
    for(int* watts : {&value.software,&value.pl1,&value.pl2})
        if(*watts<10 || *watts>50)*watts=0;
    if(value.software || (value.pl1 && value.pl2 && value.pl1>value.pl2))value.pl1=value.pl2=0;
    if(value.core<FollowSystem || value.core>EfficiencyOnly)value.core=FollowSystem;
    return value;
}
LONG saveProfile(const Profile& value){
    return RegSetKeyValueW(HKEY_CURRENT_USER,key,L"AppliedProfileV1",REG_BINARY,&value,sizeof(value));
}
bool animations(){
    DWORD v=1,n=sizeof(v);
    return RegGetValueW(HKEY_CURRENT_USER,key,L"Animations",RRF_RT_REG_DWORD,nullptr,&v,&n)!=ERROR_SUCCESS || v!=0;
}
LONG saveAnimations(bool enabled){
    DWORD v=enabled?1:0;
    return RegSetKeyValueW(HKEY_CURRENT_USER,key,L"Animations",REG_DWORD,&v,sizeof(v));
}
namespace {
template<class T> struct Com {
    T* p=nullptr;
    ~Com(){if(p)p->Release();}
    T* operator->()const{return p;}
};
struct String {
    BSTR p;
    explicit String(const wchar_t* s):p(SysAllocString(s)){}
    ~String(){SysFreeString(p);}
};
struct Local {
    void* p=nullptr;
    ~Local(){if(p)LocalFree(p);}
};
static HRESULT lastError(){return HRESULT_FROM_WIN32(GetLastError());}
static HRESULT makeDesktopLink(const wchar_t* desktop){
    static wchar_t exe[32768],destination[32768],temp[32768];
    constexpr wchar_t name[]=L"\\FNPH1 设备控制台.lnk";
    if(lstrlenW(desktop)+50>=static_cast<int>(ARRAYSIZE(temp)))return HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE);
    lstrcpyW(destination,desktop);lstrcatW(destination,name);
    // A user-created link with the same name takes precedence.
    if(GetFileAttributesW(destination)!=INVALID_FILE_ATTRIBUTES)return S_FALSE;
    DWORD len=GetModuleFileNameW(nullptr,exe,ARRAYSIZE(exe));
    if(!len || len>=ARRAYSIZE(exe))return lastError();
    Com<IShellLinkW> link;
    HRESULT hr=CoCreateInstance(CLSID_ShellLink,nullptr,CLSCTX_INPROC_SERVER,IID_IShellLinkW,reinterpret_cast<void**>(&link.p));
    if(SUCCEEDED(hr))hr=link->SetPath(exe);
    if(SUCCEEDED(hr))hr=link->SetIconLocation(exe,0);
    if(SUCCEEDED(hr))hr=link->SetDescription(L"FNPH1 风扇、功耗及核心调度控制台");
    Com<IPersistStream> persist;
    if(SUCCEEDED(hr))hr=link->QueryInterface(IID_IPersistStream,reinterpret_cast<void**>(&persist.p));
    GUID id{};wchar_t guid[40];
    if(SUCCEEDED(hr))hr=CoCreateGuid(&id);
    if(FAILED(hr))return hr;
    StringFromGUID2(id,guid,ARRAYSIZE(guid));
    lstrcpyW(temp,desktop);lstrcatW(temp,L"\\");lstrcatW(temp,guid);lstrcatW(temp,L".tmp");
    {
        Com<IStream> stream;
        hr=SHCreateStreamOnFileEx(temp,STGM_WRITE|STGM_SHARE_EXCLUSIVE|STGM_FAILIFTHERE,FILE_ATTRIBUTE_NORMAL,TRUE,nullptr,&stream.p);
        if(FAILED(hr))return hr;
        hr=persist->Save(stream.p,TRUE);
        if(SUCCEEDED(hr))hr=stream->Commit(STGC_DEFAULT);
    }
    if(SUCCEEDED(hr) && !MoveFileExW(temp,destination,MOVEFILE_WRITE_THROUGH))hr=lastError();
    if(FAILED(hr))DeleteFileW(temp);
    return hr;
}
static DWORD WINAPI createDesktopShortcut(void*){
    HRESULT init=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    if(FAILED(init))return 0;
    PWSTR desktop=nullptr;
    if(SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Desktop,0,nullptr,&desktop))){
        if(SUCCEEDED(makeDesktopLink(desktop))){
            DWORD done=1;
            RegSetKeyValueW(HKEY_CURRENT_USER,key,L"DesktopShortcutCreated",REG_DWORD,&done,sizeof(done));
        }
        CoTaskMemFree(desktop);
    }
    CoUninitialize();
    return 0;
}
static HRESULT accountSid(HANDLE process,Local& sid){
    HANDLE token=nullptr;
    if(!OpenProcessToken(process,TOKEN_QUERY,&token))return lastError();
    alignas(TOKEN_USER) BYTE buf[sizeof(TOKEN_USER)+SECURITY_MAX_SID_SIZE];DWORD n=0;
    BOOL ok=GetTokenInformation(token,TokenUser,buf,sizeof(buf),&n);
    if(ok){LPWSTR str=nullptr;ok=ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(buf)->User.Sid,&str);sid.p=str;}
    HRESULT hr=ok?S_OK:lastError();CloseHandle(token);return hr;
}
constexpr wchar_t ownerTag[]=L"FEVM.FNPH1.Console.Login.v1";
static HRESULT inspect(ITaskFolder* folder,BSTR name,bool& exists,bool& enabled){
    Com<IRegisteredTask> task;
    HRESULT hr=folder->GetTask(name,&task.p);
    if(hr==HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND)||hr==HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND)){
        exists=enabled=false;return S_OK;
    }
    if(FAILED(hr))return hr;
    Com<ITaskDefinition> def;Com<IRegistrationInfo> info;
    hr=task->get_Definition(&def.p);
    if(SUCCEEDED(hr))hr=def->get_RegistrationInfo(&info.p);
    BSTR source=nullptr;
    if(SUCCEEDED(hr))hr=info->get_Source(&source);
    if(SUCCEEDED(hr)&&(!source||lstrcmpW(source,ownerTag)))hr=HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS);
    SysFreeString(source);if(FAILED(hr))return hr;
    VARIANT_BOOL on=VARIANT_FALSE;hr=task->get_Enabled(&on);
    if(SUCCEEDED(hr)){exists=true;enabled=on!=VARIANT_FALSE;}
    return hr;
}
static HRESULT paths(const wchar_t* name,wchar_t (&dir)[MAX_PATH],wchar_t (&exe)[MAX_PATH]){
    PWSTR base=nullptr;HRESULT hr=SHGetKnownFolderPath(FOLDERID_ProgramFilesX64,KF_FLAG_DEFAULT,nullptr,&base);
    if(FAILED(hr))return hr;
    if(lstrlenW(base)+lstrlenW(name)+32>=MAX_PATH)hr=HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE);
    else{
        lstrcpyW(dir,base);lstrcatW(dir,L"\\");lstrcatW(dir,name);
        lstrcpyW(exe,dir);lstrcatW(exe,L"\\FNPH1-Fan.exe");
    }
    CoTaskMemFree(base);return hr;
}
// Verify the protected directory on reuse as well as creation. Only administrators
// and SYSTEM may change the program that will run at interactive logon.
static HRESULT privateDirectory(const wchar_t* dir,PSECURITY_DESCRIPTOR required){
    DWORD attr=GetFileAttributesW(dir);
    if(attr==INVALID_FILE_ATTRIBUTES||!(attr&FILE_ATTRIBUTE_DIRECTORY)||(attr&FILE_ATTRIBUTE_REPARSE_POINT))return E_ACCESSDENIED;
    Local actual;PSID owner=nullptr,expectedOwner=nullptr;PACL acl=nullptr,expectedAcl=nullptr;
    DWORD e=GetNamedSecurityInfoW(const_cast<wchar_t*>(dir),SE_FILE_OBJECT,OWNER_SECURITY_INFORMATION|DACL_SECURITY_INFORMATION,
        &owner,nullptr,&acl,nullptr,&actual.p);
    if(e)return HRESULT_FROM_WIN32(e);
    BOOL d=FALSE,present=FALSE;
    if(!GetSecurityDescriptorOwner(required,&expectedOwner,&d)||!EqualSid(owner,expectedOwner)||
       !GetSecurityDescriptorDacl(required,&present,&expectedAcl,&d)||!acl||!expectedAcl||
       acl->AceCount!=expectedAcl->AceCount)return E_ACCESSDENIED;
    for(DWORD i=0;i<acl->AceCount;++i){
        void *a=nullptr,*b=nullptr;
        if(!GetAce(acl,i,&a)||!GetAce(expectedAcl,i,&b))return E_ACCESSDENIED;
        auto left=static_cast<ACCESS_ALLOWED_ACE*>(a),right=static_cast<ACCESS_ALLOWED_ACE*>(b);
        if(left->Header.AceType!=ACCESS_ALLOWED_ACE_TYPE||left->Header.AceFlags!=right->Header.AceFlags||
           !EqualSid(&left->SidStart,&right->SidStart))return E_ACCESSDENIED;
        GENERIC_MAPPING mapping={FILE_GENERIC_READ,FILE_GENERIC_WRITE,FILE_GENERIC_EXECUTE,FILE_ALL_ACCESS};
        DWORD mask=right->Mask;MapGenericMask(&mask,&mapping);
        DWORD fileMask=left->Mask;MapGenericMask(&fileMask,&mapping);
        if(mask!=fileMask)return E_ACCESSDENIED;
    }
    return S_OK;
}
static HRESULT stage(const wchar_t* dir,const wchar_t* installed,const Local& sd){
    SECURITY_ATTRIBUTES sa={sizeof(sa),sd.p,FALSE};
    if(!CreateDirectoryW(dir,&sa)&&GetLastError()!=ERROR_ALREADY_EXISTS)return lastError();
    HRESULT verified=privateDirectory(dir,sd.p);if(FAILED(verified))return verified;
    static wchar_t module[32768];DWORD len=GetModuleFileNameW(nullptr,module,ARRAYSIZE(module));
    if(!len||len>=ARRAYSIZE(module))return HRESULT_FROM_WIN32(ERROR_BAD_PATHNAME);
    if(!lstrcmpiW(module,installed))return S_OK;
    wchar_t tmp[MAX_PATH];wsprintfW(tmp,L"%s\\stage-%08X-%08X.tmp",dir,GetCurrentProcessId(),GetTickCount());
    HANDLE src=CreateFileW(module,GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_FLAG_SEQUENTIAL_SCAN,nullptr);
    if(src==INVALID_HANDLE_VALUE)return lastError();
    HANDLE dst=CreateFileW(tmp,GENERIC_WRITE,0,&sa,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    HRESULT hr=dst==INVALID_HANDLE_VALUE?lastError():S_OK;
    if(SUCCEEDED(hr)){
        static BYTE data[16384];DWORD got=0,written=0;
        for(;;){
            if(!ReadFile(src,data,sizeof(data),&got,nullptr)){hr=lastError();break;}
            if(!got)break;
            if(!WriteFile(dst,data,got,&written,nullptr)){hr=lastError();break;}
            if(written!=got){hr=HRESULT_FROM_WIN32(ERROR_WRITE_FAULT);break;}
        }
        CloseHandle(dst);
        if(SUCCEEDED(hr)&&!MoveFileExW(tmp,installed,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))hr=lastError();
        if(FAILED(hr))DeleteFileW(tmp);
    }
    CloseHandle(src);return hr;
}
static BSTR definition(const wchar_t* sid,const wchar_t* exe,const wchar_t* dir){
    const wchar_t* parts[]={
        L"<Task version=\"1.2\" xmlns=\"http://schemas.microsoft.com/windows/2004/02/mit/task\"><RegistrationInfo><Source>",
        ownerTag,L"</Source><Description>打开 FNPH1 设备控制台</Description></RegistrationInfo><Triggers><LogonTrigger><UserId>",
        sid,L"</UserId></LogonTrigger></Triggers><Principals><Principal id=\"User\"><UserId>",
        sid,L"</UserId><LogonType>InteractiveToken</LogonType><RunLevel>HighestAvailable</RunLevel></Principal></Principals>"
        L"<Settings><MultipleInstancesPolicy>IgnoreNew</MultipleInstancesPolicy><DisallowStartIfOnBatteries>false</DisallowStartIfOnBatteries>"
        L"<StopIfGoingOnBatteries>false</StopIfGoingOnBatteries><ExecutionTimeLimit>PT0S</ExecutionTimeLimit></Settings>"
        L"<Actions Context=\"User\"><Exec><Command>",exe,L"</Command><Arguments>--login</Arguments><WorkingDirectory>",dir,
        L"</WorkingDirectory></Exec></Actions></Task>"
    };
    UINT length=0;
    for(auto p:parts)for(auto s=p;*s;++s)length+=(p==exe||p==dir)&&*s==L'&'?5:1;
    BSTR xml=SysAllocStringLen(nullptr,length);if(!xml)return nullptr;
    wchar_t* out=xml;
    for(auto p:parts)for(auto s=p;*s;++s){
        if((p==exe||p==dir)&&*s==L'&'){lstrcpyW(out,L"&amp;");out+=5;}else *out++=*s;
    }
    *out=0;return xml;
}
static HRESULT configure(int action,bool& enabled){
    Local textSid;HRESULT hr=accountSid(GetCurrentProcess(),textSid);if(FAILED(hr))return hr;
    auto sid=static_cast<const wchar_t*>(textSid.p);
    // A credential prompt can start this GUI as a different account from Explorer.
    // A task registered for that account would never launch in this user's session.
    if(HWND shell=GetShellWindow()){
        DWORD pid=0;GetWindowThreadProcessId(shell,&pid);
        HANDLE process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
        if(!process)return lastError();
        Local shellSid;hr=accountSid(process,shellSid);CloseHandle(process);
        if(FAILED(hr))return hr;
        if(lstrcmpW(sid,static_cast<const wchar_t*>(shellSid.p)))return HRESULT_FROM_WIN32(ERROR_BAD_USERNAME);
    }
    wchar_t label[224];lstrcpyW(label,L"FNPH1.Console.");lstrcatW(label,sid);
    String name(label),root(L"\\"),user(sid);
    if(!name.p||!root.p||!user.p)return E_OUTOFMEMORY;
    Com<ITaskService> service;Com<ITaskFolder> folder;VARIANT empty={};
    hr=CoCreateInstance(CLSID_TaskScheduler,nullptr,CLSCTX_INPROC_SERVER,IID_ITaskService,reinterpret_cast<void**>(&service.p));
    if(SUCCEEDED(hr))hr=service->Connect(empty,empty,empty,empty);
    if(SUCCEEDED(hr))hr=service->GetFolder(root.p,&folder.p);
    if(FAILED(hr))return hr;
    bool exists=false;hr=inspect(folder.p,name.p,exists,enabled);
    if(FAILED(hr)||action<0)return hr;
    if(action==0&&!exists)return S_OK;
    wchar_t dir[MAX_PATH],exe[MAX_PATH];
    hr=paths(label,dir,exe);if(FAILED(hr))return hr;
    Local sd;
    if(!ConvertStringSecurityDescriptorToSecurityDescriptorW(
        L"O:BAG:BAD:P(A;OICI;FA;;;BA)(A;OICI;FA;;;SY)(A;OICI;GRGX;;;BU)",SDDL_REVISION_1,&sd.p,nullptr))return lastError();
    if(action==0){
        hr=folder->DeleteTask(name.p,0);
        if(SUCCEEDED(hr)){
            enabled=false;
            if(SUCCEEDED(privateDirectory(dir,sd.p))){
                DeleteFileW(exe);RemoveDirectoryW(dir);
            }
        }
        return hr;
    }
    hr=stage(dir,exe,sd);if(FAILED(hr))return hr;
    BSTR xml=definition(sid,exe,dir);if(!xml)return E_OUTOFMEMORY;
    String acl(L"D:P(A;;GA;;;BA)(A;;GA;;;SY)");
    VARIANT who={},security={};who.vt=VT_BSTR;who.bstrVal=user.p;security.vt=VT_BSTR;security.bstrVal=acl.p;
    Com<IRegisteredTask> result;
    hr=acl.p?folder->RegisterTask(name.p,xml,TASK_CREATE_OR_UPDATE|TASK_DONT_ADD_PRINCIPAL_ACE,
        who,empty,TASK_LOGON_INTERACTIVE_TOKEN,security,&result.p):E_OUTOFMEMORY;
    SysFreeString(xml);
    if(SUCCEEDED(hr))hr=inspect(folder.p,name.p,exists,enabled);
    else if(!exists){DeleteFileW(exe);RemoveDirectoryW(dir);}
    return hr;
}
}
HRESULT startup(int action,bool& enabled){
    HRESULT init=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    if(FAILED(init)&&init!=RPC_E_CHANGED_MODE)return init;
    HRESULT hr=configure(action,enabled);if(SUCCEEDED(init))CoUninitialize();return hr;
}
void firstRunShortcut(){
    DWORD done=0,n=sizeof(done);
    if(!RegGetValueW(HKEY_CURRENT_USER,key,L"DesktopShortcutCreated",RRF_RT_REG_DWORD,nullptr,&done,&n) && done)return;
    HANDLE thread=CreateThread(nullptr,0,createDesktopShortcut,nullptr,0,nullptr);
    if(thread)CloseHandle(thread);
}
}
