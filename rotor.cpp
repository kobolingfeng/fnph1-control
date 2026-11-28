#include "rotor.h"

namespace {
struct Vec {int x,y;};
constexpr int cx=128,cy=114;
static POINT polar(Vec a,int c,int s){
    return {cx+(a.x*c-a.y*s)/1000,cy+(a.x*s+a.y*c)/1000};
}
static void stroke(HDC dc,int x,int y,int u,int v,COLORREF color){
    SetDCPenColor(dc,color);MoveToEx(dc,x,y,nullptr);LineTo(dc,u,v);
}
static void disk(HDC dc,int x,int y,int r,COLORREF fill,COLORREF edge){
    SetDCBrushColor(dc,fill);SetDCPenColor(dc,edge);
    Ellipse(dc,x-r,y-r,x+r+1,y+r+1);
}
static Vec cubic(Vec a,Vec b,Vec c,Vec d,int i){
    int j=10-i;
    return {(a.x*j*j*j+3*b.x*j*j*i+3*c.x*j*i*i+d.x*i*i*i)/1000,
            (a.y*j*j*j+3*b.y*j*j*i+3*c.y*j*i*i+d.y*i*i*i)/1000};
}
static Vec mix(Vec a,Vec b,int step){
    return {((12-step)*a.x+step*b.x)/12,((12-step)*a.y+step*b.y)/12};
}
static void vane(HDC dc,int c,int s,bool marked){
    Vec lead[11],trail[11];
    for(int i=0;i<=10;++i){
        lead[i]=cubic({18,-12},{24,-28},{27,-52},{51,-64},i);
        trail[i]=cubic({23,4},{39,-12},{61,-8},{77,-24},i);
    }
    // Each strip follows the twist of the blade from the hub to the rim.
    const int sheen[]={128,106,93,83,76,70,65,59,52,45,38,32};
    int light=(-c-2*s)/170;
    for(int band=11;band>=0;--band){
        POINT p[22];
        for(int i=0;i<=10;++i){
            p[i]=polar(mix(lead[i],trail[i],band),c,s);
            p[21-i]=polar(mix(lead[i],trail[i],band+1),c,s);
        }
        int v=sheen[band]+light;
        COLORREF color=RGB(v-4,v+2,v+7);
        SetDCPenColor(dc,color);SetDCBrushColor(dc,color);Polygon(dc,p,22);
        if(marked){
            // Reflective tip paint follows the same camber as its metal blade.
            COLORREF paint=RGB(219+sheen[band]/4,73+sheen[band]/2,35+sheen[band]/5);
            SetDCPenColor(dc,paint);SetDCBrushColor(dc,paint);
            POINT tip[]={p[8],p[9],p[10],p[11],p[12],p[13]};Polygon(dc,tip,6);
            COLORREF stripe=RGB(147+sheen[band]/2,113+sheen[band]/2,83+sheen[band]/2);
            POINT pin[]={p[6],p[7],p[14],p[15]};
            SetDCPenColor(dc,stripe);SetDCBrushColor(dc,stripe);Polygon(dc,pin,4);
        }
    }
    POINT edge[11];for(int i=0;i<11;++i)edge[i]=polar(lead[i],c,s);
    SetDCPenColor(dc,RGB(148+light,152+light,149+light));Polyline(dc,edge,11);
}
static int roundedRotation(int n){return (n+(n<0?-50000:50000))/100000;}
static void art(HDC dc,COLORREF bg){
    SelectObject(dc,GetStockObject(DC_BRUSH));SelectObject(dc,GetStockObject(DC_PEN));
    RECT r={0,0,256,228};SetDCBrushColor(dc,bg);FillRect(dc,&r,(HBRUSH)GetStockObject(DC_BRUSH));
    const COLORREF grid=RGB(57,62,65),amber=RGB(255,107,55);
    for(int y=6;y<226;y+=12)for(int x=4;x<256;x+=12){
        stroke(dc,x,y,x+1,y,RGB(56,61,63));
    }
    for(int k=0;k<4;++k){
        int x=(k&1)?241:14,y=(k&2)?211:17,dx=(k&1)?-1:1,dy=(k&2)?-1:1;
        stroke(dc,x,y,x+dx*12,y,grid);stroke(dc,x,y,x,y+dy*12,grid);
    }
    // Machined frame, four retaining screws and a recessed black shroud.
    POINT frame[]={{68,29},{191,29},{215,54},{215,174},{190,199},{66,199},{41,174},{41,55}};
    SetDCBrushColor(dc,RGB(40,44,46));SetDCPenColor(dc,RGB(68,73,76));Polygon(dc,frame,8);
    for(int j=0;j<4;++j){
        int x=(j&1)?199:57,y=(j&2)?179:49;
        disk(dc,x,y,4,RGB(24,27,29),RGB(91,94,93));
        stroke(dc,x-2,y+1,x+2,y-1,RGB(117,119,115));
    }
    disk(dc,cx,cy,95,RGB(31,35,38),RGB(78,84,85));
    disk(dc,cx,cy,90,RGB(48,53,55),RGB(20,23,25));
    disk(dc,cx,cy,84,RGB(15,18,20),RGB(87,91,92));
    disk(dc,cx,cy,80,RGB(21,24,27),RGB(11,13,15));
    int c=1000,s=0;
    for(int i=0;i<90;++i){ // Fine graduations around the shroud, at four-degree intervals.
        int radius=i%5==0?101:98;
        POINT a=polar({95,0},c,s),b=polar({radius,0},c,s);
        stroke(dc,a.x,a.y,b.x,b.y,(i>=47&&i<=59)||(i>=2&&i<=9)?amber:RGB(90,93,94));
        int nc=roundedRotation(c*99756-s*6976);
        int ns=roundedRotation(s*99756+c*6976);
        if((i>=48&&i<61)||(i>=3&&i<10)){
            POINT band[]={polar({91,0},c,s),polar({94,0},c,s),
                          polar({94,0},nc,ns),polar({91,0},nc,ns)};
            COLORREF anodized=i<10?RGB(191,88,49):amber;
            SetDCPenColor(dc,anodized);SetDCBrushColor(dc,anodized);Polygon(dc,band,4);
        }
        c=nc;s=ns;
    }
    constexpr int cs[]={1000,766,174,-500,-940,-940,-500,174,766};
    constexpr int sn[]={0,643,985,866,342,-342,-866,-985,-643};
    for(int i=0;i<9;++i)vane(dc,cs[i],sn[i],i==0);
    disk(dc,cx,cy,25,RGB(20,23,25),RGB(15,17,19));
    disk(dc,cx,cy,22,RGB(58,63,65),RGB(137,142,141));
    disk(dc,cx,cy,19,RGB(41,46,48),RGB(52,57,59));
    POINT mark[]={{118,120},{124,108},{133,108},{130,112},{126,112},{122,120}};
    SetDCPenColor(dc,amber);SetDCBrushColor(dc,amber);Polygon(dc,mark,6);
    POINT slash[]={{127,120},{133,109},{137,109},{131,120}};Polygon(dc,slash,4);
    for(int i=0;i<4;++i){
        int x=9+i*5;stroke(dc,x,184,x+4,177,i<2?RGB(149,82,54):grid);
    }
    stroke(dc,218,94,233,79,grid);stroke(dc,233,79,255,79,grid);
    stroke(dc,2,149,21,149,grid);stroke(dc,21,149,31,139,grid);
    disk(dc,234,79,1,amber,amber);disk(dc,21,149,1,amber,amber);

}
}
namespace {
constexpr int textureW=256*3,textureH=228*3;
static HBITMAP surface(HDC dc,int w,int h,DWORD*& pixels){
    BITMAPINFO bi={};bi.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth=w;bi.bmiHeader.biHeight=-h;bi.bmiHeader.biPlanes=1;
    bi.bmiHeader.biBitCount=32;bi.bmiHeader.biCompression=BI_RGB;
    void* data=nullptr;HBITMAP bitmap=CreateDIBSection(dc,&bi,DIB_RGB_COLORS,&data,nullptr,0);
    pixels=static_cast<DWORD*>(data);return bitmap;
}
// One turn is 65536 units. Interpolate a quarter-wave to keep the renderer CRT-free.
static int sine(unsigned phase){
    static constexpr int quarter[]={0,1608,3212,4808,6393,7962,9512,11039,12539,14010,15446,16846,18204,19519,20787,22005,23170,24279,25329,26319,27245,28105,28898,29621,30273,30852,31356,31785,32137,32412,32609,32728,32767};
    unsigned angle=phase&16383;
    if(phase&16384)angle=16384-angle;
    int value=quarter[angle>>9];
    if(angle&511)value+=(quarter[(angle>>9)+1]-value)*static_cast<int>(angle&511)/512;
    return phase&32768?-value:value;
}
static DWORD blend(DWORD a,DWORD b,unsigned weight){
    constexpr DWORD rb=0x00ff00ff,g=0x0000ff00;
    unsigned inv=256-weight;
    return ((((a&rb)*inv+(b&rb)*weight)>>8)&rb) | ((((a&g)*inv+(b&g)*weight)>>8)&g);
}
}
int RotorImage::buildTrack(TrailPixel* dest) const{
    // Only the narrow annulus traced by the tip needs an angular lookup.
    constexpr double inner=76.0*76.0,outer=81.5*81.5;
    int count=0;
    for(int y=0;y<height;++y){
        double dy=(y+0.5-height*0.5)*228.0/height;
        for(int x=leftEdge[y];x<width-leftEdge[y];++x){
            double dx=(x+0.5-width*0.5)*256.0/width;
            double r2=dx*dx+dy*dy;
            if(r2<=inner||r2>=outer)continue;
            if(dest){
                double ax=dx<0?-dx:dx,ay=dy<0?-dy:dy;
                unsigned lo=0,hi=16384;
                while(hi-lo>1){
                    unsigned mid=(lo+hi)/2;
                    if(ax*sine(mid)<ay*sine(mid+16384))lo=mid;else hi=mid;
                }
                unsigned angle=dx<0?32768-lo:lo;
                if(dy<0)angle=65536-angle;
                double edge=r2-inner<outer-r2?r2-inner:outer-r2;
                auto coverage=static_cast<unsigned short>(2.0*edge/(outer-inner)*214.0);
                dest[count]={y*width+x,static_cast<unsigned short>(angle),coverage};
            }
            ++count;
        }
    }
    return count;
}
void RotorImage::close(){
    if(frameDC&&original)SelectObject(frameDC,original);
    if(frameDC)DeleteDC(frameDC);
    if(frame)DeleteObject(frame);
    if(source)DeleteObject(source);
    if(leftEdge)HeapFree(GetProcessHeap(),0,leftEdge);
    if(tipTrack)HeapFree(GetProcessHeap(),0,tipTrack);
    frameDC=nullptr;original=nullptr;frame=source=nullptr;texture=pixels=nullptr;leftEdge=nullptr;
    tipTrack=nullptr;trackCount=0;width=height=0;drawnPhase=drawnSweep=0;
}
bool RotorImage::prepare(HDC dc,int w,int h,COLORREF bg){
    close();
    source=surface(dc,textureW,textureH,texture);
    frame=surface(dc,w,h,pixels);
    frameDC=CreateCompatibleDC(dc);
    HDC hi=CreateCompatibleDC(dc);
    leftEdge=static_cast<int*>(HeapAlloc(GetProcessHeap(),0,h*sizeof(int)));
    if(!source||!frame||!frameDC||!hi||!leftEdge){if(hi)DeleteDC(hi);close();return false;}
    auto old=SelectObject(hi,source);original=SelectObject(frameDC,frame);
    SetMapMode(hi,MM_ANISOTROPIC);SetWindowExtEx(hi,256,228,nullptr);
    SetViewportExtEx(hi,textureW,textureH,nullptr);art(hi,bg);SetMapMode(hi,MM_TEXT);
    SetStretchBltMode(frameDC,HALFTONE);SetBrushOrgEx(frameDC,0,0,nullptr);
    StretchBlt(frameDC,0,0,w,h,hi,0,0,textureW,textureH,SRCCOPY);
    GdiFlush();SelectObject(hi,old);DeleteDC(hi);
    width=w;height=h;
    // Only the disk inside the fixed shroud changes. Precompute each scanline's extent.
    for(int y=0;y<h;++y){
        double dy=(y+0.5-h*0.5)*228.0/h;
        if(dy*dy>82.5*82.5){leftEdge[y]=(w+1)/2;continue;}
        int x=w/2;
        while(x>0){
            double dx=(x-0.5-w*0.5)*256.0/w;
            if(dx*dx+dy*dy>82.5*82.5)break;
            --x;
        }
        leftEdge[y]=x;
    }
    int n=buildTrack(nullptr);
    if(n){
        tipTrack=static_cast<TrailPixel*>(HeapAlloc(GetProcessHeap(),0,n*sizeof(TrailPixel)));
        if(tipTrack)trackCount=buildTrack(tipTrack);
    }
    return true;
}
void RotorImage::rotate(unsigned phase,unsigned sweep){
    if(phase==drawnPhase&&sweep==drawnSweep)return;
    int c=sine(phase+16384),s=sine(phase);
    int sx=MulDiv(textureW,65536,width),sy=MulDiv(textureH,65536,height);
    int ux=MulDiv(sx,c,32767),vx=-MulDiv(sx,s,32767);
    int uy=MulDiv(sy,s,32767),vy=MulDiv(sy,c,32767);
    GdiFlush(); // The previous BitBlt may still be reading the frame DIB.
    for(int y=0;y<height;++y){
        int x=leftEdge[y],end=width-x;
        if(x>=end)continue;
        int dx=2*x+1-width,dy=2*y+1-height;
        int u=(textureW-1)*32768+(dx*ux+dy*uy)/2;
        int v=(textureH-1)*32768+(dx*vx+dy*vy)/2;
        DWORD* dest=pixels+y*width+x;
        for(;x<end;++x,u+=ux,v+=vx){
            const DWORD* p=texture+(v>>16)*textureW+(u>>16);
            unsigned fx=(u>>8)&255,fy=(v>>8)&255;
            *dest++=blend(blend(p[0],p[1],fx),blend(p[textureW],p[textureW+1],fx),fy);
        }
    }
    // Positive angles run clockwise. Keep the fading trail behind the moving blade.
    unsigned tip=phase-3450; // Leading corner of the painted tip, about -19 degrees.
    for(int i=0;sweep && i<trackCount;++i){
        const auto& p=tipTrack[i];
        unsigned lag=(tip-p.angle)&65535;
        if(lag>=sweep)continue;
        unsigned fade=256-lag*256/sweep;
        unsigned alpha=p.coverage*fade*fade/65536;
        pixels[p.index]=blend(pixels[p.index],0x00ff9b54,alpha);
    }
    drawnPhase=phase;drawnSweep=sweep;
}
void RotorImage::draw(HDC dc,int w,int h,COLORREF bg,unsigned phase,unsigned sweep){
    if(w<=0||h<=0)return;
    if((!frame||width!=w||height!=h)&&!prepare(dc,w,h,bg)){
        int saved=SaveDC(dc);SetMapMode(dc,MM_ANISOTROPIC);SetWindowExtEx(dc,256,228,nullptr);
        SetViewportExtEx(dc,w,h,nullptr);art(dc,bg);RestoreDC(dc,saved);return;
    }
    rotate(phase,sweep);BitBlt(dc,0,0,w,h,frameDC,0,0,SRCCOPY);
}
