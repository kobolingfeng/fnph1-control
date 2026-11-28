#pragma once
#include <windows.h>
#include <wbemidl.h>

// IP3 WMI is supplied by the FNPH1 firmware and Windows' inbox ACPI driver.
class Firmware {
    IWbemServices* service = nullptr;
    IWbemClassObject* readFan = nullptr;
    IWbemClassObject* readTemp = nullptr;
    IWbemClassObject* writeFan = nullptr;
    BSTR instance = nullptr;
    HRESULT input(IWbemClassObject*, const wchar_t*, const wchar_t*, IWbemClassObject**);
    HRESULT method(const wchar_t*, IWbemClassObject*, const wchar_t*, DWORD*);
public:
    HRESULT connect();
    void close();
    HRESULT sample(int& rpm, int& celsius);
    HRESULT setDuty(int duty);
};
constexpr int AUTO_DUTY = 101; // Observed release command on FNPH1 BIOS 1.08.
constexpr int MIN_DUTY = 30;
constexpr int HOT_C = 90;
