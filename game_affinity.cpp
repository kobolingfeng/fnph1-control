#include "game_affinity.h"
#include <tlhelp32.h>

bool gameIdentity(HANDLE process,GameId& id){
    FILETIME end,kernel,user;
    id.pid=GetProcessId(process);
    return id.pid && GetProcessTimes(process,&id.born,&end,&kernel,&user);
}
bool sameGame(const GameId& a,const GameId& b){
    return a.pid==b.pid && CompareFileTime(&a.born,&b.born)==0;
}
namespace {
bool running(HANDLE h){return WaitForSingleObject(h,0)==WAIT_TIMEOUT;}
HANDLE queryProcess(DWORD pid){
    return OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION|SYNCHRONIZE,FALSE,pid);
}
wchar_t* imagePath(HANDLE h){
    for(DWORD capacity=512;capacity<=32768;capacity*=2){
        auto path=static_cast<wchar_t*>(HeapAlloc(GetProcessHeap(),0,capacity*sizeof(wchar_t)));
        if(!path){SetLastError(ERROR_OUTOFMEMORY);return nullptr;}
        DWORD chars=capacity;
        if(QueryFullProcessImageNameW(h,0,path,&chars))return path;
        DWORD err=GetLastError();HeapFree(GetProcessHeap(),0,path);
        if(err!=ERROR_INSUFFICIENT_BUFFER){SetLastError(err);return nullptr;}
    }
    SetLastError(ERROR_FILENAME_EXCED_RANGE);return nullptr;
}
bool readUser(HANDLE process,void* buf,DWORD size){
    HANDLE token=nullptr;
    if(!OpenProcessToken(process,TOKEN_QUERY,&token))return false;
    DWORD used=0;BOOL ok=GetTokenInformation(token,TokenUser,buf,size,&used);
    CloseHandle(token);return ok!=FALSE;
}
}
void GameControl::open(){
    state.loadError=rules.load();
    if(state.loadError)rules.close();
    selfPath=imagePath(GetCurrentProcess());
    ProcessIdToSessionId(GetCurrentProcessId(),&session);
    readUser(GetCurrentProcess(),&owner,sizeof(owner));
}
GameControl::Entry* GameControl::known(DWORD pid)const{
    for(auto e=entries;e;e=e->next)if(e->id.pid==pid && running(e->handle))return e;
    return nullptr;
}
GameControl::Entry* GameControl::track(HANDLE h,GameId id,wchar_t* path){
    auto e=static_cast<Entry*>(HeapAlloc(GetProcessHeap(),HEAP_ZERO_MEMORY,sizeof(Entry)));
    if(e){e->handle=h;e->id=id;e->path=path;e->retryAt=1;e->next=entries;entries=e;}
    else{CloseHandle(h);HeapFree(GetProcessHeap(),0,path);}
    return e;
}
void GameControl::select(GameId id){
    selected=known(id.pid);state.id=id;state.error=0;state.name[0]=0;
    if(selected && !sameGame(id,selected->id))selected=nullptr;
    if(!selected){
        HANDLE h=queryProcess(id.pid);GameId actual{};
        if(!h)state.error=GetLastError();
        else if(!gameIdentity(h,actual) || !sameGame(actual,id) || !running(h)){
            CloseHandle(h);state.error=ERROR_PROCESS_ABORTED;
        }else{
            wchar_t* path=imagePath(h);
            if(!path){state.error=GetLastError();CloseHandle(h);}
            else if(!(selected=track(h,id,path)))state.error=ERROR_OUTOFMEMORY;
        }
    }
    refresh();
}
DWORD GameControl::change(Entry& e,int mode,DWORD_PTR performance,DWORD_PTR efficient){
    if(!running(e.handle)){e.mode=GameFree;return mode==GameFree?0:ERROR_PROCESS_ABORTED;}
    if(mode==GameFree && !e.mode)return 0;
    DWORD_PTR actual=0,system=0;
    if(!GetProcessAffinityMask(e.handle,&actual,&system))return GetLastError();
    if(e.mode && actual!=e.applied){
        e.mode=GameFree;e.retryAt=0;
        return mode==GameFree?0:ERROR_CANCELLED;
    }
    DWORD_PTR original=e.mode?e.original:actual;
    DWORD_PTR target=original & system;
    if(mode!=GameFree)target&=mode==GameP?performance:efficient;
    if(!target)return ERROR_NOT_SUPPORTED;
    // Keep the writable handle after a successful bind for teardown of this exact instance.
    HANDLE h=e.handle;
    if(!e.mode){
        h=OpenProcess(PROCESS_SET_INFORMATION|PROCESS_QUERY_LIMITED_INFORMATION|SYNCHRONIZE,FALSE,e.id.pid);
        if(!h)return GetLastError();
        GameId id{};BOOL critical=FALSE;DWORD err=0;
        if(!gameIdentity(h,id) || !sameGame(id,e.id) || !running(h))err=ERROR_PROCESS_ABORTED;
        else if(!IsProcessCritical(h,&critical))err=GetLastError();
        else if(critical)err=ERROR_ACCESS_DENIED;
        if(err){CloseHandle(h);return err;}
    }
    if(!SetProcessAffinityMask(h,target)){
        DWORD err=GetLastError();if(h!=e.handle)CloseHandle(h);return err;
    }
    if(h!=e.handle){CloseHandle(e.handle);e.handle=h;}
    e.mode=mode;e.original=original;e.applied=target;e.retryAt=0;
    if(!GetProcessAffinityMask(h,&actual,&system))return GetLastError();
    if(actual!=target){e.mode=GameFree;return ERROR_CANCELLED;}
    return 0;
}
void GameControl::apply(int mode,DWORD_PTR performance,DWORD_PTR efficient){
    if(!selected || mode<GameFree || mode>GameE)return;
    auto& current=*selected;
    current.error=current.saveError=0;current.retryAt=0;
    if(mode!=GameFree){
        current.error=change(current,mode,performance,efficient);
        if(current.error){refresh();return;}
    }
    current.saveError=state.loadError?state.loadError:rules.set(current.path,mode);
    if(!current.saveError || mode==GameFree)
        updateInstances(current.path,mode,performance,efficient,mode==GameFree?nullptr:selected,current.saveError);
    refresh();
}
DWORD GameControl::updateInstances(const wchar_t* path,int mode,DWORD_PTR performance,DWORD_PTR efficient,Entry* skip,DWORD saveError){
    DWORD liveError=0;
    for(auto e=entries;e;e=e->next){
        if(e==skip || !sameGamePath(e->path,path))continue;
        if(!running(e->handle)){e->mode=GameFree;continue;}
        e->saveError=saveError;
        e->error=change(*e,mode,performance,efficient);
        if(e->error && e->error!=ERROR_PROCESS_ABORTED && !liveError)liveError=e->error;
        e->retryAt=e->error && e->error!=ERROR_CANCELLED && mode!=GameFree?GetTickCount64()+15000:0;
    }
    nextScan=0;
    return liveError;
}
DWORD GameControl::editRule(const wchar_t* key,int mode,DWORD_PTR performance,DWORD_PTR efficient,DWORD& liveError){
    liveError=0;
    if(state.loadError)return state.loadError;
    if(mode<GameFree || mode>GameE)return ERROR_INVALID_PARAMETER;
    auto rule=rules.byKey(key);if(!rule)return ERROR_NOT_FOUND;
    // A forget releases the rule record. Keep its path through the live-instance update.
    auto path=static_cast<wchar_t*>(HeapAlloc(GetProcessHeap(),0,(lstrlenW(rule->path())+1)*sizeof(wchar_t)));
    if(!path)return ERROR_OUTOFMEMORY;
    lstrcpyW(path,rule->path());
    DWORD err=rules.set(path,mode);
    if(!err)liveError=updateInstances(path,mode,performance,efficient,nullptr,0);
    HeapFree(GetProcessHeap(),0,path);refresh();return err;
}
void GameControl::scan(DWORD_PTR performance,DWORD_PTR efficient){
    if(!selfPath || !owner.token.User.Sid)return;
    HANDLE snap=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
    if(snap==INVALID_HANDLE_VALUE)return;
    PROCESSENTRY32W row{};row.dwSize=sizeof(row);
    ULONGLONG now=GetTickCount64();
    if(Process32FirstW(snap,&row))do{
        DWORD pid=row.th32ProcessID,group;
        if(!rules.possible(row.szExeFile) || !ProcessIdToSessionId(pid,&group) || group!=session)continue;
        auto e=known(pid);
        if(e && (!e->retryAt || now<e->retryAt))continue;
        if(!e){
            HANDLE h=queryProcess(pid);if(!h)continue;
            wchar_t* path=imagePath(h);
            User user{};GameId id{};
            if(!path || !rules.mode(path) || sameGamePath(path,selfPath) || !gameIdentity(h,id) ||
               !readUser(h,&user,sizeof(user)) || !EqualSid(owner.token.User.Sid,user.token.User.Sid)){
                if(path)HeapFree(GetProcessHeap(),0,path);
                CloseHandle(h);continue;
            }
            e=track(h,id,path);if(!e)continue;
        }
        int mode=rules.mode(e->path);
        if(!mode){e->retryAt=0;continue;}
        e->error=change(*e,mode,performance,efficient);
        e->retryAt=e->error && e->error!=ERROR_CANCELLED?now+15000:0;
        if(!selected || (!running(selected->handle) && sameGamePath(selected->path,e->path)))selected=e;
    }while(Process32NextW(snap,&row));
    CloseHandle(snap);
}
void GameControl::refresh(){
    state.mode=state.remembered=GameFree;state.saveError=0;state.alive=false;
    state.rules=rules.count;
    for(Entry** slot=&entries;*slot;){
        auto e=*slot;bool alive=running(e->handle);
        if(!alive)e->mode=GameFree;
        if(e!=selected && (!alive || (!e->mode && !rules.mode(e->path)))){
            *slot=e->next;CloseHandle(e->handle);HeapFree(GetProcessHeap(),0,e->path);
            HeapFree(GetProcessHeap(),0,e);continue;
        }
        if(e->mode){
            DWORD_PTR actual=0,system=0;
            if(GetProcessAffinityMask(e->handle,&actual,&system) && actual!=e->applied){
                e->error=ERROR_CANCELLED;e->mode=GameFree;e->retryAt=0;
            }
        }
        if(e==selected){
            state.id=e->id;state.remembered=rules.mode(e->path);state.mode=e->mode;
            state.error=e->error;state.saveError=e->saveError;state.alive=alive;
            lstrcpynW(state.name,gameFileName(e->path),ARRAYSIZE(state.name));
        }
        slot=&e->next;
    }
}
void GameControl::poll(DWORD_PTR performance,DWORD_PTR efficient){
    ULONGLONG now=GetTickCount64();
    if(rules.count && performance && efficient && now>=nextScan){
        nextScan=now+1500;scan(performance,efficient);
    }
    refresh();
}
bool GameControl::restoreAll(){
    bool ok=true;
    for(auto e=entries;e;e=e->next)if(e->mode){
        e->error=change(*e,GameFree,0,0);if(e->error && e->mode)ok=false;
    }
    refresh();return ok;
}
void GameControl::close(){
    while(entries){auto e=entries;entries=e->next;CloseHandle(e->handle);
        HeapFree(GetProcessHeap(),0,e->path);HeapFree(GetProcessHeap(),0,e);}
    if(selfPath)HeapFree(GetProcessHeap(),0,selfPath);
    rules.close();
}
