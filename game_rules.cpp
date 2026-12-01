#include "game_affinity.h"
#include <objbase.h>
#include <stddef.h>

namespace {
constexpr wchar_t rulesKey[]=L"Software\\FEVM\\FNPH1 Console\\GameAffinityV1";
bool validMode(wchar_t c){return c==L'P' || c==L'E';}
}
bool sameGamePath(const wchar_t* a,const wchar_t* b){
    return a && b && CompareStringOrdinal(a,-1,b,-1,TRUE)==CSTR_EQUAL;
}
const wchar_t* gameFileName(const wchar_t* path){
    const wchar_t* name=path;
    for(const wchar_t* p=path;*p;++p)if(*p==L'\\')name=p+1;
    return name;
}
GameRules::Rule** GameRules::find(const wchar_t* path){
    Rule** slot=&first;
    while(*slot && !sameGamePath((*slot)->data+1,path))slot=&(*slot)->next;
    return slot;
}
GameRules::Rule* GameRules::make(const wchar_t* path,int mode){
    size_t chars=lstrlenW(path)+2;
    auto r=static_cast<Rule*>(HeapAlloc(GetProcessHeap(),HEAP_ZERO_MEMORY,sizeof(Rule)+chars*sizeof(wchar_t)));
    if(r){
        r->data[0]=mode==GameP?L'P':L'E';lstrcpyW(r->data+1,path);
        r->name=gameFileName(r->data+1);
    }
    return r;
}
int GameRules::Rule::mode()const{return data[0]==L'P'?GameP:GameE;}
const GameRules::Rule* GameRules::byKey(const wchar_t* key)const{
    for(auto r=first;r;r=r->next)if(lstrcmpW(key,r->key)==0)return r;
    return nullptr;
}
int GameRules::mode(const wchar_t* path){
    Rule* r=*find(path);
    return r?r->mode():GameFree;
}
bool GameRules::possible(const wchar_t* name)const{
    for(auto r=first;r;r=r->next)if(sameGamePath(name,r->name))return true;
    return false;
}
DWORD GameRules::load(){
    HKEY key=nullptr;
    DWORD err=RegOpenKeyExW(HKEY_CURRENT_USER,rulesKey,0,KEY_QUERY_VALUE,&key);
    if(err)return err==ERROR_FILE_NOT_FOUND?0:err;
    DWORD maxBytes=0;
    err=RegQueryInfoKeyW(key,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr,&maxBytes,nullptr,nullptr);
    if(maxBytes>65538)maxBytes=65538; // Win32 path plus type and terminator
    auto data=static_cast<wchar_t*>(HeapAlloc(GetProcessHeap(),0,maxBytes+sizeof(wchar_t)));
    if(!data)err=ERROR_OUTOFMEMORY;
    for(DWORD i=0;!err;++i){
        wchar_t keyName[39];DWORD chars=ARRAYSIZE(keyName),bytes=maxBytes,type=0;
        DWORD status=RegEnumValueW(key,i,keyName,&chars,nullptr,&type,reinterpret_cast<BYTE*>(data),&bytes);
        if(status==ERROR_NO_MORE_ITEMS)break;
        if(status==ERROR_MORE_DATA)continue;
        if(status){err=status;break;}
        if(type!=REG_SZ || bytes<6 || bytes%sizeof(wchar_t) || chars!=38)continue;
        size_t end=bytes/sizeof(wchar_t)-1;
        if(data[end] || !validMode(data[0]) || static_cast<size_t>(lstrlenW(data))!=end || !data[1])continue;
        if(*find(data+1))continue;
        auto r=make(data+1,data[0]==L'P'?GameP:GameE);
        if(!r){err=ERROR_OUTOFMEMORY;break;}
        lstrcpyW(r->key,keyName);r->next=first;first=r;++count;
    }
    if(data)HeapFree(GetProcessHeap(),0,data);
    RegCloseKey(key);return err;
}
DWORD GameRules::set(const wchar_t* path,int mode){
    Rule** slot=find(path);
    Rule* r=*slot;
    if(mode==GameFree){
        if(!r)return 0;
        DWORD err=RegDeleteKeyValueW(HKEY_CURRENT_USER,rulesKey,r->key);
        if(err && err!=ERROR_FILE_NOT_FOUND)return err;
        *slot=r->next;HeapFree(GetProcessHeap(),0,r);--count;return 0;
    }
    if(!r){
        r=make(path,mode);
        if(!r)return ERROR_OUTOFMEMORY;
        GUID key{};
        if(FAILED(CoCreateGuid(&key)) || !StringFromGUID2(key,r->key,ARRAYSIZE(r->key))){
            HeapFree(GetProcessHeap(),0,r);return ERROR_GEN_FAILURE;
        }
    }
    wchar_t old=r->data[0];r->data[0]=mode==GameP?L'P':L'E';
    DWORD bytes=(lstrlenW(r->data)+1)*sizeof(wchar_t);
    DWORD err=RegSetKeyValueW(HKEY_CURRENT_USER,rulesKey,r->key,REG_SZ,r->data,bytes);
    if(err){r->data[0]=old;if(!*slot)HeapFree(GetProcessHeap(),0,r);return err;}
    if(!*slot){*slot=r;++count;}
    return 0;
}
void GameRules::close(){
    while(first){auto next=first->next;HeapFree(GetProcessHeap(),0,first);first=next;}
    count=0;
}
