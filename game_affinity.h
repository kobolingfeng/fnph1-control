#pragma once
#include <windows.h>
#include "game_rules.h"

struct GameId {
    DWORD pid=0;
    FILETIME born{};
};
enum GameMode { GameFree, GameP, GameE };
struct GameState {
    GameId id;
    int mode=GameFree,remembered=GameFree;
    DWORD error=0,saveError=0,loadError=0;
    unsigned rules=0;
    bool alive=false;
    wchar_t name[MAX_PATH]{};
};
bool gameIdentity(HANDLE process,GameId& id);
bool sameGame(const GameId& a,const GameId& b);

class GameControl {
    struct Entry {
        Entry* next;
        GameId id;
        HANDLE handle;
        wchar_t* path;
        DWORD_PTR original,applied;
        int mode;
        DWORD error,saveError;
        ULONGLONG retryAt;
    };
    Entry* entries=nullptr;
    Entry* selected=nullptr;
    GameRules rules;
    DWORD session=0;
    wchar_t* selfPath=nullptr;
    struct User {TOKEN_USER token;BYTE sid[SECURITY_MAX_SID_SIZE];} owner{};
    ULONGLONG nextScan=0;
    Entry* known(DWORD pid)const;
    Entry* track(HANDLE handle,GameId id,wchar_t* path);
    DWORD change(Entry& entry,int mode,DWORD_PTR performance,DWORD_PTR efficient);
    void scan(DWORD_PTR performance,DWORD_PTR efficient);
    void refresh();
public:
    GameState state;
    void open();
    void select(GameId id);
    void apply(int mode,DWORD_PTR performance,DWORD_PTR efficient);
    void poll(DWORD_PTR performance,DWORD_PTR efficient);
    bool restoreAll();
    void close();
};

struct GameChoice { GameId id; wchar_t name[MAX_PATH]; };
bool chooseGame(HWND owner,DWORD workerPid,GameChoice& choice);
