#pragma once
#include <windows.h>

struct GameId {
    DWORD pid=0;
    FILETIME born{};
};
enum GameMode { GameFree, GameP, GameE };
struct GameState {
    GameId id;
    int mode=GameFree;
    DWORD error=0;
    bool alive=false;
};
bool gameIdentity(HANDLE process,GameId& id);
bool sameGame(const GameId& a,const GameId& b);

class GameControl {
    struct Entry {
        GameId id;
        HANDLE handle;
        DWORD_PTR original, applied;
        int mode;
        Entry* next;
    };
    Entry* entries=nullptr;
    HANDLE selected=nullptr;
    void collect(bool restore);
public:
    GameState state;
    void select(GameId id);
    void apply(int mode,DWORD_PTR performance,DWORD_PTR efficient);
    void poll();
    bool restoreAll();
    void close();
};

struct GameChoice { GameId id; wchar_t name[MAX_PATH]; };
bool chooseGame(HWND owner,DWORD workerPid,GameChoice& choice);
