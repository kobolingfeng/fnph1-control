#pragma once
#include <windows.h>
#include "core_meter.h"
namespace appearance {
void init(HWND window);
constexpr UINT_PTR rotorTimerId=2;
void setReadings(HWND window,int measuredRpm,int packageMw,int celsius);
void showSettings(HWND owner);
void initGameWindow(HWND dlg,bool saved);
void gameWindowBackground(HWND dlg,HDC dc,bool saved);
HBRUSH gameWindowColors(HDC dc,bool field);
void gameWindowItem(const DRAWITEMSTRUCT& it,const wchar_t* name,const wchar_t* detail,const wchar_t* badge,int mode,HICON icon);
void gameDialogButton(const DRAWITEMSTRUCT& it,int mode);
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
