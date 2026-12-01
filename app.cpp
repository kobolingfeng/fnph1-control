#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include "preferences.h"
#include "game_affinity.h"
#include "firmware.h"
#include "power.h"
#include "appearance.h"
#include "ui.h"

// The controller owns the hardware session. Broken command pipe = GUI exited,
// including a forced close. Only explicit commands change the hardware.
enum Action { Release = -1, Close = -2, SleepRelease = -3, Wake = -4, Ack = -5, PowerBase = 1000, ModeBase = 2000, CoreBase = 3000 };
enum Notice { Watching, Applied, Automatic, Hot, Stalled, ReadError, WriteError, ReleaseError, Connecting };
constexpr int GameSelect=4000, GameChange=4010, SavedChange=4020;
struct Command { int serial, value; GameId game{}; wchar_t ruleKey[39]{}; };
struct Snapshot {
    int rpm, temp, manual, serial, sampleIndex;
    Notice notice;
    HRESULT sensorError, actionError;
    PowerSample power;
    GameState game;
    int ruleSerial;
    DWORD ruleError,ruleLiveError;
    DWORD saveError, restoreError;
    bool savedPower;
};
static bool sendPacket(HANDLE pipe, const void* data, DWORD size) {
    DWORD n;
    return WriteFile(pipe, data, size, &n, nullptr) && n == size;
}
static bool getPacket(HANDLE pipe, void* data, DWORD size) {
    DWORD n;
    return ReadFile(pipe, data, size, &n, nullptr) && n == size;
}
static bool releaseFan(Firmware& fw, Snapshot& s, Notice reason) {
    HRESULT hr = fw.setDuty(AUTO_DUTY);
    if (FAILED(hr)) { s.notice = ReleaseError; s.actionError = hr; return false; }
    s.manual = 0;
    s.notice = reason;
    return true;
}
static bool applyFan(Firmware& fw, Snapshot& s, int duty) {
    if (FAILED(s.sensorError)) { s.notice=ReadError; return false; }
    if (s.temp >= HOT_C) { s.notice=Hot; return false; }
    s.manual=duty; // Even a failed reply can follow a successful firmware write.
    s.actionError=fw.setDuty(duty);
    if (FAILED(s.actionError)) { releaseFan(fw,s,WriteError); return false; }
    s.notice=Applied;
    return true;
}
using preferences::Profile;
static Profile activeProfile(const Snapshot& s, const PackagePower& power) {
    return {s.manual, power.data.hardware ? 0 : power.data.target, power.wattsFor(false),
            power.wattsFor(true), power.data.core};
}
static bool hasSettings(const Profile& p) {
    return p.fan || p.software || p.pl1 || p.pl2 || p.core;
}
static void restoreReady(Profile& todo, Snapshot& s, Firmware& fw, PackagePower& power) {
    if (FAILED(s.sensorError)) return;
    if (todo.fan && s.rpm>0) {
        if (!applyFan(fw,s,todo.fan)) s.restoreError=ERROR_NOT_READY;
        todo.fan=0;
    }
    if (todo.core && power.data.hybrid) {
        power.setCore(todo.core);
        if (power.data.coreError) s.restoreError=power.data.coreError;
        todo.core=0;
    }
    if (todo.software && power.data.mw>=0) {
        power.selectMode(0);
        if (!power.data.error) power.set(todo.software);
        if (power.data.error) s.restoreError=power.data.error;
        todo.software=0;
    }
    if ((todo.pl1 || todo.pl2) && power.data.interfaceState==PackageLimit::Ready) {
        // If the saved PL1 exceeds today's PL2, raise the ceiling first.
        bool burst=todo.pl2 && todo.pl1 && power.data.pl2mw>=0 && todo.pl1*1000>power.data.pl2mw;
        for (int i=0;i<2;++i,burst=!burst) {
            int& watts=burst ? todo.pl2 : todo.pl1;
            if (!watts) continue;
            power.selectMode(burst ? 2 : 1);
            if (!power.data.error) power.set(watts);
            if (power.data.error) s.restoreError=power.data.error;
            watts=0;
        }
    }
}
static int controller(bool login) {
    HANDLE in = GetStdHandle(STD_INPUT_HANDLE), out = GetStdHandle(STD_OUTPUT_HANDLE);
    if (GetFileType(in) != FILE_TYPE_PIPE || GetFileType(out) != FILE_TYPE_PIPE) return 2;
    static Snapshot s{};
    s.rpm = s.temp = -1;
    s.notice = Connecting;
    HANDLE lock = CreateMutexW(nullptr, FALSE, L"Global\\FNPH1.Fan.HardwareSession.1");
    DWORD wait = lock ? WaitForSingleObject(lock, 5000) : WAIT_FAILED;
    if (wait != WAIT_OBJECT_0 && wait != WAIT_ABANDONED) {
        s.sensorError = HRESULT_FROM_WIN32(ERROR_BUSY);
        s.notice = ReadError;
        sendPacket(out, &s, sizeof(s));
        if (lock) CloseHandle(lock);
        return 3;
    }
    HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    HRESULT security = FAILED(com) ? com : CoInitializeSecurity(nullptr, -1, nullptr, nullptr,
        RPC_C_AUTHN_LEVEL_DEFAULT, RPC_C_IMP_LEVEL_IMPERSONATE, nullptr, EOAC_NONE, nullptr);
    if (security == RPC_E_TOO_LATE) security = S_OK;
    Firmware fw;
    PackagePower power;
    GameControl games;
    power.open();
    games.open();
    Profile saved=preferences::loadProfile();
    Profile todo=login ? saved : Profile{};
    bool connected=false, suspended=false, outstanding=false;
    ULONGLONG restoreUntil=GetTickCount64()+90000;
    ULONGLONG nextSample = 0, noTachSince = 0;
    for (;;) {
        DWORD available = 0;
        if (!PeekNamedPipe(in, nullptr, 0, nullptr, &available, nullptr)) break;
        bool command = available >= sizeof(Command);
        Command req = {};
        if (command && !getPacket(in, &req, sizeof(req))) break;
        if (command && req.value==Ack) { outstanding=false; continue; }
        ULONGLONG now = GetTickCount64();
        if (!command && now < nextSample) { Sleep(150); continue; }
        if (!connected) {
            s.sensorError = FAILED(security) ? security : fw.connect();
            connected = SUCCEEDED(s.sensorError);
            if (!connected) fw.close();
        }
        if (connected) {
            s.sensorError = fw.sample(s.rpm, s.temp);
            if (s.notice == Connecting && SUCCEEDED(s.sensorError)) s.notice = Watching;
        }
        if (!suspended && !(command && req.value==SleepRelease)) power.poll();
        ++s.sampleIndex;
        if (command) {
            s.serial=req.serial;
            s.actionError=S_OK;
            bool save=false;
            if (req.value==Close || req.value==SleepRelease) {
                if (req.value==SleepRelease && !suspended) {
                    Profile active=activeProfile(s,power);
                    if (active.fan) todo.fan=active.fan;
                    if (active.core) todo.core=active.core;
                    if (active.software) todo.software=active.software;
                    if (active.pl1>0) todo.pl1=active.pl1;
                    if (active.pl2>0) todo.pl2=active.pl2;
                    suspended=true;
                }
                power.releaseAll();
                bool done=!s.manual || (connected && releaseFan(fw,s,Automatic));
                if (req.value==Close && games.restoreAll() && done && !power.ownsAnything()) break;
                if (!done) { s.notice=ReleaseError; if (!connected) s.actionError=s.sensorError; }
            } else if (req.value==GameSelect) {
                games.select(req.game);
            } else if (req.value>=GameChange && req.value<=GameChange+GameE) {
                if(sameGame(req.game,games.state.id))
                    games.apply(req.value-GameChange,power.data.activity.pMask,power.data.activity.eMask);
            } else if(req.value>=SavedChange && req.value<=SavedChange+GameE){
                s.ruleSerial=req.serial;
                s.ruleError=games.editRule(req.ruleKey,req.value-SavedChange,power.data.activity.pMask,
                                           power.data.activity.eMask,s.ruleLiveError);
            } else if (req.value==Wake) {
                if (suspended) { suspended=false; restoreUntil=now+90000; }
            } else if (!suspended) {
                s.restoreError=0;
                if (req.value>=CoreBase && req.value<=CoreBase+static_cast<int>(EfficiencyOnly)) {
                    todo.core=0;
                    power.setCore(req.value-CoreBase);
                    if (!power.data.coreError) { saved.core=power.data.core; save=true; }
                } else if (req.value>=ModeBase && req.value<=ModeBase+2) {
                    bool hardware=power.data.hardware, wasOwned=power.data.owned;
                    power.selectMode(req.value-ModeBase);
                    todo.software=todo.pl1=todo.pl2=0;
                    if (!power.data.error && wasOwned && hardware!=power.data.hardware) {
                        saved.software=saved.pl1=saved.pl2=0; save=true;
                    }
                } else if (req.value==PowerBase ||
                           (req.value>=PowerBase+MIN_WATTS && req.value<=PowerBase+MAX_WATTS)) {
                    todo.software=todo.pl1=todo.pl2=0;
                    if (req.value==PowerBase || (connected && SUCCEEDED(s.sensorError))) power.set(req.value-PowerBase);
                    else power.data.error=ERROR_NOT_READY;
                    if (!power.data.error) {
                        Profile active=activeProfile(s,power);
                        saved.software=active.software; saved.pl1=active.pl1; saved.pl2=active.pl2;
                        save=true;
                    }
                } else if (req.value==Release) {
                    todo.fan=0;
                    if (connected && releaseFan(fw,s,Automatic)) { saved.fan=0; save=true; }
                    else if (!connected) { s.notice=ReleaseError; s.actionError=s.sensorError; }
                } else if (req.value>=MIN_DUTY && req.value<=100) {
                    todo.fan=0;
                    if (applyFan(fw,s,req.value)) {
                        saved.fan=s.manual; save=true; noTachSince=0;
                    }
                }
                if (save) s.saveError=preferences::saveProfile(saved);
            }
        }
        if (!suspended && hasSettings(todo)) {
            restoreReady(todo,s,fw,power);
            if (now>=restoreUntil && hasSettings(todo)) { s.restoreError=ERROR_NOT_READY; todo={}; }
        }
        if (s.manual) {
            if (s.rpm != 0) noTachSince = 0;
            else if (!noTachSince) noTachSince = now;
            Notice why = Applied;
            if (FAILED(s.sensorError)) why = ReadError;
            else if (s.temp >= HOT_C) why = Hot;
            else if (noTachSince && now - noTachSince >= 5000) why = Stalled;
            else if (s.notice == ReleaseError) why = Automatic;
            if (why != Applied && connected && releaseFan(fw, s, why)) {
                saved.fan=0; s.saveError=preferences::saveProfile(saved);
            }
        }
        s.power = power.data;
        bool watchGames=!suspended && !(command && req.value==Close);
        games.poll(watchGames?power.data.activity.pMask:0,watchGames?power.data.activity.eMask:0);
        s.game=games.state;
        s.savedPower=saved.software || saved.pl1 || saved.pl2;
        // A stalled or hidden dashboard may stop reading indefinitely. One packet in
        // flight keeps WriteFile nonblocking without tying the control loop to the UI.
        if (!outstanding) {
            if (!sendPacket(out,&s,sizeof(s))) break;
            outstanding=true;
        }
        if (FAILED(s.sensorError) && connected) { fw.close(); connected = false; }
        nextSample = now + (FAILED(s.sensorError) ? 2000 : 1000);
    }
    // Parent disappeared or its response pipe broke during a write.
    for (int i = 0; s.manual && i < 4; ++i) {
        if (!connected) connected = SUCCEEDED(fw.connect());
        if (connected && releaseFan(fw, s, Automatic)) break;
        fw.close(); connected = false; Sleep(300);
    }
    for (int i=0; power.ownsAnything() && i<4; ++i) {
        if (!power.releaseAll()) break;
        Sleep(250);
    }
    power.close();
    bool gamesRestored=false;
    for(int i=0;i<4 && !(gamesRestored=games.restoreAll());++i)Sleep(150);
    games.close();
    fw.close();
    if (SUCCEEDED(com)) CoUninitialize();
    ReleaseMutex(lock); CloseHandle(lock);
    return s.manual || power.ownsAnything() || !gamesRestored ? 4 : 0;
}

