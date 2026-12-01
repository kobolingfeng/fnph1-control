#include "core_art.h"

namespace {
constexpr int width=348,height=106,ss=2;
struct Point { double x,y; };
struct Quad { Point a,b,c,d; };
COLORREF mix(COLORREF a,COLORREF b,double t){
    return RGB(GetRValue(a)+(GetRValue(b)-GetRValue(a))*t,GetGValue(a)+(GetGValue(b)-GetGValue(a))*t,
               GetBValue(a)+(GetBValue(b)-GetBValue(a))*t);
}
POINT pixel(Point p){return {static_cast<LONG>(p.x*ss+.5),static_cast<LONG>(p.y*ss+.5)};}
Point down(Point p,double dy){return {p.x,p.y+dy};}
Point along(Point a,Point b,double t){return {a.x+(b.x-a.x)*t,a.y+(b.y-a.y)*t};}
void face(HDC dc,Quad q,COLORREF fill,COLORREF edge){
    POINT points[]={pixel(q.a),pixel(q.b),pixel(q.c),pixel(q.d)};
    SetDCBrushColor(dc,fill);SetDCPenColor(dc,edge);Polygon(dc,points,4);
}
void wire(HDC dc,Point a,Point b,COLORREF color){
    auto f=pixel(a),t=pixel(b);SetDCPenColor(dc,color);MoveToEx(dc,f.x,f.y,nullptr);LineTo(dc,t.x,t.y);
}
void stack(HDC dc,Quad q,double depth,COLORREF top,COLORREF left,COLORREF right,COLORREF edge){
    face(dc,{q.d,q.c,down(q.c,depth),down(q.d,depth)},left,edge);
    face(dc,{q.c,q.b,down(q.b,depth),down(q.c,depth)},right,edge);
    face(dc,q,top,edge);
}
struct Die {
    double x;
    Point at(double u,double v,double lift=0)const{return {x+(u-v)*68,18+(u+v)*30-lift};}
    Quad quad(double u,double v,double w,double h,double lift)const{
        return {at(u,v,lift),at(u+w,v,lift),at(u+w,v+h,lift),at(u,v+h,lift)};
    }
};
void bank(HDC dc,int side,const CoreActivity& sample,const double* levels,double phase,bool animate){
    const Die die{side?260.:87.};
    COLORREF accent=side?RGB(74,226,186):RGB(255,140,77),black=RGB(15,21,23);
    int first=side?sample.performance:0,count=side?sample.total-first:sample.performance;
    stack(dc,die.quad(-.04,-.04,1.08,1.08,-9),4,RGB(39,45,46),black,black,RGB(32,37,39));
    stack(dc,die.quad(-.05,-.05,1.1,1.1,-4),5,RGB(49,60,59),RGB(27,36,38),RGB(37,47,48),RGB(70,80,77));
    for(int i=0;i<12;++i){
        double p=.02+i*.087;
        for(int edge=0;edge<2;++edge){
            Point a=edge?die.at(1.065,p,-6):die.at(p,1.065,-6);
            wire(dc,a,down(a,3),mix(RGB(77,81,75),accent,.20));
        }
    }
    if(!count)return;
    int cols=1;while(cols*cols<count)++cols;
    int rows=(count+cols-1)/cols;
    // Draw from the back edge towards the viewer so raised cells occlude correctly.
    for(int depth=0;depth<rows+cols-1;++depth){
        for(int col=0;col<cols;++col){
            int row=depth-col,i=row*cols+col;
            if(row<0 || row>=rows || i>=count)continue;
            int n=first+i;
            double u=(col+.07)/cols,v=(row+.07)/rows,w=.86/cols,h=.86/rows;
            bool valid=sample.busy[n]!=CoreActivity::unknown;
            double load=valid?levels[n]/100.:0.;
            double lift=2+load*12;
            auto q=die.quad(u,v,w,h,lift);
            COLORREF rim=mix(RGB(85,97,96),accent,valid?.48+load*.52:.05);
            COLORREF top=mix(side?RGB(42,78,73):RGB(88,62,49),accent,load*.80);
            stack(dc,q,lift+3,top,mix(black,top,.40),mix(black,top,.67),black);
            auto cap=die.quad(u+w*.09,v+h*.09,w*.82,h*.82,lift+.6);
            face(dc,cap,mix(top,RGB(197,211,206),.08),rim);
            for(int j=0;j<3;++j){
                double k=.24+j*.19;
                wire(dc,die.at(u+w*.23,v+h*k,lift+1),die.at(u+w*.72,v+h*k,lift+1),mix(top,accent,.28+load*.4));
            }
            wire(dc,q.d,q.c,rim);
            if(animate && valid && levels[n]>=1){
                double f=phase+i*.19;f-=static_cast<int>(f);
                Point tail=along(q.d,q.c,f*.77),head=along(q.d,q.c,f*.77+.22);
                wire(dc,tail,head,mix(accent,RGB(255,253,225),.75));
            }
        }
    }
    for(int lane=0;lane<3;++lane){
        Point start=die.at(.23+lane*.17,1.08,-9),bend={start.x-11,start.y+6};
        Point end={bend.x-15-lane*2,bend.y};
        COLORREF track=mix(RGB(37,45,46),accent,.28);
        wire(dc,start,bend,track);wire(dc,bend,end,track);
        auto tip=pixel(end);SetDCBrushColor(dc,track);SetDCPenColor(dc,track);Ellipse(dc,tip.x-2,tip.y-2,tip.x+3,tip.y+3);
        if(animate){
            double t=phase+lane*.28;t-=static_cast<int>(t);
            Point a=t<.5?along(start,bend,t*2):along(bend,end,(t-.5)*2);
            auto p=pixel(a);SetDCBrushColor(dc,accent);SetDCPenColor(dc,accent);Ellipse(dc,p.x-2,p.y-2,p.x+3,p.y+3);
        }
    }
}
}
void CoreArt::draw(HDC target,RECT bounds,const CoreActivity& activity,const double* levels,const double* phases,bool animate){
    if(!dc){
        dc=CreateCompatibleDC(target);bitmap=CreateCompatibleBitmap(target,width*ss,height*ss);
        if(!dc || !bitmap){close();return;}
        previous=SelectObject(dc,bitmap);SelectObject(dc,GetStockObject(DC_BRUSH));SelectObject(dc,GetStockObject(DC_PEN));
    }
    RECT bg={0,0,width*ss,height*ss};SetDCBrushColor(dc,RGB(25,30,33));FillRect(dc,&bg,(HBRUSH)GetStockObject(DC_BRUSH));
    for(int i=0;i<2;++i)bank(dc,i,activity,levels,phases[i],animate && activity.total);
    int old=SetStretchBltMode(target,HALFTONE);POINT origin{};SetBrushOrgEx(target,0,0,&origin);
    StretchBlt(target,bounds.left,bounds.top,bounds.right-bounds.left,bounds.bottom-bounds.top,dc,0,0,width*ss,height*ss,SRCCOPY);
    SetStretchBltMode(target,old);SetBrushOrgEx(target,origin.x,origin.y,nullptr);
}
void CoreArt::close(){
    if(previous && dc)SelectObject(dc,previous);
    if(bitmap)DeleteObject(bitmap);
    if(dc)DeleteDC(dc);
    dc=nullptr;bitmap=nullptr;previous=nullptr;
}
