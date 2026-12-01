#include "game_affinity.h"

bool gameIdentity(HANDLE process,GameId& id) {
    FILETIME exitTime,kernel,user;
    id.pid=GetProcessId(process);
    return id.pid && GetProcessTimes(process,&id.born,&exitTime,&kernel,&user);
}
bool sameGame(const GameId& a,const GameId& b) {
    return a.pid==b.pid && CompareFileTime(&a.born,&b.born)==0;
}
static DWORD openVerified(const GameId& id,DWORD access,HANDLE& handle) {
    handle=OpenProcess(access|PROCESS_QUERY_LIMITED_INFORMATION|SYNCHRONIZE,FALSE,id.pid);
    if(!handle)return GetLastError();
    GameId actual{};
    if(gameIdentity(handle,actual) && sameGame(id,actual) && WaitForSingleObject(handle,0)==WAIT_TIMEOUT)return 0;
    CloseHandle(handle);handle=nullptr;return ERROR_PROCESS_ABORTED;
}
void GameControl::select(GameId id) {
    if(selected)CloseHandle(selected);
    selected=nullptr;state={};state.id=id;
    state.error=openVerified(id,0,selected);
    poll();
}
// Keep the original handle (and creation time) for the lifetime of each binding.
void GameControl::collect(bool restore) {
    for(Entry** slot=&entries;*slot;){
        Entry* e=*slot;
        bool current=sameGame(state.id,e->id);
        bool finished=WaitForSingleObject(e->handle,0)==WAIT_OBJECT_0;
        DWORD_PTR actual=0,system=0;
        if(!finished){
            DWORD error=0;
            if(!GetProcessAffinityMask(e->handle,&actual,&system))error=GetLastError();
            else if(actual!=e->applied){finished=true;error=ERROR_CANCELLED;}
            else if(restore){
                if(SetProcessAffinityMask(e->handle,e->original))finished=true;
                else error=GetLastError();
            }
            if(current && error)state.error=error;
        }
        if(finished){
            if(current)state.mode=GameFree;
            *slot=e->next;CloseHandle(e->handle);HeapFree(GetProcessHeap(),0,e);
        }else{
            if(current)state.mode=e->mode;
            slot=&e->next;
        }
    }
}
void GameControl::poll() {
    state.alive=selected && WaitForSingleObject(selected,0)==WAIT_TIMEOUT;
    collect(false);
}
void GameControl::apply(int mode,DWORD_PTR performance,DWORD_PTR efficient) {
    state.error=0;
    poll();
    if(!state.alive){state.error=ERROR_PROCESS_ABORTED;return;}
    if(state.error || mode<GameFree || mode>GameE)return;
    Entry** slot=&entries;
    while(*slot && !sameGame((*slot)->id,state.id))slot=&(*slot)->next;
    Entry* e=*slot;
    if(!e && mode==GameFree)return;
    HANDLE process=e?e->handle:nullptr;
    if(!e){
        DWORD err=openVerified(state.id,PROCESS_SET_INFORMATION,process);
        if(err){state.error=err;return;}
    }
    DWORD_PTR actual=0,system=0;
    BOOL critical=FALSE;
    if(!IsProcessCritical(process,&critical))state.error=GetLastError();
    else if(critical)state.error=ERROR_ACCESS_DENIED;
    else if(!GetProcessAffinityMask(process,&actual,&system))state.error=GetLastError();
    else if(e && actual!=e->applied){poll();state.error=ERROR_CANCELLED;return;}
    DWORD_PTR original=e?e->original:actual;
    DWORD_PTR mask=original & system;
    if(mode!=GameFree)mask&=mode==GameP?performance:efficient;
    if(!state.error && !mask)state.error=ERROR_NOT_SUPPORTED;
    if(!state.error && !e){
        e=static_cast<Entry*>(HeapAlloc(GetProcessHeap(),HEAP_ZERO_MEMORY,sizeof(Entry)));
        if(!e)state.error=ERROR_OUTOFMEMORY;
    }
    if(!state.error && !SetProcessAffinityMask(process,mask))state.error=GetLastError();
    if(state.error){
        if(!*slot){if(e)HeapFree(GetProcessHeap(),0,e);CloseHandle(process);}
        return;
    }
    state.mode=mode;
    if(mode==GameFree){
        *slot=e->next;CloseHandle(process);HeapFree(GetProcessHeap(),0,e);
    }else{
        e->id=state.id;e->original=original;e->applied=mask;e->handle=process;e->mode=mode;
        *slot=e;
        DWORD_PTR check=0;
        if(!GetProcessAffinityMask(process,&check,&system))state.error=GetLastError();
        else if(check!=mask){state.error=ERROR_CANCELLED;poll();}
    }
}
bool GameControl::restoreAll() {
    collect(true);
    if(entries && !state.error)state.error=ERROR_WRITE_FAULT;
    return !entries;
}
void GameControl::close() {
    if(selected)CloseHandle(selected);
}