static HANDLE child, commands, updates;
static HWND window;
static int wattsHistory[60];
static Snapshot state;
static GameChoice gameChoice;
static int sequence, pending, history[60], historyUsed, historyPos;
static bool closing, stopped, loginLaunch;
static UINT taskbarCreated;
static bool trayReady;
static ULONGLONG lastTrayAttempt;
static ULONGLONG lastUpdate, lastGraph;
static int shownMode=-1, shownDuty=-1, shownTarget=-1;

static bool startController() {
    SECURITY_ATTRIBUTES sa = {sizeof(sa), nullptr, TRUE};
    HANDLE in = nullptr, out = nullptr;
    bool ready = CreatePipe(&in, &commands, &sa, 0) &&
                 SetHandleInformation(commands, HANDLE_FLAG_INHERIT, 0) &&
                 CreatePipe(&updates, &out, &sa, 0) &&
                 SetHandleInformation(updates, HANDLE_FLAG_INHERIT, 0);
    static wchar_t exe[32768];
    wchar_t args[55];
    lstrcpyW(args,loginLaunch ? L"FNPH1-Fan.exe --controller-login" : L"FNPH1-Fan.exe --controller");
    DWORD len = GetModuleFileNameW(nullptr, exe, ARRAYSIZE(exe));
    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = in; si.hStdOutput = out; si.hStdError = out;
    PROCESS_INFORMATION pi = {};
    if (ready && len && len < ARRAYSIZE(exe) && CreateProcessW(exe, args, nullptr, nullptr, TRUE,
            CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        child = pi.hProcess; CloseHandle(pi.hThread);
    }
    if (in) CloseHandle(in);
    if (out) CloseHandle(out);
    return child != nullptr;
}
static void text(int id, const wchar_t* value) {
    wchar_t old[160];
    GetDlgItemTextW(window, id, old, 160);
    if (lstrcmpW(old, value)) SetDlgItemTextW(window, id, value);
}
static void controls(bool valid) {
    bool allow = !pending && !closing && !stopped;
    EnableWindow(GetDlgItem(window, ID_SLIDER), allow && valid);
    EnableWindow(GetDlgItem(window, ID_APPLY), allow && valid && state.temp < HOT_C);
    EnableWindow(GetDlgItem(window, ID_AUTO), allow && (valid || state.manual));
    bool powerOK = allow && valid && (state.power.hardware ? state.power.interfaceState==PackageLimit::Ready : state.power.mw>=0);
    EnableWindow(GetDlgItem(window, ID_WSLIDER), powerOK);
    EnableWindow(GetDlgItem(window, ID_WAPPLY), powerOK);
    EnableWindow(GetDlgItem(window, ID_WAUTO), allow && (state.power.owned || state.savedPower));
    bool hardwareOK=state.power.interfaceState==PackageLimit::Ready;
    EnableWindow(GetDlgItem(window,ID_MODE_SOFTWARE),allow && valid);
    EnableWindow(GetDlgItem(window,ID_MODE_PL1),allow && valid && hardwareOK);
    EnableWindow(GetDlgItem(window,ID_MODE_PL2),allow && valid && hardwareOK);
    for(int id=ID_CORE_DEFAULT;id<=ID_CORE_EFFICIENCY_ONLY;++id)
        EnableWindow(GetDlgItem(window,id),allow && valid && state.power.hybrid);
    EnableWindow(GetDlgItem(window,ID_SAVED_GAMES),allow && child);
    bool masks=state.power.activity.pMask && state.power.activity.eMask;
    bool game=allow && sameGame(gameChoice.id,state.game.id) && state.game.alive;
    EnableWindow(GetDlgItem(window,ID_GAME_PICK),allow && masks);
    EnableWindow(GetDlgItem(window,ID_GAME_P),game && masks);
    EnableWindow(GetDlgItem(window,ID_GAME_E),game && masks);
    EnableWindow(GetDlgItem(window,ID_GAME_RESTORE),allow && (state.game.mode!=GameFree || state.game.remembered!=GameFree));
}
static void showGame(){
    const GameState& g=state.game;wchar_t info[144];
    if(g.id.pid && !sameGame(g.id,gameChoice.id)){
        gameChoice.id=g.id;
        lstrcpynW(gameChoice.name,g.name,ARRAYSIZE(gameChoice.name));
        if(*g.name)SetDlgItemTextW(window,ID_GAME_PICK,g.name);
    }
    if(!g.id.pid){
        if(g.loadError)wsprintfW(info,L"读取游戏记忆失败（%lu）。",g.loadError);
        else if(g.rules)wsprintfW(info,L"已记住 %u 个游戏 · 等待游戏启动",g.rules);
        else lstrcpyW(info,state.power.activity.pMask && state.power.activity.eMask ?
            L"选择游戏后，核心设置将自动记住。" : state.sampleIndex?L"需要单处理器组的混合架构 CPU。":L"正在检测可用核心组…");
    }else if(g.saveError)wsprintfW(info,g.mode?L"本次已限定，保存失败（%lu）。":L"本次已恢复，忘记失败（%lu）。",g.saveError);
    else if(!g.alive && g.remembered)wsprintfW(info,L"已记住%s · 等待游戏重启",g.remembered==GameP?L"大核":L"小核");
    else if(g.error==ERROR_ACCESS_DENIED)lstrcpyW(info,L"此进程拒绝访问，无法应用限定。");
    else if(!g.alive)lstrcpyW(info,L"进程已退出，可选择其他游戏。");
    else if(g.error==ERROR_CANCELLED)lstrcpyW(info,L"亲和性已由外部更改，保留当前设置。");
    else if(g.error==ERROR_NOT_SUPPORTED)lstrcpyW(info,L"进程可用核心与所选类别没有交集。");
    else if(g.error)wsprintfW(info,L"进程设置失败（%lu），可重试。",g.error);
    else wsprintfW(info,L"PID %lu  ·  %s%s",g.id.pid,g.mode==GameP?L"已限定性能核":g.mode==GameE?L"已限定能效核":L"使用原始核心范围",
                   g.remembered?L" · 已记住":L"");
    text(ID_GAME_STATUS,info);
}
static void showState() {
    wchar_t buf[160];
    if (state.rpm >= 0) wsprintfW(buf, L"%d RPM", state.rpm);
    else lstrcpyW(buf, L"— RPM");
    text(ID_RPM, buf);
    if (state.temp > 0) wsprintfW(buf, L"%d °C", state.temp);
    else lstrcpyW(buf, L"— °C");
    text(ID_TEMP, buf);
    if (state.manual) wsprintfW(buf, L"手动 · %d%%", state.manual);
    else lstrcpyW(buf, state.notice == Watching || state.notice == Connecting ? L"仅监测" : L"自动");
    text(ID_MODE, buf);
    int mw = state.power.mw;
    if (mw >= 0) { int tenths = (mw+50)/100; wsprintfW(buf,L"%d.%d W",tenths/10,tenths%10); }
    else lstrcpyW(buf,L"— W");
    text(ID_WATTS,buf);
    if (closing || pending) return;
    showGame();
    appearance::gameMode(window,state.game.alive?state.game.mode:GameFree);
    appearance::setCores(window,state.power.hybrid?state.power.core:-1,&state.power.activity);
    if(state.power.coreError==ERROR_CANCELLED)text(ID_CORE_STATUS,L"已跟随新的系统电源方案。");
    else if(state.power.coreError){
        wsprintfW(buf,L"调度策略应用失败（%08X）。",state.power.coreError);
        text(ID_CORE_STATUS,buf);
    }else if(!state.power.hybrid)text(ID_CORE_STATUS,L"此设备的核心调度当前不可用。");
    else if(state.power.core>=PerformanceOnly)text(ID_CORE_STATUS,L"已请求限定核心，Windows 仍可能跨核调度。");
    else text(ID_CORE_STATUS,L"Windows 全局线程策略");
    int mode=state.power.hardware?(state.power.burst?2:1):0;
    if (shownDuty!=state.manual && state.sampleIndex) {
        shownDuty=state.manual;
        if (shownDuty) {
            SendDlgItemMessageW(window,ID_SLIDER,TBM_SETPOS,TRUE,shownDuty);
            wsprintfW(buf,L"%d%%",shownDuty); text(ID_PERCENT,buf);
        }
    }
    if((mode!=shownMode || (state.power.target && shownTarget!=state.power.target)) && state.sampleIndex) {
        shownMode=mode;
        appearance::selectMode(window,mode);
        int initial=mode?(mode==2?state.power.pl2mw:state.power.pl1mw)/1000:(state.power.target ? state.power.target : 25);
        if(initial<MIN_WATTS)initial=MIN_WATTS;
        if(initial>MAX_WATTS)initial=MAX_WATTS;
        SendDlgItemMessageW(window,ID_WSLIDER,TBM_SETPOS,TRUE,initial);
        wsprintfW(buf,L"%d W",initial);text(ID_TGT,buf);
        InvalidateRect(GetDlgItem(window,ID_WSLIDER),nullptr,FALSE);
    }
    shownTarget=state.power.target;
    if(mode)lstrcpyW(buf,mode==2?L"短时上限 PL2  ·  PawnIO":L"持续上限 PL1  ·  PawnIO");
    else if(state.power.interfaceState==PackageLimit::Locked)lstrcpyW(buf,L"软件调频  ·  硬件已锁定");
    else if(state.power.interfaceState==PackageLimit::Unavailable)lstrcpyW(buf,L"软件调频  ·  PawnIO 不可用");
    else lstrcpyW(buf,L"软件调频  ·  免驱");
    text(ID_WHINT,buf);
    text(ID_WAUTO,mode?L"恢复原值":L"恢复系统");
    if (state.power.error == ERROR_CANCELLED) lstrcpyW(buf,L"已跟随新的系统电源方案。");
    else if (state.power.error == static_cast<DWORD>(HRESULT_FROM_WIN32(ERROR_CANCELLED))) lstrcpyW(buf,L"外部已更改功耗上限，已保留外部设置。");
    else if (state.power.error == static_cast<DWORD>(E_INVALIDARG)) lstrcpyW(buf,L"持续上限不能高于短时上限。");
    else if (state.power.error) wsprintfW(buf,L"功耗设置错误 %08X，可重试。",state.power.error);
    else if (state.power.hardware && state.power.interfaceState==PackageLimit::Unavailable)
        lstrcpyW(buf,L"等待硬件上限回读…");
    else if (state.power.hardware) {
        wchar_t a[24],b[24];
        auto limitText=[](wchar_t* dest,int mw){
            if(mw<0)lstrcpyW(dest,L"关");
            else if(mw%1000)wsprintfW(dest,L"%d.%d W",mw/1000,(mw%1000)/100);
            else wsprintfW(dest,L"%d W",mw/1000);
        };
        limitText(a,state.power.pl1mw);limitText(b,state.power.pl2mw);
        wsprintfW(buf,L"回读  PL1 %s  ·  PL2 %s",a,b);
    }
    else if (state.power.target && mw<0) wsprintfW(buf,L"等待读数 · 保持 %d MHz 上限",state.power.mhz);
    else if (state.power.target) wsprintfW(buf,L"目标 %d W  ·  频率上限 %d MHz",state.power.target,state.power.mhz);
    else lstrcpyW(buf,mw<0?L"等待封装功耗读数…":L"当前由系统管理。");
    text(ID_WSTATUS,buf);
    bool valid = SUCCEEDED(state.sensorError) && state.rpm >= 0 && state.temp > 0;
    text(ID_LIVE,valid?L"监测在线":L"正在重连");
    controls(valid);
    if (state.notice == ReleaseError) {
        wsprintfW(buf, L"恢复自动失败（%08X），请重试。", static_cast<unsigned>(state.actionError));
    } else if (FAILED(state.sensorError)) {
        if (state.sensorError == HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED))
            lstrcpyW(buf, L"此版本适用于 FEVM FNPH1。");
        else wsprintfW(buf, L"读取接口失败（%08X），正在重连。", static_cast<unsigned>(state.sensorError));
    } else switch (state.notice) {
        case Applied: lstrcpyW(buf, L"当前手动设置已生效。"); break;
        case Automatic: lstrcpyW(buf, L"固件已接管风扇调速。"); break;
        case Hot: lstrcpyW(buf, L"CPU 温度达到 90 °C，风扇由固件控制。"); break;
        case Stalled: lstrcpyW(buf, L"持续未测到转速，已恢复自动。"); break;
        case ReadError: lstrcpyW(buf, L"监测已恢复。可重新选择转速。"); break;
        case WriteError: wsprintfW(buf, L"手动设置失败（%08X），已恢复自动。",static_cast<unsigned>(state.actionError)); break;
        default: lstrcpyW(buf, L"当前仅监测风扇。");
    }
    if (state.saveError) lstrcpyW(buf,L"设置已应用，保存至登录配置失败。");
    else if (state.restoreError) wsprintfW(buf,L"部分设置未能恢复（%08X）。",state.restoreError);
    text(ID_STATUS, buf);
}
static int request(int value,const wchar_t* key=nullptr) {
    if (!commands || stopped) return 0;
    Command req = {++sequence, value, gameChoice.id};
    if(key)lstrcpynW(req.ruleKey,key,ARRAYSIZE(req.ruleKey));
    if (!sendPacket(commands, &req, sizeof(req))) return 0;
    pending = req.serial;
    controls(false);
    text(value>=GameSelect?ID_GAME_STATUS:value>=CoreBase?ID_CORE_STATUS:value>=PowerBase?ID_WSTATUS:ID_STATUS, value == Close ? L"正在退出…" : L"正在应用设置…");
    return req.serial;
}
static int submitRule(const wchar_t* key,int mode){
    return pending || closing?0:request(SavedChange+mode,key);
}
static bool ruleResult(int serial,DWORD& error,DWORD& liveError){
    if(state.ruleSerial==serial){error=state.ruleError;liveError=state.ruleLiveError;return true;}
    if(stopped || !child){error=ERROR_BROKEN_PIPE;liveError=0;return true;}
    return false;
}
static void record(int rpm) {
    history[historyPos] = rpm;
    wattsHistory[historyPos] = state.power.mw;
    historyPos = (historyPos + 1) % 60;
    if (historyUsed < 60) ++historyUsed;
    InvalidateRect(GetDlgItem(window, ID_GRAPH), nullptr, FALSE);
    InvalidateRect(GetDlgItem(window, ID_WGRAPH), nullptr, FALSE);
}
static void poll() {
    DWORD bytes;
    Snapshot received;
    while (updates && PeekNamedPipe(updates, nullptr, 0, nullptr, &bytes, nullptr) &&
           bytes >= sizeof(received) && getPacket(updates, &received, sizeof(received))) {
        Command ack={0,Ack};
        sendPacket(commands,&ack,sizeof(ack));
        state = received;
        lastUpdate = GetTickCount64();
        if (pending && state.serial >= pending) {
            if (closing) { ShowWindow(window,SW_RESTORE); SetForegroundWindow(window); }
            pending = 0; closing = false;
        }
        showState();
    }
    ULONGLONG now = GetTickCount64();
    if (lastUpdate && now - lastUpdate > 4500 && !pending && !closing) {
        state.rpm = state.temp = state.power.mw = -1; controls(false);
        appearance::setCores(window,-1,nullptr);text(ID_CORE_STATUS,L"等待控制器更新…");
        text(ID_LIVE,L"等待数据");
        text(ID_WATTS,L"— W");
        text(ID_RPM, L"— RPM"); text(ID_TEMP, L"— °C");
        text(ID_STATUS, L"等待读数，风扇控制器尚未响应。");
    }
    bool fresh=lastUpdate && now-lastUpdate<=4500 && SUCCEEDED(state.sensorError);
    appearance::setReadings(window,!closing&&fresh?state.rpm:0,fresh?state.power.mw:-1,fresh?state.temp:-1);
    if (now - lastGraph >= 1000) { record(state.rpm); lastGraph = now; }
    if (child && WaitForSingleObject(child, 0) == WAIT_OBJECT_0) {
        DWORD code = 1; GetExitCodeProcess(child, &code);
        CloseHandle(child); child = nullptr; stopped = true; controls(false);
        appearance::setCores(window,-1,nullptr);text(ID_CORE_STATUS,L"控制器已断开。");
        if (closing && code == 0) { DestroyWindow(window); return; }
        state.rpm = state.temp = -1;
        text(ID_RPM, L"— RPM"); text(ID_TEMP, L"— °C"); text(ID_MODE, L"已断开");text(ID_LIVE,L"已断开");
        text(ID_WATTS,L"— W"); text(ID_WSTATUS,L"控制器已断开。");
        text(ID_STATUS, code == 3 ? L"另一个窗口正在使用风扇控制器。" :
             L"控制进程已退出，请关闭并重新打开应用。");
        appearance::setReadings(window,0,-1,-1);
        KillTimer(window, 1);
    }
}
constexpr UINT trayMessage=WM_APP+2;
static void trayIcon(HWND hwnd,bool add) {
    NOTIFYICONDATAW icon{};
    icon.cbSize=sizeof(icon); icon.hWnd=hwnd; icon.uID=1;
    if (!add) { Shell_NotifyIconW(NIM_DELETE,&icon); trayReady=false; return; }
    lastTrayAttempt=GetTickCount64();
    icon.uFlags=NIF_ICON|NIF_TIP|NIF_MESSAGE|NIF_SHOWTIP;
    icon.uCallbackMessage=trayMessage;
    icon.hIcon=LoadIconW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(ID_ICON));
    lstrcpyW(icon.szTip,L"FNPH1 设备控制台");
    trayReady=Shell_NotifyIconW(NIM_ADD,&icon)!=FALSE;
    if (trayReady) { icon.uVersion=NOTIFYICON_VERSION_4; Shell_NotifyIconW(NIM_SETVERSION,&icon); }
}
static void openConsole(HWND hwnd) {
    ShowWindow(hwnd,SW_RESTORE);
    SetForegroundWindow(GetLastActivePopup(hwnd));
}
static void exitConsole(HWND hwnd) {
    if (!child || stopped) DestroyWindow(hwnd);
    else if (!closing) { closing=true; request(Close); }
}
static void trayMenu(HWND hwnd,POINT pt) {
    HMENU menu=CreatePopupMenu();
    if (!menu) return;
    AppendMenuW(menu,MF_STRING,ID_TRAY_OPEN,L"打开控制台");
    AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
    AppendMenuW(menu,MF_STRING,ID_TRAY_EXIT,L"退出并恢复系统");
    SetForegroundWindow(hwnd);
    UINT id=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_RIGHTBUTTON,pt.x,pt.y,0,hwnd,nullptr);
    DestroyMenu(menu);
    PostMessageW(hwnd,WM_NULL,0,0);
    if (id) PostMessageW(hwnd,WM_COMMAND,id,0);
}
static INT_PTR CALLBACK onDialog(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (taskbarCreated && msg==taskbarCreated) { trayIcon(hwnd,true); return TRUE; }
    switch (msg) {
    case WM_INITDIALOG: {
        window = hwnd;
        taskbarCreated=RegisterWindowMessageW(L"TaskbarCreated");
        if (taskbarCreated) ChangeWindowMessageFilterEx(hwnd,taskbarCreated,MSGFLT_ALLOW,nullptr);
        ChangeWindowMessageFilterEx(hwnd,trayMessage,MSGFLT_ALLOW,nullptr);
        trayIcon(hwnd,true);
        HMENU menu=GetSystemMenu(hwnd,FALSE);
        AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
        AppendMenuW(menu,MF_STRING,0x1f00,L"退出并恢复系统");
        state.rpm = state.temp = state.power.mw = -1;
        appearance::init(hwnd);
        SendDlgItemMessageW(hwnd,ID_WSLIDER,TBM_SETRANGE,TRUE,MAKELPARAM(MIN_WATTS,MAX_WATTS));
        SendDlgItemMessageW(hwnd,ID_WSLIDER,TBM_SETPOS,TRUE,25);
        SendDlgItemMessageW(hwnd, ID_SLIDER, TBM_SETRANGE, TRUE, MAKELPARAM(MIN_DUTY,100));
        SendDlgItemMessageW(hwnd, ID_SLIDER, TBM_SETPOS, TRUE, 65);
        controls(false);
        PostMessageW(hwnd, WM_APP + 1, 0, 0);
        return TRUE;
    }
    case WM_APP + 1:
        preferences::firstRunShortcut();
        if (startController()) SetTimer(hwnd, 1, 100, nullptr);
        else { stopped = true; text(ID_LIVE,L"已断开");text(ID_MODE,L"已断开"); text(ID_STATUS,L"无法启动控制进程，请重新打开应用。"); }
        return TRUE;
    case WM_TIMER:
        if(wp==appearance::rotorTimerId)appearance::animateRotor(hwnd);
        else if(wp==1){
            if (!trayReady && GetTickCount64()-lastTrayAttempt>=3000) trayIcon(hwnd,true);
            poll();
        }
        return TRUE;
    case WM_HSCROLL: {
        wchar_t buf[16];
        bool watts = reinterpret_cast<HWND>(lp) == GetDlgItem(hwnd,ID_WSLIDER);
        int id = watts?ID_WSLIDER:ID_SLIDER;
        int value = static_cast<int>(SendDlgItemMessageW(hwnd,id,TBM_GETPOS,0,0));
        wsprintfW(buf,watts?L"%d W":L"%d%%",value);
        text(watts?ID_TGT:ID_PERCENT,buf);
        InvalidateRect(GetDlgItem(hwnd,id),nullptr,FALSE);
        return TRUE;
    }
    case WM_COMMAND: {
        int id = LOWORD(wp);
        if(id==ID_TRAY_OPEN){openConsole(hwnd);return TRUE;}
        if(id==ID_TRAY_EXIT){exitConsole(hwnd);return TRUE;}
        if(id==ID_PREFS){if(!closing)appearance::showSettings(hwnd);return TRUE;}
        if (id==IDCANCEL) {PostMessageW(hwnd,WM_CLOSE,0,0);return TRUE;}
        if(id>=ID_MODE_SOFTWARE && id<=ID_MODE_PL2){
            if(IsWindowEnabled(GetDlgItem(hwnd,id)) && id!=ID_MODE_SOFTWARE+shownMode)
                request(ModeBase+id-ID_MODE_SOFTWARE);
            return TRUE;
        }
        if (pending || closing || stopped || !IsWindowEnabled(GetDlgItem(hwnd,id))) return FALSE;
        if(id==ID_SAVED_GAMES){showSavedGames(hwnd,{submitRule,ruleResult});return TRUE;}
        if(id==ID_GAME_PICK){
            GameChoice choice=gameChoice;
            if(chooseGame(hwnd,child?GetProcessId(child):0,choice) &&
               (!sameGame(choice.id,state.game.id) || !state.game.alive)){
                gameChoice=choice;
                SetDlgItemTextW(hwnd,ID_GAME_PICK,gameChoice.name);
                request(GameSelect);
            }
            return TRUE;
        }
        if(id==ID_GAME_P || id==ID_GAME_E || id==ID_GAME_RESTORE){
            request(GameChange+(id==ID_GAME_P?GameP:id==ID_GAME_E?GameE:GameFree));return TRUE;
        }
        if(id>=ID_CORE_DEFAULT && id<=ID_CORE_EFFICIENCY_ONLY){
            request(CoreBase+id-ID_CORE_DEFAULT);
            return TRUE;
        }
        switch(id) {
        case ID_APPLY: request(static_cast<int>(SendDlgItemMessageW(hwnd,ID_SLIDER,TBM_GETPOS,0,0)));return TRUE;
        case ID_WAPPLY: request(PowerBase+static_cast<int>(SendDlgItemMessageW(hwnd,ID_WSLIDER,TBM_GETPOS,0,0)));return TRUE;
        case ID_AUTO: request(Release);return TRUE;
        case ID_WAUTO: request(PowerBase);return TRUE;
        }
    }
        return FALSE;
    case WM_CORE_STATE: {
        LONG_PTR value=wp ? static_cast<LONG_PTR>(state.power.coreError) :
            (pending || closing ? -2 : (stopped || !state.power.hybrid || FAILED(state.sensorError) ? -1 : state.power.core));
        SetWindowLongPtrW(hwnd,DWLP_MSGRESULT,value);
        return TRUE;
    }
    case WM_CORE_SET:
        if (!pending && !closing && !stopped && state.power.hybrid && SUCCEEDED(state.sensorError) && wp<=EfficiencyOnly)
            request(CoreBase+static_cast<int>(wp));
        return TRUE;
    case trayMessage:
        switch (LOWORD(lp)) {
        case NIN_SELECT: case NIN_KEYSELECT: case WM_LBUTTONUP: case WM_LBUTTONDBLCLK:
            openConsole(hwnd); break;
        case WM_CONTEXTMENU: case WM_RBUTTONUP: {
            POINT pt{}; GetCursorPos(&pt); trayMenu(hwnd,pt); break;
        }}
        return TRUE;
    case WM_SYSCOMMAND:
        if ((wp&0xfff0)==0x1f00) { exitConsole(hwnd); return TRUE; }
        return FALSE;
    case WM_CLOSE:
        if (!trayReady) trayIcon(hwnd,true);
        ShowWindow(hwnd,trayReady ? SW_HIDE : SW_MINIMIZE);
        return TRUE;
    case WM_POWERBROADCAST:
        if (!closing && child && (wp==PBT_APMSUSPEND || wp==PBT_APMRESUMEAUTOMATIC))
            request(wp==PBT_APMSUSPEND ? SleepRelease : Wake);
        return TRUE;
    case WM_ENDSESSION:
        if (wp && child) { request(Close); WaitForSingleObject(child, 1200); }
        return TRUE;
    case WM_ERASEBKGND: appearance::background(hwnd,reinterpret_cast<HDC>(wp));return TRUE;
    case WM_PAINT: {
        PAINTSTRUCT ps;HDC dc=BeginPaint(hwnd,&ps);appearance::background(hwnd,dc);EndPaint(hwnd,&ps);return TRUE;
    }
    case WM_CTLCOLORSTATIC:
        return reinterpret_cast<INT_PTR>(appearance::label(reinterpret_cast<HDC>(wp),GetDlgCtrlID(reinterpret_cast<HWND>(lp))));
    case WM_DRAWITEM: {
        const auto& it=*reinterpret_cast<DRAWITEMSTRUCT*>(lp);
        if (wp==ID_GRAPH || wp==ID_WGRAPH) {
            appearance::chart(it,wp==ID_GRAPH?history:wattsHistory,historyPos,historyUsed,state.power.target);
            return TRUE;
        }
        return appearance::control(it);
    }
    case WM_DESTROY:
        appearance::setReadings(hwnd,0,-1,-1);
        KillTimer(hwnd,1);
        if (commands) CloseHandle(commands);
        if (updates) CloseHandle(updates);
        if (child) CloseHandle(child);
        trayIcon(hwnd,false);
        appearance::finish();
        PostQuitMessage(0);
        return TRUE;
    }
    return FALSE;
}
extern "C" void entry() {
    int argc=0;
    LPWSTR* argv=CommandLineToArgvW(GetCommandLineW(),&argc);
    const wchar_t* arg=argv && argc==2 ? argv[1] : L"";
    loginLaunch=lstrcmpW(arg,L"--login")==0;
    bool workerLogin=lstrcmpW(arg,L"--controller-login")==0;
    bool worker=workerLogin || lstrcmpW(arg,L"--controller")==0;
    if (argv) LocalFree(argv);
    if (worker) ExitProcess(controller(workerLogin));
    HANDLE single = CreateMutexW(nullptr, FALSE, L"Local\\FNPH1.Fan.Window.1");
    if (single && GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND prior = FindWindowW(L"#32770", L"FNPH1 设备控制台");
        if (prior && !loginLaunch) { ShowWindow(prior, SW_RESTORE); SetForegroundWindow(prior); }
        ExitProcess(0);
    }
    INITCOMMONCONTROLSEX icc = { sizeof(icc), ICC_BAR_CLASSES };
    InitCommonControlsEx(&icc);
    HWND hwnd=CreateDialogParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(IDD_MAIN),nullptr,onDialog,0);
    int res=hwnd ? 0 : -1;
    if (hwnd) {
        if (!loginLaunch || !trayReady) ShowWindow(hwnd,loginLaunch ? SW_SHOWMINNOACTIVE : SW_SHOWNORMAL);
        MSG msg;
        while (GetMessageW(&msg,nullptr,0,0)>0) {
            if (!IsDialogMessageW(hwnd,&msg)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
        }
    }
    if (single) CloseHandle(single);
    ExitProcess(res < 0 ? 1 : 0);
}
