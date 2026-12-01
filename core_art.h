#pragma once
#include "core_meter.h"

// Supersampled die artwork shared by both banks. Drawing never queries hardware.
class CoreArt {
    HDC dc=nullptr;
    HBITMAP bitmap=nullptr;
    HGDIOBJ previous=nullptr;
public:
    void draw(HDC target,RECT bounds,const CoreActivity& activity,const double* levels,const double* phases,bool animate);
    void close();
};
