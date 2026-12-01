#pragma once
#include <windows.h>
namespace preferences {
struct Profile { int fan = 0, software = 0, pl1 = 0, pl2 = 0, core = 0; };
Profile loadProfile();
LONG saveProfile(const Profile& value);
bool animations();
void firstRunShortcut();
LONG saveAnimations(bool enabled);
// action: -1 reads the current user's actual task, 0 removes it, 1 registers it.
HRESULT startup(int action,bool& enabled);
}
