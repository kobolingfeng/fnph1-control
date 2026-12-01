#include "appearance.h"
#include "rotor.h"
#include "core_art.h"
#include "preferences.h"
#include "ui.h"
#include <commctrl.h>
#include <dwmapi.h>

namespace appearance {
constexpr COLORREF canvas=RGB(17,20,23),panel=RGB(30,34,37),hero=RGB(35,39,42),
    edge=RGB(64,69,72),muted=RGB(173,181,183),white=RGB(244,243,237),orange=RGB(255,111,61),
    green=RGB(149,216,172),dim=RGB(120,129,132),inset=RGB(23,27,30);
constexpr int width=960,height=766;
enum Face {Body,Small,Mono,Section,Brand,Rpm,Watts,Temp,Target,Unit,Action,FaceCount};
static HFONT fonts[FaceCount];
static HBRUSH panelBrush,heroBrush,canvasBrush;
static RotorImage rotor;
static int measuredRpm,packageMw=-1,cpuCelsius=-1;
static bool effects;
static double flow,heatPhase;
static CoreActivity coreActivity;
static int homeCore=-1, groupLoad[2]={-1,-1};
static double corePhase[2],coreLevels[CoreActivity::capacity];
static CoreArt coreArt;
static int highlightedGame;
static ULONGLONG lastGaugeFrame;
static double turns,visualRpm;
static UINT_PTR frameTimer;
static LARGE_INTEGER frequency,previousFrame;
static int scale=96,mode=-1;
static HWND hovered;
static int px(int n){return MulDiv(n,scale,96);}
static RECT box(int x,int y,int w,int h){return {px(x),px(y),px(x+w),px(y+h)};}
static void fill(HDC dc,RECT r,COLORREF c){
    SetDCBrushColor(dc,c);FillRect(dc,&r,(HBRUSH)GetStockObject(DC_BRUSH));
}
static void line(HDC dc,int x,int y,int u,int v,COLORREF c,int thick=1){
    HPEN pen=CreatePen(PS_SOLID,px(thick),c);auto old=SelectObject(dc,pen);
    MoveToEx(dc,px(x),px(y),nullptr);LineTo(dc,px(u),px(v));SelectObject(dc,old);DeleteObject(pen);
}
static void shape(HDC dc,const POINT* points,int n,COLORREF bg,COLORREF border){
    POINT pts[12];for(int i=0;i<n;++i)pts[i]={px(points[i].x),px(points[i].y)};
    auto p=SelectObject(dc,GetStockObject(DC_PEN)),b=SelectObject(dc,GetStockObject(DC_BRUSH));
    SetDCPenColor(dc,border);SetDCBrushColor(dc,bg);Polygon(dc,pts,n);
    SelectObject(dc,p);SelectObject(dc,b);
}
static void plate(HDC dc,int x,int y,int w,int h,int cut,COLORREF bg,COLORREF border){
    POINT pts[]={{x,y},{x+w-1-cut,y},{x+w-1,y+cut},{x+w-1,y+h-1},{x,y+h-1}};
    shape(dc,pts,5,bg,border);
}
static void words(HDC dc,const wchar_t* s,RECT r,Face f,COLORREF c,UINT flags=DT_LEFT|DT_VCENTER,int length=-1){
    auto old=SelectObject(dc,fonts[f]);SetBkMode(dc,TRANSPARENT);SetTextColor(dc,c);
    DrawTextW(dc,s,length,&r,flags|DT_SINGLELINE|DT_NOPREFIX);SelectObject(dc,old);
}
static void circle(HDC dc,int x,int y,int radius,COLORREF color){
    auto b=SelectObject(dc,GetStockObject(DC_BRUSH)),p=SelectObject(dc,GetStockObject(NULL_PEN));
    SetDCBrushColor(dc,color);Ellipse(dc,px(x-radius),px(y-radius),px(x+radius)+1,px(y+radius)+1);
    SelectObject(dc,p);SelectObject(dc,b);
}
static HFONT face(int size,int weight,const wchar_t* name,bool italic=false){
    return CreateFontW(-px(size),0,0,0,weight,italic,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,name);
}
enum Symbol {Bolt,Fan};
static void symbol(HDC dc,int x,int y,Symbol kind,COLORREF c){
    if(kind==Bolt){
        POINT p[]={{x+11,y},{x+3,y+10},{x+9,y+10},{x+6,y+18},{x+16,y+6},{x+10,y+6}};
        shape(dc,p,6,c,c);
    }else{
        circle(dc,x+9,y+9,2,c);
        POINT a[]={{x+8,y+6},{x+4,y+5},{x+6,y+1},{x+11,y+1},{x+11,y+4}};
        POINT b[]={{x+12,y+8},{x+16,y+5},{x+18,y+9},{x+15,y+14},{x+12,y+13}};
        POINT d[]={{x+9,y+12},{x+10,y+17},{x+5,y+17},{x+2,y+13},{x+5,y+11}};
        shape(dc,a,5,c,c);shape(dc,b,5,c,c);shape(dc,d,5,c,c);
    }
}
void background(HWND w,HDC dc){
    RECT r;GetClientRect(w,&r);fill(dc,r,canvas);
    // Manufacturer mark and model sit on the same rail as the live connection state.
    POINT brand[]={{24,14},{58,14},{63,19},{63,51},{29,51},{24,46}};shape(dc,brand,6,orange,orange);
    POINT letter[]={{31,43},{42,22},{55,22},{52,28},{45,28},{43,32},{50,32},{47,37},{40,37},{37,43}};
    shape(dc,letter,9,canvas,canvas);
    words(dc,L"FEVM",box(75,5,80,17),Mono,muted);
    words(dc,L"FNPH1",box(72,19,128,36),Brand,white);
    line(dc,194,23,194,48,edge);words(dc,L"性能调校",box(211,19,164,35),Section,white);
    line(dc,24,64,936,64,edge);fill(dc,box(24,63,72,2),orange);
    plate(dc,24,79,577,237,16,hero,edge);
    plate(dc,615,79,321,141,13,panel,edge);plate(dc,615,232,321,84,13,panel,edge);
    plate(dc,24,331,449,224,13,panel,edge);plate(dc,487,331,449,224,13,panel,edge);
    plate(dc,24,569,912,178,13,panel,edge);
    fill(dc,box(47,587,3,16),orange);
    words(dc,L"核心调度",box(59,579,130,32),Section,white);
    line(dc,552,584,552,732,edge);
    line(dc,47,658,524,658,edge);
    words(dc,L"游戏核心限定",box(47,666,128,25),Body,white);
    fill(dc,box(46,103,3,14),orange);
    words(dc,L"散热风扇",box(59,96,130,26),Section,white);
    words(dc,L"转速趋势",box(47,222,120,18),Small,muted);
    words(dc,L"−60 s",box(47,282,70,16),Mono,dim);
    words(dc,L"现在",box(245,282,60,16),Small,dim,DT_RIGHT|DT_VCENTER);
    symbol(dc,637,96,Bolt,orange);words(dc,L"CPU 封装功耗",box(665,88,182,32),Body,white);
    words(dc,L"60 s",box(841,95,72,19),Mono,dim,DT_RIGHT|DT_VCENTER);

    words(dc,L"CPU 温度",box(710,251,90,45),Body,white);
    for(int n=0;n<2;++n){
        int x=n?511:48;plate(dc,x,349,32,32,5,inset,edge);symbol(dc,x+6,356,n?Fan:Bolt,n?white:orange);
        words(dc,n?L"风扇调速":L"处理器功耗",box(x+43,345,181,39),Section,white);
        line(dc,x,390,x+400,390,edge);
        words(dc,n?L"30%":L"10 W",box(x,453,90,15),Mono,muted);
        words(dc,n?L"100%":L"50 W",box(x+320,453,80,15),Mono,muted,DT_RIGHT|DT_VCENTER);
    }
}
static void focus(HDC dc,RECT r){
    InflateRect(&r,-px(3),-px(3));FrameRect(dc,&r,(HBRUSH)GetStockObject(WHITE_BRUSH));
}
static LRESULT CALLBACK interact(HWND w,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR slider){
    switch(msg){
    case WM_MOUSEMOVE:
        if(hovered!=w){
            HWND old=hovered;hovered=w;if(old)InvalidateRect(old,nullptr,FALSE);
            TRACKMOUSEEVENT event={sizeof(event),TME_LEAVE,w,0};TrackMouseEvent(&event);
            InvalidateRect(w,nullptr,FALSE);
        }break;
    case WM_MOUSELEAVE:
        if(hovered==w)hovered=nullptr;
        InvalidateRect(w,nullptr,FALSE);break;
    case WM_SETCURSOR:
        if(IsWindowEnabled(w)){SetCursor(LoadCursorW(nullptr,IDC_HAND));return TRUE;}break;
    case WM_SETFOCUS:case WM_KILLFOCUS:case WM_ENABLE:
        InvalidateRect(w,nullptr,FALSE);break;
    case WM_ERASEBKGND:if(slider)return TRUE;break;
    case WM_PAINT:case WM_PRINTCLIENT:
        if(slider){
            PAINTSTRUCT ps{};HDC dc=msg==WM_PAINT?BeginPaint(w,&ps):reinterpret_cast<HDC>(wp);
            RECT r,t,ch;GetClientRect(w,&r);fill(dc,r,panel);
            SendMessageW(w,TBM_GETTHUMBRECT,0,reinterpret_cast<LPARAM>(&t));
            SendMessageW(w,TBM_GETCHANNELRECT,0,reinterpret_cast<LPARAM>(&ch));
            int knob=(t.left+t.right)/2,y=r.bottom/2;
            bool enabled=IsWindowEnabled(w)!=FALSE;
            COLORREF lit=enabled?(GetDlgCtrlID(w)==ID_WSLIDER?orange:white):dim;
            RECT track={ch.left,y-px(2),ch.right,y+px(2)};fill(dc,track,edge);
            RECT active=track;active.right=knob;fill(dc,active,lit);
            for(int i=1;i<10;++i){
                int x=ch.left+MulDiv(i,ch.right-ch.left,10);RECT tick={x,y-px(2),x+px(1),y+px(2)};
                fill(dc,tick,panel);
            }
            RECT rim={knob-px(5),y-px(8),knob+px(5),y+px(8)};
            fill(dc,rim,hovered==w?RGB(255,180,137):lit);
            RECT notch={knob-px(1),y-px(4),knob+px(1),y+px(4)};fill(dc,notch,panel);
            if(GetFocus()==w&&!(SendMessageW(w,WM_QUERYUISTATE,0,0)&UISF_HIDEFOCUS))focus(dc,r);
            if(msg==WM_PAINT)EndPaint(w,&ps);
            return 0;
        }break;
    }
    return DefSubclassProc(w,msg,wp,lp);
}
enum Kind {Label,Metric,Chart,Button,Slider};
struct Placement {int id,x,y,w,h;Kind kind;const wchar_t* caption;};
static const Placement items[]={
    {ID_PREFS,850,18,86,32,Button,L"设置"},
    {ID_LIVE,736,17,108,33,Metric,L"正在连接"},
    {ID_WHINT,418,19,304,30,Label,L"正在检测功耗接口…"},
    {ID_RPM,45,123,284,72,Metric,L"— RPM"},
    {ID_MODE,47,192,250,24,Metric,L"正在连接"},
    {ID_ROTOR,337,86,251,223,Metric,L"实时风扇动画"},
    {ID_GRAPH,47,244,260,35,Chart,L"风扇转速趋势"},
    {ID_CHIP,772,115,143,57,Metric,L"CPU 功耗芯片"},
    {ID_SINK,634,244,71,59,Metric,L"温度散热片"},
    {ID_WATTS,636,116,136,56,Metric,L"— W"},
    {ID_WGRAPH,638,173,272,36,Chart,L"封装功耗趋势"},
    {ID_TEMP,787,245,125,53,Metric,L"— °C"},
    {ID_TGT,316,345,132,40,Metric,L"25 W"},
    {ID_MODE_PL1,48,399,131,28,Button,L"持续 PL1"},
    {ID_MODE_PL2,182,399,131,28,Button,L"短时 PL2"},
    {ID_MODE_SOFTWARE,316,399,132,28,Button,L"免驱调频"},
    {ID_WSLIDER,45,428,406,26,Slider,L"处理器功耗目标（瓦）"},
    {ID_WAPPLY,48,477,237,36,Button,L"应用功耗"},
    {ID_WAUTO,293,477,155,36,Button,L"恢复系统"},
    {ID_WSTATUS,48,521,403,27,Label,L"正在读取功耗…"},
    {ID_PERCENT,777,345,134,40,Metric,L"65%"},
    {ID_FHINT,511,399,400,28,Metric,L"手动占空比"},
    {ID_SLIDER,508,428,406,26,Slider,L"风扇目标占空比"},
    {ID_APPLY,511,477,237,36,Button,L"应用转速"},
    {ID_AUTO,756,477,155,36,Button,L"恢复自动"},
    {ID_STATUS,511,521,402,27,Label,L"正在连接风扇…"},
    {ID_CORE_DEFAULT,47,617,93,32,Button,L"跟随系统"},
    {ID_CORE_PERFORMANCE,143,617,93,32,Button,L"优先性能核"},
    {ID_CORE_EFFICIENCY,239,617,93,32,Button,L"优先能效核"},
    {ID_CORE_PERFORMANCE_ONLY,335,617,93,32,Button,L"仅性能核"},
    {ID_CORE_EFFICIENCY_ONLY,431,617,93,32,Button,L"仅能效核"},
    {ID_CORE_STATUS,165,584,360,23,Label,L"正在读取调度策略…"},
    {ID_CORE_GRAPH,567,581,349,156,Metric,L"性能核与能效核实时占用率"},
    {ID_GAME_PICK,47,699,190,33,Button,L"选择运行中的游戏"},
    {ID_GAME_P,243,699,85,33,Button,L"只跑大核"},
    {ID_GAME_E,332,699,85,33,Button,L"只跑小核"},
    {ID_GAME_RESTORE,421,699,103,33,Button,L"恢复并忘记"},
    {ID_GAME_STATUS,157,667,249,23,Label,L"请选择游戏进程"},
    {ID_SAVED_GAMES,411,664,113,28,Button,L"已记住的游戏"}
};
void init(HWND w){
    effects=preferences::animations();
    QueryPerformanceFrequency(&frequency);
    MONITORINFO mi={sizeof(mi),{}, {},0};GetMonitorInfoW(MonitorFromWindow(w,MONITOR_DEFAULTTONEAREST),&mi);
    scale=GetDpiForWindow(w);
    RECT border={};AdjustWindowRectExForDpi(&border,GetWindowLongW(w,GWL_STYLE),FALSE,GetWindowLongW(w,GWL_EXSTYLE),scale);
    int bx=border.right-border.left,by=border.bottom-border.top;
    int availableW=mi.rcWork.right-mi.rcWork.left,availableH=mi.rcWork.bottom-mi.rcWork.top;
    if(px(width)+bx>availableW)scale=(availableW-bx)*96/width;
    if(px(height)+by>availableH)scale=(availableH-by)*96/height;
    int ww=px(width)+bx,hh=px(height)+by;
    SetWindowPos(w,nullptr,mi.rcWork.left+(availableW-ww)/2,mi.rcWork.top+(availableH-hh)/2,ww,hh,SWP_NOZORDER|SWP_NOACTIVATE);
    BOOL dark=TRUE;DwmSetWindowAttribute(w,20,&dark,sizeof(dark));
    COLORREF title=canvas;DwmSetWindowAttribute(w,35,&title,sizeof(title));DwmSetWindowAttribute(w,34,&edge,sizeof(edge));
    panelBrush=CreateSolidBrush(panel);heroBrush=CreateSolidBrush(hero);canvasBrush=CreateSolidBrush(canvas);
    const wchar_t* ui=L"Microsoft YaHei UI",*din=L"Bahnschrift";
    fonts[Body]=face(16,FW_SEMIBOLD,ui);fonts[Small]=face(13,FW_NORMAL,ui);
    fonts[Mono]=face(13,FW_NORMAL,L"Consolas");fonts[Section]=face(21,FW_BOLD,ui);
    fonts[Brand]=face(36,FW_BOLD,din,true);fonts[Rpm]=face(71,FW_SEMIBOLD,din);
    fonts[Watts]=face(51,FW_SEMIBOLD,din);fonts[Temp]=face(41,FW_SEMIBOLD,din);
    fonts[Target]=face(32,FW_SEMIBOLD,din);fonts[Unit]=face(17,FW_NORMAL,din);
    fonts[Action]=face(15,FW_BOLD,ui);
    for(const auto& a:items){
        bool button=a.kind==Button,slider=a.kind==Slider;
        LPCWSTR cls=slider?TRACKBAR_CLASSW:button?L"Button":L"Static";
        DWORD style=WS_CHILD|WS_VISIBLE|WS_GROUP;
        if(button)style=WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_OWNERDRAW;
        else if(slider)style=WS_CHILD|WS_VISIBLE|WS_TABSTOP|TBS_HORZ|TBS_NOTICKS;
        else if(a.kind==Label)style|=SS_CENTERIMAGE|(a.id==ID_WHINT?SS_RIGHT:SS_LEFT);
        else style|=SS_OWNERDRAW;
        HWND control=CreateWindowExW(0,cls,a.caption,style,px(a.x),px(a.y),px(a.x+a.w)-px(a.x),
                                     px(a.y+a.h)-px(a.y),w,(HMENU)(INT_PTR)a.id,GetModuleHandleW(nullptr),nullptr);
        SendMessageW(control,WM_SETFONT,(WPARAM)fonts[Small],FALSE);
        if(button||slider)SetWindowSubclass(control,interact,1,slider);
    }
    auto icon=LoadIconW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(ID_ICON));
    SendMessageW(w,WM_SETICON,ICON_SMALL,(LPARAM)icon);SendMessageW(w,WM_SETICON,ICON_BIG,(LPARAM)icon);
}
// Keep the FNPH1's common 2500–3600 RPM band visually distinct on a desktop display.
// Interpolate continuously so that a small tachometer change cannot jump between presets.
static double animationSpeed(int rpm){
    constexpr struct {int measured,visual;} curve[]={
        {0,0},{1600,8},{2200,14},{2500,23},{2800,39},
        {3200,83},{3600,128},{4400,162},{6000,184}
    };
    for(unsigned i=1;i<ARRAYSIZE(curve);++i){
        if(rpm<=curve[i].measured){
            const auto& a=curve[i-1];const auto& b=curve[i];
            return a.visual+(rpm-a.measured)*double(b.visual-a.visual)/(b.measured-a.measured);
        }
    }
    return 184.0+18.0*(rpm-6000)/(rpm-6000+2200);
}
// Sample the tachometer at its own cadence. The animation clock never accesses hardware.
void setReadings(HWND w,int rpm,int mw,int temp){
    if(mw!=packageMw){packageMw=mw;InvalidateRect(GetDlgItem(w,ID_CHIP),nullptr,FALSE);}
    if(temp!=cpuCelsius){cpuCelsius=temp;InvalidateRect(GetDlgItem(w,ID_SINK),nullptr,FALSE);}
    if(rpm<=0 && measuredRpm>0){
        visualRpm=0;
        InvalidateRect(GetDlgItem(w,ID_ROTOR),nullptr,FALSE);
    }
    measuredRpm=rpm>0?rpm:0;
    bool active=effects && (measuredRpm>0||packageMw>0||cpuCelsius>0||groupLoad[0]>0||groupLoad[1]>0) && IsWindowVisible(w) && !IsIconic(w);
    if(active && !frameTimer && frequency.QuadPart){
        QueryPerformanceCounter(&previousFrame);visualRpm=animationSpeed(measuredRpm);
        frameTimer=SetTimer(w,rotorTimerId,15,nullptr);
    }else if(!active && frameTimer){
        KillTimer(w,frameTimer);frameTimer=0;
    }
}
void animateRotor(HWND w){
    if(!frameTimer)return;
    if(!IsWindowVisible(w)||IsIconic(w)){setReadings(w,measuredRpm,packageMw,cpuCelsius);return;}
    LARGE_INTEGER now;QueryPerformanceCounter(&now);
    double dt=static_cast<double>(now.QuadPart-previousFrame.QuadPart)/frequency.QuadPart;
    previousFrame=now;
    if(dt<=0 || dt>0.25)return;
    if(measuredRpm>0){
        double previous=visualRpm;
        visualRpm+=(animationSpeed(measuredRpm)-visualRpm)*dt/(0.14+dt);
        turns+=(previous+visualRpm)*0.5*dt/60.0;
        turns-=static_cast<unsigned>(turns);
        InvalidateRect(GetDlgItem(w,ID_ROTOR),nullptr,FALSE);
    }
    if(packageMw>0){flow+=dt*(0.45+(packageMw>60000?60000:packageMw)/24000.0);flow-=static_cast<unsigned>(flow);}
    if(cpuCelsius>0){heatPhase+=dt*(0.35+cpuCelsius/115.0);heatPhase-=static_cast<unsigned>(heatPhase);}
    for(int i=0;i<2;++i)if(groupLoad[i]>0){
        corePhase[i]+=dt*(0.45+groupLoad[i]/52.0);
        corePhase[i]-=static_cast<unsigned>(corePhase[i]);
    }
    for(int n=0;n<coreActivity.total;++n){
        int target=coreActivity.busy[n];if(target<=100)coreLevels[n]+=(target-coreLevels[n])*dt/(0.19+dt);
    }
    ULONGLONG ms=GetTickCount64();
    if(ms-lastGaugeFrame>=32){
        lastGaugeFrame=ms;
        if(packageMw>0)InvalidateRect(GetDlgItem(w,ID_CHIP),nullptr,FALSE);
        if(cpuCelsius>0)InvalidateRect(GetDlgItem(w,ID_SINK),nullptr,FALSE);
        if(groupLoad[0]>0 || groupLoad[1]>0)InvalidateRect(GetDlgItem(w,ID_CORE_GRAPH),nullptr,FALSE);
    }
}
// Small instrument faces share an off-screen surface. The timer redraws only their rectangles.
static HDC gaugeDC;
static HBITMAP gaugeBitmap;
static HGDIOBJ oldGaugeBitmap;
void setCores(HWND w,int value,const CoreActivity* sample){
    if(homeCore!=value){
        homeCore=value;
        for(int id=ID_CORE_DEFAULT;id<=ID_CORE_EFFICIENCY_ONLY;++id)InvalidateRect(GetDlgItem(w,id),nullptr,FALSE);
    }
    if(!sample && !coreActivity.total)return;
    coreActivity=sample?*sample:CoreActivity{};
    if(!effects)for(int n=0;n<coreActivity.total;++n)coreLevels[n]=coreActivity.busy[n]<=100?coreActivity.busy[n]:0;
    for(int row=0;row<2;++row){
        int first=row?coreActivity.performance:0,end=row?coreActivity.total:coreActivity.performance;
        int sum=0,valid=0;
        for(int i=first;i<end;++i)if(coreActivity.busy[i]!=CoreActivity::unknown){sum+=coreActivity.busy[i];++valid;}
        groupLoad[row]=valid && valid==end-first?(sum+valid/2)/valid:-1;
    }
    InvalidateRect(GetDlgItem(w,ID_CORE_GRAPH),nullptr,FALSE);
}
static void coreGraph(HDC dc){
    coreArt.draw(dc,box(0,24,348,107),coreActivity,coreLevels,corePhase,effects);
    for(int row=0;row<2;++row){
        int first=row?coreActivity.performance:0,count=row?coreActivity.total-first:coreActivity.performance;
        int x=row?180:3;
        COLORREF tint=row?RGB(104,220,183):RGB(255,144,84);
        wchar_t caption[32],value[16];
        wsprintfW(caption,L"%s ×%d",row?L"能效核":L"性能核",count);
        if(groupLoad[row]>=0)wsprintfW(value,L"%d%%",groupLoad[row]);else lstrcpyW(value,L"—");
        words(dc,caption,box(x,0,105,22),Small,tint);
        words(dc,value,box(x+107,0,54,22),Mono,white,DT_RIGHT|DT_VCENTER);
        for(int n=0;n<count;++n){
            int left=x+161*n/count,width=161*(n+1)/count-161*n/count-2;
            int busy=coreActivity.busy[first+n];
            fill(dc,box(left,139,width,8),inset);
            if(busy<=100 && busy>0)fill(dc,box(left,139,(width*busy+99)/100,8),tint);
        }
    }
}
static COLORREF tint(COLORREF base,COLORREF lit,double level){
    return RGB(GetRValue(base)+(GetRValue(lit)-GetRValue(base))*level,
               GetGValue(base)+(GetGValue(lit)-GetGValue(base))*level,
               GetBValue(base)+(GetBValue(lit)-GetBValue(base))*level);
}
static POINT tracePoint(int start,int a,int b,int c,int y,int yy,double phase){
    // Sample the outer pad, diagonal bend and chip pin as one continuous route.
    double x=c+(start-c)*phase;
    int sign=start>c?1:-1;
    double t=(x-b)*sign<0?1:(x-a)*sign>0?0:(x-a)/(b-a);
    return {static_cast<LONG>(x+.5),static_cast<LONG>(y+(yy-y)*t+.5)};
}
static POINT plumePoint(int lane,double t,double drift){
    double bend=t*(1-t)*(2*t-1)*56;
    return {static_cast<LONG>(16+lane*15+bend+drift*t+.5),static_cast<LONG>(25-t*22+.5)};
}
static void instrument(const DRAWITEMSTRUCT& item){
    HDC out=item.hDC;RECT r=item.rcItem;
    if(!gaugeDC){
        gaugeDC=CreateCompatibleDC(out);gaugeBitmap=CreateCompatibleBitmap(out,px(350)+1,px(156)+1);
        if(gaugeDC&&gaugeBitmap)oldGaugeBitmap=SelectObject(gaugeDC,gaugeBitmap);
    }
    HDC dc=oldGaugeBitmap?gaugeDC:out;
    fill(dc,r,panel);
    if(item.CtlID==ID_CORE_GRAPH)coreGraph(dc);
    else if(item.CtlID==ID_CHIP){
        // A die on a routed PCB: the lit traces and core cells follow actual package power.
        int level=packageMw<0?0:MulDiv(packageMw,16,50000);
        if(level>16)level=16;
        if(packageMw>0&&!level)level=1;
        COLORREF board=RGB(53,64,65),copper=RGB(135,79,54);
        for(int i=0;i<4;++i){
            int y=13+i*10,offset=(i==0||i==3)?5:0;
            for(int side=0;side<2;++side){
                int sign=side?1:-1,start=side?91:49;
                int a=start+sign*(9+offset),b=a+sign*6,c=b+sign*(16+i%2*6);
                int yy=y+(i<2?-5:5);
                bool on=level>i*3;
                COLORREF trace=on?copper:board;
                line(dc,start,y,a,y,trace);line(dc,a,y,b,yy,trace);line(dc,b,yy,c,yy,trace);
                circle(dc,c,yy,2,trace);
                if(effects&&on&&packageMw>0){
                    double f=flow+i*0.23+side*0.43;f-=static_cast<int>(f);
                    const COLORREF glow=RGB(255,178,108);
                    POINT head=tracePoint(start,a,b,c,y,yy,f);
                    for(int k=4;k>0;--k){
                        double from=f-.045*k,to=from+.045;
                        if(to<=0)continue;
                        POINT tail=tracePoint(start,a,b,c,y,yy,from<0?0:from);
                        POINT tip=tracePoint(start,a,b,c,y,yy,to);
                        line(dc,tail.x,tail.y,tip.x,tip.y,tint(copper,glow,(5-k)/4.),2);
                    }
                    circle(dc,head.x,head.y,1,RGB(255,223,178));
                }
            }
        }
        plate(dc,49,5,43,48,6,inset,edge);plate(dc,53,9,35,40,4,RGB(63,59,55),RGB(115,94,75));
        for(int i=0;i<16;++i){
            int x=56+(i%4)*7,y=13+(3-i/4)*8;
            COLORREF cell=i<level?RGB(243,132+(i%4)*9,71):RGB(76,73,66);
            fill(dc,box(x,y,5,5),cell);
        }
        for(int i=0;i<5;++i){
            fill(dc,box(55+i*6,2,3,3),board);fill(dc,box(55+i*6,53,3,3),board);
        }
    }else{
        // Heat rises through the fins. Colour and the number of bright fins encode temperature.
        int temp=cpuCelsius;
        COLORREF hot=temp<0?dim:temp>=90?RGB(255,87,65):temp>=70?orange:RGB(113,200,184);
        int lit=temp<0?0:(temp-30)/8+1;if(lit<1&&temp>=0)lit=1;if(lit>7)lit=7;
        if(temp>=0){
            for(int i=0;i<3;++i){
                double phase=effects?heatPhase+i*.32:.45;phase-=static_cast<int>(phase);
                double drift=(i-1)*3+phase*(1-phase)*10;
                for(int k=0;k<11;++k){
                    double t=k/11.,next=(k+1)/11.;
                    double distance=t-phase;if(distance<0)distance=-distance;
                    if(distance>.5)distance=1-distance;
                    double light=(.2+.8/(1+85*distance*distance))*(1-.68*t);
                    POINT a=plumePoint(i,t,drift),b=plumePoint(i,next,drift);
                    line(dc,a.x,a.y,b.x,b.y,tint(panel,hot,light),1);
                }
            }
        }
        for(int i=0;i<7;++i){
            int x=8+i*8,y=29-(i%2);
            POINT face[]={{x,y},{x+5,y-4},{x+5,41},{x,45}};
            shape(dc,face,4,i<lit?RGB(111,119,119):RGB(61,70,72),edge);
            line(dc,x,y,x+5,y-4,i<lit?hot:dim,2);
        }
        POINT base[]={{7,46},{13,41},{66,41},{60,47},{7,47}};
        shape(dc,base,5,RGB(60,70,71),RGB(119,132,133));
        for(int i=0;i<7;++i)fill(dc,box(9+i*8,51,6,2),i<lit?hot:edge);
    }
    if(dc!=out)BitBlt(out,0,0,r.right,r.bottom,dc,0,0,SRCCOPY);
}

