#include "game_affinity.h"
#include "ui.h"
#include <tlhelp32.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <shlwapi.h>

namespace {
struct Candidate { GameChoice game; wchar_t title[128]; Candidate* next; };
struct Picker {
    DWORD worker;
    GameChoice selected;
    Candidate* first=nullptr;
    HBRUSH surface=nullptr,field=nullptr;
};
void freeList(Picker& p){
    while(p.first){Candidate* next=p.first->next;HeapFree(GetProcessHeap(),0,p.first);p.first=next;}
}
BOOL CALLBACK windowName(HWND w,LPARAM arg){
    if(!IsWindowVisible(w) || GetWindow(w,GW_OWNER) || (GetWindowLongPtrW(w,GWL_EXSTYLE)&WS_EX_TOOLWINDOW))return TRUE;
    DWORD cloaked=0;DwmGetWindowAttribute(w,DWMWA_CLOAKED,&cloaked,sizeof(cloaked));if(cloaked)return TRUE;
    DWORD pid=0;GetWindowThreadProcessId(w,&pid);
    for(auto row=reinterpret_cast<Picker*>(arg)->first;row;row=row->next){
        if(row->game.id.pid==pid && !row->title[0]){
            GetWindowTextW(w,row->title,ARRAYSIZE(row->title));break;
        }
    }
    return TRUE;
}
void enumerate(Picker& p){
    freeList(p);
    DWORD own=GetCurrentProcessId(),session=0;
    if(!ProcessIdToSessionId(own,&session))return;
    HANDLE snap=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
    if(snap==INVALID_HANDLE_VALUE)return;
    PROCESSENTRY32W info{};info.dwSize=sizeof(info);
    if(Process32FirstW(snap,&info))do{
        DWORD pid=info.th32ProcessID,group;
        if(!pid || pid==own || pid==p.worker || !ProcessIdToSessionId(pid,&group) || group!=session)continue;
        HANDLE h=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
        if(!h)continue;
        GameId id{};BOOL critical=FALSE;
        bool usable=gameIdentity(h,id) && IsProcessCritical(h,&critical) && !critical;
        CloseHandle(h);
        if(!usable)continue;
        auto row=static_cast<Candidate*>(HeapAlloc(GetProcessHeap(),HEAP_ZERO_MEMORY,sizeof(Candidate)));
        if(!row)break;
        row->game.id=id;lstrcpynW(row->game.name,info.szExeFile,MAX_PATH);
        row->next=p.first;p.first=row;
    }while(Process32NextW(snap,&info));
    CloseHandle(snap);EnumWindows(windowName,reinterpret_cast<LPARAM>(&p));
}
void filter(HWND dlg,Picker& p){
    HWND list=GetDlgItem(dlg,ID_GAME_LIST);
    wchar_t find[128];GetDlgItemTextW(dlg,ID_GAME_FILTER,find,ARRAYSIZE(find));
    bool all=IsDlgButtonChecked(dlg,ID_GAME_ALL)==BST_CHECKED;
    SendMessageW(list,WM_SETREDRAW,FALSE,0);
    SendMessageW(list,LB_RESETCONTENT,0,0);
    int count=0;
    for(auto row=p.first;row;row=row->next){
        if(!all && !row->title[0] && !sameGame(row->game.id,p.selected.id))continue;
        wchar_t line[448];
        wsprintfW(line,L"%s   ·   %lu   %s",row->game.name,row->game.id.pid,row->title);
        if(*find && !StrStrIW(line,find))continue;
        LRESULT i=SendMessageW(list,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(line));
        if(i<0)continue;
        SendMessageW(list,LB_SETITEMDATA,i,reinterpret_cast<LPARAM>(row));++count;
    }
    int selected=LB_ERR;
    for(int i=0;i<count;++i){
        auto row=reinterpret_cast<Candidate*>(SendMessageW(list,LB_GETITEMDATA,i,0));
        if(sameGame(row->game.id,p.selected.id)){selected=i;break;}
    }
    if(selected==LB_ERR && count==1)selected=0;
    SendMessageW(list,LB_SETCURSEL,selected,0);
    SendMessageW(list,WM_SETREDRAW,TRUE,0);InvalidateRect(list,nullptr,TRUE);
    EnableWindow(GetDlgItem(dlg,IDOK),selected>=0);
    wchar_t status[80];
    if(count)wsprintfW(status,L"%d 个进程",count);else lstrcpyW(status,L"没有匹配项，可勾选无窗口进程。");
    SetDlgItemTextW(dlg,ID_GAME_COUNT,status);
}
INT_PTR CALLBACK dialog(HWND dlg,UINT msg,WPARAM wp,LPARAM lp){
    auto p=reinterpret_cast<Picker*>(GetWindowLongPtrW(dlg,DWLP_USER));
    if(msg==WM_INITDIALOG){
        p=reinterpret_cast<Picker*>(lp);SetWindowLongPtrW(dlg,DWLP_USER,lp);
        BOOL dark=TRUE;DwmSetWindowAttribute(dlg,20,&dark,sizeof(dark));
        p->surface=CreateSolidBrush(RGB(25,29,32));p->field=CreateSolidBrush(RGB(39,45,48));
        SendDlgItemMessageW(dlg,ID_GAME_FILTER,EM_SETCUEBANNER,TRUE,reinterpret_cast<LPARAM>(L"搜索游戏、进程名或 PID"));
        SendDlgItemMessageW(dlg,ID_GAME_FILTER,EM_SETLIMITTEXT,127,0);
        enumerate(*p);filter(dlg,*p);return TRUE;
    }
    if(!p)return FALSE;
    switch(msg){
    case WM_COMMAND:{
        int id=LOWORD(wp),event=HIWORD(wp);
        if(id==IDCANCEL){EndDialog(dlg,IDCANCEL);return TRUE;}
        if(id==ID_GAME_REFRESH){enumerate(*p);filter(dlg,*p);return TRUE;}
        if((id==ID_GAME_FILTER && event==EN_CHANGE)||id==ID_GAME_ALL){filter(dlg,*p);return TRUE;}
        if(id==ID_GAME_LIST && event==LBN_SELCHANGE){EnableWindow(GetDlgItem(dlg,IDOK),TRUE);return TRUE;}
        if(id==IDOK || (id==ID_GAME_LIST && event==LBN_DBLCLK)){
            LRESULT i=SendDlgItemMessageW(dlg,ID_GAME_LIST,LB_GETCURSEL,0,0);
            if(i>=0){auto row=reinterpret_cast<Candidate*>(SendDlgItemMessageW(dlg,ID_GAME_LIST,LB_GETITEMDATA,i,0));
                p->selected=row->game;EndDialog(dlg,IDOK);}
            return TRUE;
        }
        break;}
    case WM_CTLCOLORDLG:return reinterpret_cast<INT_PTR>(p->surface);
    case WM_CTLCOLORSTATIC:case WM_CTLCOLOREDIT:case WM_CTLCOLORLISTBOX:{
        HDC dc=reinterpret_cast<HDC>(wp);bool surface=msg==WM_CTLCOLORSTATIC;
        SetTextColor(dc,RGB(232,238,235));SetBkColor(dc,surface?RGB(25,29,32):RGB(39,45,48));
        return reinterpret_cast<INT_PTR>(surface?p->surface:p->field);}
    case WM_CLOSE:EndDialog(dlg,IDCANCEL);return TRUE;
    case WM_DESTROY:freeList(*p);DeleteObject(p->surface);DeleteObject(p->field);break;
    }
    return FALSE;
}
}
bool chooseGame(HWND owner,DWORD workerPid,GameChoice& choice){
    Picker p{workerPid,choice};
    if(DialogBoxParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(IDD_GAMES),owner,dialog,reinterpret_cast<LPARAM>(&p))!=IDOK)return false;
    choice=p.selected;return true;
}
