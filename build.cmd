@echo off
setlocal
pushd "%~dp0"
where x86_64-w64-mingw32-clang++.exe >nul 2>&1
if errorlevel 1 (
  echo Add the bin directory of LLVM-MinGW x64 to PATH before building.
  popd
  exit /b 1
)
x86_64-w64-mingw32-windres.exe -c 65001 -i fan.rc -o fan.res.o || goto failed
x86_64-w64-mingw32-clang++.exe -std=c++17 -Oz -flto -Wall -Wextra -Werror -fno-exceptions -fno-rtti -fno-stack-protector -fno-asynchronous-unwind-tables -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0A00 -nostdlib -mwindows app.cpp firmware.cpp appearance.cpp rotor.cpp preferences.cpp power.cpp session_plan.cpp core_meter.cpp core_art.cpp game_affinity.cpp game_rules.cpp game_picker.cpp package_limit.cpp fan.res.o -Wl,--entry=entry,--gc-sections,--no-insert-timestamp,-s -lkernel32 -luser32 -lgdi32 -lcomctl32 -lshell32 -lshlwapi -ltaskschd -luuid -ldwmapi -lole32 -loleaut32 -lwbemuuid -ladvapi32 -lpdh -lpowrprof -o FNPH1-Fan.exe || goto failed
del fan.res.o
popd
exit /b 0
:failed
if exist fan.res.o del fan.res.o
popd
exit /b 1