void finish(){
    coreArt.close();
    if(gaugeDC&&oldGaugeBitmap)SelectObject(gaugeDC,oldGaugeBitmap);
    if(gaugeDC)DeleteDC(gaugeDC);
    if(gaugeBitmap)DeleteObject(gaugeBitmap);
    for(auto f:fonts)if(f)DeleteObject(f);
    DeleteObject(canvasBrush);DeleteObject(heroBrush);DeleteObject(panelBrush);rotor.close();
}
HBRUSH label(HDC dc,int id){
    bool header=id==ID_WHINT;SetTextColor(dc,muted);SetBkColor(dc,header?canvas:panel);SetBkMode(dc,OPAQUE);
    return header?canvasBrush:panelBrush;
}
void gameMode(HWND w,int value){
    if(highlightedGame==value)return;
    highlightedGame=value;
    for(int id=ID_GAME_P;id<=ID_GAME_E;++id)InvalidateRect(GetDlgItem(w,id),nullptr,FALSE);
}
void selectMode(HWND w,int m){
    mode=m;for(int i=ID_MODE_SOFTWARE;i<=ID_MODE_PL2;++i)InvalidateRect(GetDlgItem(w,i),nullptr,FALSE);
}
static void metric(const DRAWITEMSTRUCT& it,const wchar_t* value){
    int id=it.CtlID;HDC dc=it.hDC;RECT r=it.rcItem;
    if(id==ID_LIVE){
        bool online=lstrcmpW(value,L"监测在线")==0;
        fill(dc,r,canvas);line(dc,0,7,0,26,edge);
        circle(dc,19,16,6,online?RGB(44,68,53):inset);circle(dc,19,16,3,online?green:dim);
        words(dc,value,box(32,0,81,33),Small,online?green:muted);return;
    }
    if(id==ID_MODE){
        fill(dc,r,hero);int len=lstrlenW(value);
        int chipWidth=38+len*12;if(chipWidth>220)chipWidth=220;
        plate(dc,0,1,chipWidth,22,4,RGB(44,49,51),RGB(81,87,87));
        for(int i=0;i<3;++i)fill(dc,box(9+i*4,14-i*2,2,3+i*2),muted);
        words(dc,value,box(26,0,chipWidth-30,24),Small,white);return;
    }
    if(id==ID_FHINT){
        fill(dc,r,panel);words(dc,value,box(0,0,140,28),Body,muted);
        words(dc,L"90 °C 温控保护",box(179,0,221,28),Small,muted,DT_RIGHT|DT_VCENTER);return;
    }
    bool rpm=id==ID_RPM,watts=id==ID_WATTS,temp=id==ID_TEMP,fanTarget=id==ID_PERCENT;
    fill(dc,r,rpm?hero:panel);
    wchar_t digits[24];int n=0;while(value[n]&&value[n]!=L' '&&value[n]!=L'%'&&n<23){digits[n]=value[n];++n;}digits[n]=0;
    const wchar_t* unit=rpm?L"RPM":temp?L"°C":fanTarget?L"%":L"W";
    Face f=rpm?Rpm:watts?Watts:temp?Temp:Target;
    auto old=SelectObject(dc,fonts[f]);SIZE number{},suffix{};GetTextExtentPoint32W(dc,digits,n,&number);
    SelectObject(dc,fonts[Unit]);GetTextExtentPoint32W(dc,unit,lstrlenW(unit),&suffix);
    SelectObject(dc,old);
    int gap=px(rpm?8:5);
    int x=(rpm||watts)?0:r.right-number.cx-gap-suffix.cx;
    COLORREF reading=watts||id==ID_TGT?orange:white;
    if(temp){
        int celsius=0;
        for(int i=0;i<n && digits[i]>=L'0' && digits[i]<=L'9';++i)celsius=celsius*10+digits[i]-L'0';
        if(celsius>=90)reading=RGB(255,105,84);
        else if(celsius>=80)reading=RGB(255,186,114);
    }
    RECT a={x,0,x+number.cx+px(2),r.bottom};words(dc,digits,a,f,reading);
    int unitY=rpm?19:watts?11:temp?8:5;
    RECT b={x+number.cx+gap,px(unitY),r.right+px(1),r.bottom};
    words(dc,unit,b,Unit,watts||id==ID_TGT?orange:muted);
}
static int displayedCore=-1;
bool control(const DRAWITEMSTRUCT& it){
    if(it.CtlID==ID_CHIP||it.CtlID==ID_SINK||it.CtlID==ID_CORE_GRAPH){instrument(it);return true;}
    if(it.CtlID==ID_ROTOR){
        unsigned phase=static_cast<unsigned>(turns*65536.0)&65535;
        // The painted tip sweeps this angle in 100 ms at the current visual speed.
        unsigned sweep=effects?static_cast<unsigned>(visualRpm*(65536.0/600.0)):0;
        rotor.draw(it.hDC,it.rcItem.right,it.rcItem.bottom,hero,phase,sweep);
        return true;
    }
    wchar_t title[96];GetWindowTextW(it.hwndItem,title,96);
    if(it.CtlType==ODT_STATIC){metric(it,title);return true;}
    if(it.CtlType!=ODT_BUTTON)return false;
    HDC dc=it.hDC;const RECT r=it.rcItem;
    bool segment=it.CtlID>=ID_MODE_SOFTWARE&&it.CtlID<=ID_MODE_PL2;
    bool selected=segment&&static_cast<int>(it.CtlID)==ID_MODE_SOFTWARE+mode;
    if (it.CtlID>=ID_CORE_DEFAULT && it.CtlID<=ID_CORE_EFFICIENCY_ONLY) {
        int active=GetDlgItem(GetParent(it.hwndItem),ID_CORE_GRAPH)?homeCore:displayedCore;
        segment=true; selected=active>=0 && static_cast<int>(it.CtlID)==ID_CORE_DEFAULT+active;
    }
    if(it.CtlID==ID_GAME_P || it.CtlID==ID_GAME_E){
        segment=true;selected=highlightedGame==static_cast<int>(it.CtlID)-ID_GAME_P+1;
    }
    bool disabled=it.itemState&ODS_DISABLED,held=it.itemState&ODS_SELECTED,hot=it.hwndItem==hovered;
    bool primary=it.CtlID==ID_APPLY||it.CtlID==ID_WAPPLY,power=it.CtlID==ID_WAPPLY;
    int w=MulDiv(r.right,96,scale),h=MulDiv(r.bottom,96,scale);
    fill(dc,r,panel);
    COLORREF bg=inset,fg=white,border=edge;
    if(disabled){bg=panel;fg=dim;border=RGB(57,62,65);}
    else if(selected){bg=RGB(66,46,38);fg=orange;border=RGB(150,81,53);}
    else if(primary){bg=power?orange:RGB(211,218,218);fg=canvas;border=bg;}
    else if(hot){bg=RGB(49,56,59);border=muted;}
    if(!disabled&&primary&&hot){bg=power?RGB(255,148,100):white;border=bg;}
    if(!disabled&&held){bg=RGB(74,65,59);fg=white;border=orange;}
    plate(dc,0,0,w,h,segment?0:6,bg,border);
    if(it.CtlID==ID_GAME_E && selected && !disabled){bg=RGB(37,64,57);fg=RGB(112,225,191);plate(dc,0,0,w,h,0,bg,fg);}
    if(selected)fill(dc,box(1,h-2,w-2,2),it.CtlID==ID_GAME_E?fg:orange);
    if(it.CtlID==ID_PREFS){
        for(int i=0;i<3;++i){int y=10+i*5;line(dc,11,y,25,y,muted);fill(dc,box(i==1?19:15,y-2,3,5),orange);}
        words(dc,title,box(32,0,48,h),Action,white,DT_CENTER|DT_VCENTER);
    }else if(it.CtlID==ID_GAME_PICK){
        words(dc,title,box(11,0,w-39,h),Small,fg,DT_LEFT|DT_VCENTER|DT_END_ELLIPSIS);
        line(dc,w-22,h/2-2,w-17,h/2+3,fg);line(dc,w-17,h/2+3,w-12,h/2-2,fg);
    }else words(dc,title,r,segment?Small:Action,selected&&disabled?muted:fg,DT_CENTER|DT_VCENTER);
    if(primary){
        int x=w-22,y=h/2;line(dc,x,y-4,x+4,y,fg,2);line(dc,x+4,y,x,y+4,fg,2);
    }
    if((it.itemState&ODS_FOCUS)&&!(it.itemState&ODS_NOFOCUSRECT))focus(dc,r);
    return true;
}
void chart(const DRAWITEMSTRUCT& it,const int history[60],int pos,int count,int targetW){
    bool watts=it.CtlID==ID_WGRAPH;HDC dc=it.hDC;RECT r=it.rcItem;
    COLORREF bg=watts?panel:hero,trace=watts?orange:RGB(188,205,207);
    fill(dc,r,bg);
    RECT g={px(2),px(4),r.right-px(4),r.bottom-px(3)};
    int top=watts?30000:5000,step=watts?10000:1000;
    if(watts&&targetW*1000>top)top=((targetW*1000+step-1)/step)*step;
    for(int i=0;i<count;++i)if(history[i]>top)top=((history[i]+step-1)/step)*step;
    auto yOf=[&](int v){return g.bottom-MulDiv(v,g.bottom-g.top,top);};
    for(int j=0;j<3;++j){int y=g.top+j*(g.bottom-g.top)/2;RECT grid={g.left,y,g.right,y+1};fill(dc,grid,edge);}
    for(int j=1;j<6;++j){int x=g.left+j*(g.right-g.left)/6;RECT grid={x,g.top,x+1,g.bottom};fill(dc,grid,RGB(54,59,61));}
    if(watts&&targetW>0){
        int y=yOf(targetW*1000);
        for(int x=g.left;x<g.right-px(4);x+=px(8)){RECT dash={x,y,x+px(4),y+1};fill(dc,dash,RGB(165,101,68));}
    }
    HPEN pen=CreatePen(PS_SOLID,px(2),trace);auto old=SelectObject(dc,pen);
    bool path=false;int lx=0,ly=0;
    for(int i=0;i<count;++i){
        int v=history[(pos+60-count+i)%60];if(v<0){path=false;continue;}
        lx=g.left+(60-count+i)*(g.right-g.left)/59;ly=yOf(v);
        if(path)LineTo(dc,lx,ly);else MoveToEx(dc,lx,ly,nullptr);path=true;
    }
    SelectObject(dc,old);DeleteObject(pen);
    if(path){RECT dot={lx-px(2),ly-px(2),lx+px(2)+1,ly+px(2)+1};fill(dc,dot,trace);}
}
static bool loginEnabled;
static void applyEffects(HWND w,bool enabled){
    effects=enabled;
    setReadings(w,measuredRpm,packageMw,cpuCelsius);
    InvalidateRect(GetDlgItem(w,ID_ROTOR),nullptr,FALSE);
    InvalidateRect(GetDlgItem(w,ID_CHIP),nullptr,FALSE);
    InvalidateRect(GetDlgItem(w,ID_SINK),nullptr,FALSE);
    InvalidateRect(GetDlgItem(w,ID_CORE_GRAPH),nullptr,FALSE);
}
static LRESULT CALLBACK toggleFace(HWND w,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR){
    if(msg==WM_ERASEBKGND)return TRUE;
    if(msg==WM_SETCURSOR&&IsWindowEnabled(w)){SetCursor(LoadCursorW(nullptr,IDC_HAND));return TRUE;}
    if(msg!=WM_PAINT&&msg!=WM_PRINTCLIENT){
        LRESULT result=DefSubclassProc(w,msg,wp,lp);
        if(msg==WM_SETFOCUS||msg==WM_KILLFOCUS||msg==BM_SETCHECK||msg==WM_ENABLE||msg==WM_UPDATEUISTATE)
            InvalidateRect(w,nullptr,FALSE);
        return result;
    }
    PAINTSTRUCT ps{};HDC dc=msg==WM_PAINT?BeginPaint(w,&ps):reinterpret_cast<HDC>(wp);
    RECT r;GetClientRect(w,&r);
    bool on=SendMessageW(w,BM_GETCHECK,0,0)==BST_CHECKED,active=IsWindowEnabled(w)!=FALSE;
    bool login=GetDlgCtrlID(w)==ID_STARTUP;
    int width=MulDiv(r.right,96,scale);
    fill(dc,r,canvas);plate(dc,0,0,width,63,7,panel,edge);
    fill(dc,box(0,13,3,36),on&&active?orange:edge);
    words(dc,login?L"开机自启":L"图形动画",box(16,6,width-110,26),Body,active?white:dim);
    words(dc,login?L"登录后在托盘恢复已应用的设置":L"风扇旋转、核心负载与芯片热流",box(16,33,width-120,22),Small,muted);
    int x=width-59;
    COLORREF rail=active&&on?RGB(136,72,45):inset;
    plate(dc,x,21,43,22,4,rail,on&&active?orange:edge);
    fill(dc,box(x+(on?25:5),25,13,13),active?(on?orange:muted):dim);
    if(GetFocus()==w&&!(SendMessageW(w,WM_QUERYUISTATE,0,0)&UISF_HIDEFOCUS))focus(dc,r);
    if(msg==WM_PAINT)EndPaint(w,&ps);
    return 0;
}
static void preferenceError(HWND dlg,HRESULT hr){
    wchar_t msg[96];wsprintfW(msg,L"未能更改设置（%08X），请重试。",static_cast<unsigned>(hr));
    SetDlgItemTextW(dlg,ID_PREFSTATUS,msg);
}
static void updateCoreControls(HWND dlg) {
    HWND owner=GetWindow(dlg,GW_OWNER);
    int current=static_cast<int>(SendMessageW(owner,WM_CORE_STATE,0,0));
    if (current==displayedCore) return;
    displayedCore=current;
    for (int i=ID_CORE_DEFAULT;i<=ID_CORE_EFFICIENCY_ONLY;++i) {
        HWND button=GetDlgItem(dlg,i);
        EnableWindow(button,current>=0); InvalidateRect(button,nullptr,FALSE);
    }
    const wchar_t* caption=L"核心调度  ·  Windows 线程策略";
    if (current==-1) caption=L"核心调度  ·  此设备当前不可用";
    if (current==ID_CORE_PERFORMANCE_ONLY-ID_CORE_DEFAULT || current==ID_CORE_EFFICIENCY_ONLY-ID_CORE_DEFAULT)
        caption=L"核心调度  ·  已请求限定，线程仍可能跨核";
    SetDlgItemTextW(dlg,ID_CORE_LABEL,caption);
    DWORD e=static_cast<DWORD>(SendMessageW(owner,WM_CORE_STATE,1,0));
    if (e && current>=0) preferenceError(dlg,HRESULT_FROM_WIN32(e));
}
static void centerDialog(HWND dlg,int wide,int tall){
    RECT border={0,0,px(wide),px(tall)};AdjustWindowRectExForDpi(&border,GetWindowLongW(dlg,GWL_STYLE),FALSE,GetWindowLongW(dlg,GWL_EXSTYLE),GetDpiForWindow(dlg));
    int width=border.right-border.left,height=border.bottom-border.top;
    HWND owner=GetWindow(dlg,GW_OWNER);RECT parent;GetWindowRect(owner,&parent);
    MONITORINFO mi={sizeof(mi),{},{},0};GetMonitorInfoW(MonitorFromWindow(owner,MONITOR_DEFAULTTONEAREST),&mi);
    RECT visible;if(IsIconic(owner)||!IntersectRect(&visible,&parent,&mi.rcWork))parent=mi.rcWork;
    int x=(parent.left+parent.right-width)/2,y=(parent.top+parent.bottom-height)/2;
    if(x+width>mi.rcWork.right)x=mi.rcWork.right-width;
    if(y+height>mi.rcWork.bottom)y=mi.rcWork.bottom-height;
    if(x<mi.rcWork.left)x=mi.rcWork.left;
    if(y<mi.rcWork.top)y=mi.rcWork.top;
    SetWindowPos(dlg,nullptr,x,y,width,height,SWP_NOZORDER|SWP_NOACTIVATE);
    BOOL dark=TRUE;DwmSetWindowAttribute(dlg,20,&dark,sizeof(dark));DwmSetWindowAttribute(dlg,35,&canvas,sizeof(canvas));
}
static LRESULT CALLBACK gameCheck(HWND w,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR){
    if(msg!=WM_PAINT && msg!=WM_PRINTCLIENT){
        LRESULT res=DefSubclassProc(w,msg,wp,lp);
        if(msg==BM_SETCHECK || msg==WM_SETFOCUS || msg==WM_KILLFOCUS)InvalidateRect(w,nullptr,FALSE);
        return res;
    }
    PAINTSTRUCT ps{};HDC dc=msg==WM_PRINTCLIENT?(HDC)wp:BeginPaint(w,&ps);RECT r;GetClientRect(w,&r);fill(dc,r,canvas);
    bool on=SendMessageW(w,BM_GETCHECK,0,0)==BST_CHECKED;
    plate(dc,1,6,17,17,2,on?orange:inset,on?orange:dim);
    if(on){line(dc,4,14,8,18,canvas,2);line(dc,8,18,15,10,canvas,2);}
    words(dc,L"包含无窗口进程",box(26,0,142,29),Small,on?white:muted);
    if(GetFocus()==w && !(SendMessageW(w,WM_QUERYUISTATE,0,0)&UISF_HIDEFOCUS))focus(dc,r);
    if(msg==WM_PAINT)EndPaint(w,&ps);
    return 0;
}
static LRESULT CALLBACK searchField(HWND w,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR saved){
    LRESULT result=DefSubclassProc(w,msg,wp,lp);
    if((msg==WM_PAINT || msg==WM_PRINTCLIENT) && !GetWindowTextLengthW(w)){
        HDC dc=msg==WM_PRINTCLIENT?(HDC)wp:GetDC(w);
        if(dc){
            RECT r;GetClientRect(w,&r);r.left+=px(2);fill(dc,r,panel);
            words(dc,saved?L"搜索游戏名称或安装路径":L"搜索窗口标题、EXE 或 PID",r,Small,muted);
            if(msg==WM_PAINT)ReleaseDC(w,dc);
        }
    }
    return result;
}
void initGameWindow(HWND dlg,bool saved){
    centerDialog(dlg,620,saved?480:442);
    auto add=[&](int id,const wchar_t* cls,const wchar_t* caption,DWORD style,int x,int y,int w,int h,Face font){
        HWND c=CreateWindowExW(0,cls,caption,WS_CHILD|WS_VISIBLE|style,px(x),px(y),px(w),px(h),dlg,
                              reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),GetModuleHandleW(nullptr),nullptr);
        SendMessageW(c,WM_SETFONT,(WPARAM)fonts[font],TRUE);return c;
    };
    auto button=[&](int id,const wchar_t* caption,int x,int y,int w){
        HWND b=add(id,L"BUTTON",caption,WS_TABSTOP|BS_OWNERDRAW,x,y,w,33,Action);
        SetWindowSubclass(b,interact,1,0);
    };
    add(ID_GAME_COUNT,L"STATIC",L"",SS_RIGHT|SS_CENTERIMAGE,410,16,185,33,Small);
    HWND edit=add(ID_GAME_FILTER,L"EDIT",L"",WS_TABSTOP|ES_AUTOHSCROLL,55,68,saved?529:432,22,Body);
    SendMessageW(edit,EM_SETCUEBANNER,TRUE,(LPARAM)(saved?L"搜索游戏名称或安装路径":L"搜索窗口标题、EXE 或 PID"));
    SendMessageW(edit,EM_SETLIMITTEXT,511,0);
    SetWindowSubclass(edit,searchField,1,saved);
    if(!saved)button(ID_GAME_REFRESH,L"刷新",509,61,87);
    HWND list=add(ID_GAME_LIST,L"LISTBOX",L"",WS_TABSTOP|WS_VSCROLL|LBS_NOTIFY|LBS_SORT|LBS_NOINTEGRALHEIGHT|
                  LBS_OWNERDRAWFIXED|LBS_HASSTRINGS,25,112,570,240,Small);
    SendMessageW(list,LB_SETITEMHEIGHT,0,px(48));
    add(ID_GAME_EMPTY,L"STATIC",L"",SS_OWNERDRAW,25,112,570,240,Body);
    if(saved){
        HWND path=add(ID_RULE_PATH,L"EDIT",L"",ES_READONLY|ES_AUTOHSCROLL|WS_TABSTOP,82,363,511,24,Small);
        SendMessageW(path,EM_SETLIMITTEXT,32767,0);
        add(ID_RULE_STATUS,L"STATIC",L"",SS_CENTERIMAGE,25,389,570,24,Small);
        button(ID_RULE_P,L"只跑大核",24,429,100);button(ID_RULE_E,L"只跑小核",132,429,100);
        button(ID_RULE_FORGET,L"忘记规则",250,429,102);button(IDCANCEL,L"完成",496,429,100);
    }else{
        HWND c=add(ID_GAME_ALL,L"BUTTON",L"包含无窗口进程",WS_TABSTOP|BS_AUTOCHECKBOX,25,356,170,29,Small);
        SetWindowSubclass(c,gameCheck,1,0);
        button(IDCANCEL,L"取消",362,392,94);button(IDOK,L"选择进程",465,392,131);
    }
}
void gameWindowBackground(HWND dlg,HDC dc,bool saved){
    RECT r;GetClientRect(dlg,&r);fill(dc,r,canvas);
    plate(dc,24,16,34,32,5,inset,edge);
    if(saved){
        line(dc,32,25,47,25,orange,2);line(dc,32,31,47,31,orange,2);line(dc,32,37,43,37,muted);
    }else{
        plate(dc,31,24,19,15,2,panel,muted);line(dc,32,28,48,28,orange,2);
    }
    words(dc,saved?L"已记住的游戏":L"选择游戏进程",box(70,12,300,39),Section,white);
    plate(dc,24,60,saved?572:478,36,4,panel,GetFocus()==GetDlgItem(dlg,ID_GAME_FILTER)?orange:edge);
    auto old=SelectObject(dc,GetStockObject(NULL_BRUSH)),pen=SelectObject(dc,GetStockObject(DC_PEN));
    SetDCPenColor(dc,muted);Ellipse(dc,px(35),px(71),px(45),px(81));SelectObject(dc,pen);SelectObject(dc,old);
    line(dc,43,80,48,85,muted,2);
    plate(dc,24,111,572,242,0,panel,edge);
    if(saved)words(dc,L"路径",box(25,360,54,25),Small,dim);
    line(dc,24,saved?417:385,596,saved?417:385,edge);
}
HBRUSH gameWindowColors(HDC dc,bool field){
    SetTextColor(dc,field?white:muted);SetBkColor(dc,field?panel:canvas);
    return field?panelBrush:canvasBrush;
}
void gameWindowItem(const DRAWITEMSTRUCT& it,const wchar_t* name,const wchar_t* detail,const wchar_t* badge,int mode,HICON icon){
    HDC dc=it.hDC;RECT r=it.rcItem;bool selected=it.itemState&ODS_SELECTED;
    int saved=SaveDC(dc);SetViewportOrgEx(dc,r.left,r.top,nullptr);
    int w=MulDiv(r.right-r.left,96,scale);
    fill(dc,box(0,0,w,48),selected?RGB(48,48,46):panel);
    line(dc,12,47,w-12,47,edge);
    COLORREF accent=mode==2?RGB(112,225,191):orange;
    if(selected)fill(dc,box(0,1,3,45),accent);
    plate(dc,13,8,32,31,4,inset,selected?accent:edge);
    if(icon)DrawIconEx(dc,px(18),px(13),icon,px(21),px(21),0,nullptr,DI_NORMAL);
    else if(mode){
        plate(dc,21,16,16,15,1,panel,accent);
        for(int i=0;i<3;++i){int x=23+5*i;line(dc,x,13,x,16,accent);line(dc,x,30,x,33,accent);}
        words(dc,mode==1?L"P":L"E",box(20,13,18,21),Mono,accent,DT_CENTER|DT_VCENTER);
    }else{plate(dc,20,16,18,14,2,panel,muted);line(dc,21,20,36,20,accent);}
    words(dc,name,box(56,2,w-166,24),Body,white,DT_LEFT|DT_VCENTER|DT_END_ELLIPSIS);
    // The title already shows the EXE. Preserve the final directory when the path is long.
    int length=mode?lstrlenW(detail)-lstrlenW(name):-1;
    if(length>3)--length;
    words(dc,detail,box(56,24,w-160,20),Small,muted,DT_LEFT|DT_VCENTER|(mode?DT_PATH_ELLIPSIS:DT_END_ELLIPSIS),length);
    int bx=w-93;plate(dc,bx,12,81,23,3,mode==2?RGB(31,53,47):mode==1?RGB(57,42,34):inset,edge);
    words(dc,badge,box(bx,12,81,23),mode?Small:Mono,mode?accent:muted,DT_CENTER|DT_VCENTER);
    if((it.itemState&ODS_FOCUS) && !(it.itemState&ODS_NOFOCUSRECT))focus(dc,box(0,0,w,48));
    RestoreDC(dc,saved);
}
void gameDialogButton(const DRAWITEMSTRUCT& it,int mode){
    if(it.CtlID==ID_GAME_EMPTY){
        wchar_t msg[128];GetWindowTextW(it.hwndItem,msg,ARRAYSIZE(msg));fill(it.hDC,it.rcItem,panel);
        words(it.hDC,msg,it.rcItem,Body,muted,DT_CENTER|DT_VCENTER);return;
    }
    bool selected=(it.CtlID==ID_RULE_P && mode==1)||(it.CtlID==ID_RULE_E && mode==2);
    if(it.CtlID!=IDOK && !selected){control(it);return;}
    int w=MulDiv(it.rcItem.right,96,scale),h=MulDiv(it.rcItem.bottom,96,scale);
    COLORREF accent=it.CtlID==ID_RULE_E?RGB(112,225,191):orange;
    bool active=IsWindowEnabled(it.hwndItem)!=FALSE;
    COLORREF bg=selected?inset:active?accent:panel,fg=selected?accent:active?canvas:dim;
    if(it.itemState&ODS_SELECTED)bg=RGB(190,118,74);
    fill(it.hDC,it.rcItem,canvas);
    plate(it.hDC,0,0,w,h,5,bg,active||selected?accent:edge);
    if(selected)fill(it.hDC,box(1,h-3,w-2,2),accent);
    wchar_t label[32];GetWindowTextW(it.hwndItem,label,ARRAYSIZE(label));
    words(it.hDC,label,it.rcItem,Action,fg,DT_CENTER|DT_VCENTER);
    if((it.itemState&ODS_FOCUS)&&!(it.itemState&ODS_NOFOCUSRECT))focus(it.hDC,it.rcItem);
}

