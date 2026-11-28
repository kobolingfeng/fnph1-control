#pragma once
#include <windows.h>

// Static housing and a high-resolution source for the moving impeller.
class RotorImage {
    HBITMAP source{},frame{};
    HDC frameDC{};
    HGDIOBJ original{};
    DWORD *texture{},*pixels{};
    int *leftEdge{},width{},height{};
    struct TrailPixel {int index;unsigned short angle,coverage;};
    TrailPixel* tipTrack{};
    int trackCount{};
    unsigned drawnPhase{},drawnSweep{};
    int buildTrack(TrailPixel* dest) const;
    bool prepare(HDC display,int w,int h,COLORREF bg);
    void rotate(unsigned phase,unsigned sweep);
public:
    void draw(HDC display,int w,int h,COLORREF bg,unsigned phase,unsigned sweep);
    void close();
};
