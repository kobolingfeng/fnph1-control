#include "game_affinity.h"
#include "ui.h"
#include "appearance.h"
#include <tlhelp32.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <shlwapi.h>

namespace {
struct Candidate { GameChoice game; wchar_t title[128]; HICON icon; Candidate* next; };
struct Picker {
    DWORD worker;
    GameChoice selected;
    GameId initial;
    Candidate* first=nullptr;
    RuleEditor editor{};
    GameRules rules;
    wchar_t key[39]{};
    int pending=0,requested=0;
    DWORD loadError=0;
    bool library()const{return editor.submit!=nullptr;}
};
void freeList(Picker& p){
    while(p.first){Candidate* next=p.first->next;if(p.first->icon)DestroyIcon(p.first->icon);HeapFree(GetProcessHeap(),0,p.first);p.first=next;}
}
BOOL CALLBACK windowName(HWND w,LPARAM arg){
    if(!IsWindowVisible(w) || GetWindow(w,GW_OWNER) || (GetWindowLongPtrW(w,GWL_EXSTYLE)&WS_EX_TOOLWINDOW))return TRUE;
    DWORD cloaked=0;DwmGetWindowAttribute(w,DWMWA_CLOAKED,&cloaked,sizeof(cloaked));if(cloaked)return TRUE;
    DWORD pid=0;GetWindowThreadProcessId(w,&pid);
    for(auto row=reinterpret_cast<Picker*>(arg)->first;row;row=row->next){
        if(row->game.id.pid==pid && !row->title[0]){
            GetWindowTextW(w,row->title,ARRAYSIZE(row->title));
            if(row->title[0]){
                auto icon=reinterpret_cast<HICON>(GetClassLongPtrW(w,GCLP_HICONSM));
                if(!icon)icon=reinterpret_cast<HICON>(GetClassLongPtrW(w,GCLP_HICON));
                if(icon)row->icon=CopyIcon(icon);
            }
            break;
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
void* currentItem(HWND dlg){
    HWND list=GetDlgItem(dlg,ID_GAME_LIST);
    LRESULT i=SendMessageW(list,LB_GETCURSEL,0,0);
    if(i==LB_ERR)return nullptr;
    LRESULT data=SendMessageW(list,LB_GETITEMDATA,i,0);
    return data==LB_ERR?nullptr:reinterpret_cast<void*>(data);
}
void actions(HWND dlg,Picker& p){
    void* row=currentItem(dlg);
    if(!p.library()){EnableWindow(GetDlgItem(dlg,IDOK),row!=nullptr);return;}
    auto r=static_cast<const GameRules::Rule*>(row);
    for(int id=ID_RULE_P;id<=ID_RULE_FORGET;++id){
        bool enabled=r && !p.pending && (id==ID_RULE_FORGET || r->mode()!=id-ID_RULE_P+GameP);
        EnableWindow(GetDlgItem(dlg,id),enabled);InvalidateRect(GetDlgItem(dlg,id),nullptr,FALSE);
    }
    SetDlgItemTextW(dlg,ID_RULE_PATH,r?r->path():L"");
    SendDlgItemMessageW(dlg,ID_RULE_PATH,EM_SETSEL,0,0);
}
void addItem(HWND list,const wchar_t* label,const void* data){
    LRESULT i=SendMessageW(list,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(label));
    if(i>=0)SendMessageW(list,LB_SETITEMDATA,i,reinterpret_cast<LPARAM>(data));
}
void filter(HWND dlg,Picker& p,bool leaveUnselected=false){
    HWND list=GetDlgItem(dlg,ID_GAME_LIST);
    wchar_t find[512];GetDlgItemTextW(dlg,ID_GAME_FILTER,find,ARRAYSIZE(find));
    SendMessageW(list,WM_SETREDRAW,FALSE,0);SendMessageW(list,LB_RESETCONTENT,0,0);
    if(p.library()){
        for(auto r=p.rules.list();r;r=r->next){
            if(*find && !StrStrIW(r->path(),find))continue;
            // Native listbox strings also give keyboard and accessibility clients the path and mode.
            size_t chars=lstrlenW(r->name)+lstrlenW(r->path())+18;
            auto label=static_cast<wchar_t*>(HeapAlloc(GetProcessHeap(),0,chars*sizeof(wchar_t)));
            if(!label)continue;
            lstrcpyW(label,r->name);lstrcatW(label,r->mode()==GameP?L" · 大核 · ":L" · 小核 · ");lstrcatW(label,r->path());
            addItem(list,label,r);HeapFree(GetProcessHeap(),0,label);
        }
    }else{
        bool all=IsDlgButtonChecked(dlg,ID_GAME_ALL)==BST_CHECKED;
        for(auto r=p.first;r;r=r->next){
            if(!all && !r->title[0] && !sameGame(r->game.id,p.initial))continue;
            wchar_t label[448];wsprintfW(label,L"%s   ·   %lu   %s",r->game.name,r->game.id.pid,r->title);
            if(!*find || StrStrIW(label,find))addItem(list,label,r);
        }
    }
    int count=static_cast<int>(SendMessageW(list,LB_GETCOUNT,0,0)),selected=LB_ERR;
    for(int i=0;i<count;++i){
        auto item=SendMessageW(list,LB_GETITEMDATA,i,0);
        bool match=p.library()?lstrcmpW(reinterpret_cast<const GameRules::Rule*>(item)->key,p.key)==0:
                               sameGame(reinterpret_cast<Candidate*>(item)->game.id,p.selected.id);
        if(match){selected=i;break;}
    }
    if(selected==LB_ERR && count && !leaveUnselected && (count==1 || p.library()))selected=0;
    SendMessageW(list,LB_SETCURSEL,selected,0);SendMessageW(list,WM_SETREDRAW,TRUE,0);
    HWND empty=GetDlgItem(dlg,ID_GAME_EMPTY);
    const wchar_t* msg=p.library() && !p.rules.count && !*find?L"还没有记住的游戏。在主页为游戏选择一次大小核即可。":
                       p.library()?L"没有匹配的游戏。":L"没有匹配的进程。可刷新或包含无窗口进程。";
    SetWindowTextW(empty,p.loadError?L"游戏规则读取失败。":msg);
    ShowWindow(list,count?SW_SHOW:SW_HIDE);ShowWindow(empty,count?SW_HIDE:SW_SHOW);
    InvalidateRect(list,nullptr,TRUE);InvalidateRect(empty,nullptr,TRUE);
    wchar_t status[64];
    if(p.library() && *find)wsprintfW(status,L"%d / %u 个游戏",count,p.rules.count);
    else wsprintfW(status,p.library()?L"%d 个游戏":L"%d 个进程",count);
    SetDlgItemTextW(dlg,ID_GAME_COUNT,status);actions(dlg,p);
}
void reload(HWND dlg,Picker& p,bool forget=false){
    SendDlgItemMessageW(dlg,ID_GAME_LIST,LB_RESETCONTENT,0,0);
    if(p.library()){
        p.rules.close();p.loadError=p.rules.load();
        if(p.loadError){p.rules.close();wchar_t msg[72];wsprintfW(msg,L"无法读取规则（%lu）。",p.loadError);SetDlgItemTextW(dlg,ID_RULE_STATUS,msg);}
    }else enumerate(p);
    filter(dlg,p,forget);
}
void finishEdit(HWND dlg,Picker& p){
    DWORD err=0,live=0;
    if(!p.pending || !p.editor.result(p.pending,err,live))return;
    p.pending=0;
    KillTimer(dlg,1);
    bool forgot=!err && p.requested==GameFree;
    if(forgot)p.key[0]=0;
    EnableWindow(GetDlgItem(dlg,ID_GAME_LIST),TRUE);EnableWindow(GetDlgItem(dlg,ID_GAME_FILTER),TRUE);
    reload(dlg,p,forgot);
    wchar_t note[110];
    if(err==ERROR_NOT_FOUND)lstrcpyW(note,L"这条规则已移除，列表已更新。");
    else if(err==ERROR_BROKEN_PIPE)lstrcpyW(note,L"控制器已断开，列表已重新读取。");
    else if(err)wsprintfW(note,L"修改失败（%lu），可重新选择后再试。",err);
    else if(live)wsprintfW(note,L"规则已%s，部分运行中实例未能同步（%lu）。",forgot?L"忘记":L"保存",live);
    else lstrcpyW(note,forgot?L"规则已忘记。":p.requested==GameP?L"已保存为只跑大核。":L"已保存为只跑小核。");
    if(!p.loadError)SetDlgItemTextW(dlg,ID_RULE_STATUS,note);
}
void draw(HWND dlg,Picker& p,const DRAWITEMSTRUCT& it){
    if(it.CtlID==ID_GAME_LIST){
        if(it.itemID==static_cast<UINT>(-1) || !it.itemData)return;
        if(p.library()){
            auto r=reinterpret_cast<const GameRules::Rule*>(it.itemData);
            appearance::gameWindowItem(it,r->name,r->path(),r->mode()==GameP?L"只跑大核":L"只跑小核",r->mode(),nullptr);
        }else{
            auto r=reinterpret_cast<Candidate*>(it.itemData);wchar_t pid[32];wsprintfW(pid,L"PID %lu",r->game.id.pid);
            appearance::gameWindowItem(it,r->title[0]?r->title:r->game.name,r->title[0]?r->game.name:L"无窗口进程",pid,0,r->icon);
        }
    }else{
        auto r=p.library()?static_cast<const GameRules::Rule*>(currentItem(dlg)):nullptr;
        appearance::gameDialogButton(it,r?r->mode():GameFree);
    }
}
INT_PTR CALLBACK dialog(HWND dlg,UINT msg,WPARAM wp,LPARAM lp){
    auto p=reinterpret_cast<Picker*>(GetWindowLongPtrW(dlg,DWLP_USER));
    if(msg==WM_INITDIALOG){
        p=reinterpret_cast<Picker*>(lp);SetWindowLongPtrW(dlg,DWLP_USER,lp);
        appearance::initGameWindow(dlg,p->library());reload(dlg,*p);
        SetFocus(GetDlgItem(dlg,ID_GAME_FILTER));return FALSE;
    }
    if(!p)return FALSE;
    switch(msg){
    case WM_COMMAND:{
        int id=LOWORD(wp),event=HIWORD(wp);
        if(id==IDCANCEL){EndDialog(dlg,IDCANCEL);return TRUE;}
        if(id==ID_GAME_FILTER && (event==EN_SETFOCUS || event==EN_KILLFOCUS)){InvalidateRect(dlg,nullptr,FALSE);return TRUE;}
        if(p->pending)return TRUE;
        if(id==ID_GAME_REFRESH){reload(dlg,*p);return TRUE;}
        if(id==ID_GAME_FILTER && event==EN_CHANGE){
            InvalidateRect(GetDlgItem(dlg,id),nullptr,TRUE);filter(dlg,*p);return TRUE;
        }
        if(id==ID_GAME_ALL){filter(dlg,*p);return TRUE;}
        void* item=currentItem(dlg);
        if(id==ID_GAME_LIST && event==LBN_SELCHANGE){
            if(item && p->library()){
                lstrcpyW(p->key,static_cast<const GameRules::Rule*>(item)->key);SetDlgItemTextW(dlg,ID_RULE_STATUS,L"");
            }else if(item)p->selected=static_cast<Candidate*>(item)->game;
            actions(dlg,*p);return TRUE;
        }
        if(!p->library() && (id==IDOK || (id==ID_GAME_LIST && event==LBN_DBLCLK))){
            if(item){p->selected=static_cast<Candidate*>(item)->game;EndDialog(dlg,IDOK);}
            return TRUE;
        }
        if(p->library() && id>=ID_RULE_P && id<=ID_RULE_FORGET && item && IsWindowEnabled(GetDlgItem(dlg,id))){
            auto r=static_cast<const GameRules::Rule*>(item);
            lstrcpyW(p->key,r->key);p->requested=id==ID_RULE_FORGET?GameFree:id==ID_RULE_P?GameP:GameE;
            p->pending=p->editor.submit(p->key,p->requested);
            if(p->pending){
                EnableWindow(GetDlgItem(dlg,ID_GAME_LIST),FALSE);EnableWindow(GetDlgItem(dlg,ID_GAME_FILTER),FALSE);
                SetTimer(dlg,1,100,nullptr);
            }
            SetDlgItemTextW(dlg,ID_RULE_STATUS,p->pending?L"正在更新规则…":L"控制器暂不可用，请稍后重试。");
            actions(dlg,*p);return TRUE;
        }
        break;}
    case WM_TIMER:if(p->library())finishEdit(dlg,*p);return TRUE;
    case WM_DRAWITEM:draw(dlg,*p,*reinterpret_cast<DRAWITEMSTRUCT*>(lp));return TRUE;
    case WM_ERASEBKGND:appearance::gameWindowBackground(dlg,(HDC)wp,p->library());return TRUE;
    case WM_PAINT:{PAINTSTRUCT ps{};HDC dc=BeginPaint(dlg,&ps);appearance::gameWindowBackground(dlg,dc,p->library());EndPaint(dlg,&ps);return TRUE;}
    case WM_CTLCOLORSTATIC:case WM_CTLCOLOREDIT:case WM_CTLCOLORLISTBOX:
        return reinterpret_cast<INT_PTR>(appearance::gameWindowColors((HDC)wp,msg!=WM_CTLCOLORSTATIC));
    case WM_CLOSE:EndDialog(dlg,IDCANCEL);return TRUE;
    case WM_DESTROY:KillTimer(dlg,1);SendDlgItemMessageW(dlg,ID_GAME_LIST,LB_RESETCONTENT,0,0);
        freeList(*p);p->rules.close();return TRUE;
    }
    return FALSE;
}
}
bool chooseGame(HWND owner,DWORD workerPid,GameChoice& choice){
    Picker p{};p.worker=workerPid;p.selected=choice;p.initial=choice.id;
    if(DialogBoxParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(IDD_GAMES),owner,dialog,reinterpret_cast<LPARAM>(&p))!=IDOK)return false;
    choice=p.selected;return true;
}
void showSavedGames(HWND owner,RuleEditor editor){
    Picker p{};p.editor=editor;
    DialogBoxParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(IDD_SAVED_GAMES),owner,dialog,reinterpret_cast<LPARAM>(&p));
}