static INT_PTR CALLBACK settingsDialog(HWND dlg,UINT msg,WPARAM wp,LPARAM lp){
    switch(msg){
    case WM_INITDIALOG:{
        centerDialog(dlg,414,386);
        struct Row{int id,x,y,w,h;const wchar_t* name;};
        Row rows[]={{ID_EFFECTS,20,59,374,63,L"图形动画"},{ID_STARTUP,20,130,374,63,L"开机自启"},
                    {ID_CORE_LABEL,21,198,372,24,L"核心调度  ·  Windows 线程策略"},
                    {ID_CORE_DEFAULT,20,226,122,32,L"跟随系统"},{ID_CORE_PERFORMANCE,145,226,123,32,L"优先性能核"},
                    {ID_CORE_EFFICIENCY,271,226,123,32,L"优先能效核"},
                    {ID_CORE_PERFORMANCE_ONLY,20,264,185,32,L"仅性能核"},{ID_CORE_EFFICIENCY_ONLY,208,264,186,32,L"仅能效核"},
                    {ID_PREFSTATUS,21,309,372,21,L""},{IDOK,290,341,104,30,L"完成"}};
        for(auto& row:rows){
            bool toggle=row.id==ID_EFFECTS||row.id==ID_STARTUP;
            bool label=row.id==ID_PREFSTATUS||row.id==ID_CORE_LABEL;
            DWORD style=WS_CHILD|WS_VISIBLE|(label?SS_CENTERIMAGE:WS_TABSTOP|(toggle?BS_AUTOCHECKBOX:BS_OWNERDRAW));
            HWND c=CreateWindowExW(0,label?L"Static":L"Button",row.name,style,px(row.x),px(row.y),px(row.w),px(row.h),dlg,(HMENU)(INT_PTR)row.id,GetModuleHandleW(nullptr),nullptr);
            SendMessageW(c,WM_SETFONT,(WPARAM)fonts[Small],FALSE);
            if(toggle)SetWindowSubclass(c,toggleFace,1,0);
            else if(!label)SetWindowSubclass(c,interact,1,0);
        }
        displayedCore=-3; updateCoreControls(dlg); SetTimer(dlg,1,250,nullptr);
        CheckDlgButton(dlg,ID_EFFECTS,effects?BST_CHECKED:BST_UNCHECKED);
        HRESULT hr=preferences::startup(-1,loginEnabled);
        if(FAILED(hr)){EnableWindow(GetDlgItem(dlg,ID_STARTUP),FALSE);preferenceError(dlg,hr);}
        else CheckDlgButton(dlg,ID_STARTUP,loginEnabled?BST_CHECKED:BST_UNCHECKED);
        return TRUE;
    }
    case WM_COMMAND:{
        int id=LOWORD(wp);
        if(id==IDCANCEL||id==IDOK){EndDialog(dlg,id);return TRUE;}
        if(HIWORD(wp)!=BN_CLICKED)return FALSE;
        if(id>=ID_CORE_DEFAULT && id<=ID_CORE_EFFICIENCY_ONLY){
            SendMessageW(GetWindow(dlg,GW_OWNER),WM_CORE_SET,id-ID_CORE_DEFAULT,0);
            SetDlgItemTextW(dlg,ID_PREFSTATUS,L""); updateCoreControls(dlg); return TRUE;
        }
        if(id==ID_EFFECTS){
            bool on=IsDlgButtonChecked(dlg,id)==BST_CHECKED;
            LONG e=preferences::saveAnimations(on);
            if(e){CheckDlgButton(dlg,id,effects?BST_CHECKED:BST_UNCHECKED);preferenceError(dlg,HRESULT_FROM_WIN32(e));}
            else{applyEffects(GetWindow(dlg,GW_OWNER),on);SetDlgItemTextW(dlg,ID_PREFSTATUS,on?L"图形动画已开启。":L"动画已关闭，实时读数继续更新。");}
            return TRUE;
        }
        if(id==ID_STARTUP){
            bool on=IsDlgButtonChecked(dlg,id)==BST_CHECKED;
            HRESULT hr=preferences::startup(on?1:0,loginEnabled);
            CheckDlgButton(dlg,id,loginEnabled?BST_CHECKED:BST_UNCHECKED);
            if(FAILED(hr))preferenceError(dlg,hr);
            else SetDlgItemTextW(dlg,ID_PREFSTATUS,loginEnabled?L"已启用，下次登录时在后台恢复设置。":L"开机自启已关闭。");
            return TRUE;
        }
        return FALSE;
    }
    case WM_TIMER: updateCoreControls(dlg); return TRUE;
    case WM_CLOSE:EndDialog(dlg,IDCANCEL);return TRUE;
    case WM_ERASEBKGND:case WM_PAINT:{
        PAINTSTRUCT ps{};HDC dc=msg==WM_PAINT?BeginPaint(dlg,&ps):reinterpret_cast<HDC>(wp);
        RECT r;GetClientRect(dlg,&r);fill(dc,r,canvas);
        fill(dc,box(20,20,3,23),orange);words(dc,L"偏好设置",box(33,11,230,40),Section,white);
        line(dc,20,335,394,335,edge);
        if(msg==WM_PAINT)EndPaint(dlg,&ps);
        return TRUE;
    }
    case WM_CTLCOLORSTATIC:{
        HDC dc=reinterpret_cast<HDC>(wp);SetTextColor(dc,muted);SetBkColor(dc,canvas);return reinterpret_cast<INT_PTR>(canvasBrush);
    }
    case WM_DRAWITEM:return control(*reinterpret_cast<DRAWITEMSTRUCT*>(lp));
    }
    return FALSE;
}
void showSettings(HWND owner){
    DialogBoxParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(IDD_SETTINGS),owner,settingsDialog,0);
}

}
