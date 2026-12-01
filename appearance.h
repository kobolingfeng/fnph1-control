#pragma once
#include <windows.h>
#include "core_meter.h"
namespace appearance {
void init(HWND window);
constexpr UINT_PTR rotorTimerId=2;
void setReadings(HWND window,int measuredRpm,int packageMw,int celsius);
void showSettings(HWND owner);
void animateRotor(HWND window);
void finish();
void background(HWND window,HDC dc);
HBRUSH label(HDC dc,int id);
bool control(const DRAWITEMSTRUCT& item);
void gameMode(HWND window,int mode);
void selectMode(HWND window,int mode);
void setCores(HWND window,int mode,const CoreActivity* activity);
void chart(const DRAWITEMSTRUCT& item,const int history[60],int pos,int count,int targetW);
}
