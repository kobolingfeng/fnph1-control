#pragma once
#include <windows.h>

// The worker owns the cache. Each registry value updates a single EXE atomically.
class GameRules {
public:
    struct Rule {
        Rule* next;
        wchar_t key[39];
        const wchar_t* name;
        wchar_t data[1]; // core type followed by the full executable path
        const wchar_t* path()const{return data+1;}
        int mode()const;
    };
    const Rule* list()const{return first;}
    const Rule* byKey(const wchar_t* key)const;
private:
    Rule* first=nullptr;
    Rule** find(const wchar_t* path);
    static Rule* make(const wchar_t* path,int mode);
public:
    unsigned count=0;
    DWORD load();
    int mode(const wchar_t* path);
    bool possible(const wchar_t* name) const;
    DWORD set(const wchar_t* path,int mode);
    void close();
};
bool sameGamePath(const wchar_t* a,const wchar_t* b);
const wchar_t* gameFileName(const wchar_t* path);
