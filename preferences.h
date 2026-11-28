#pragma once
#include <windows.h>
namespace preferences {
bool animations();
LONG saveAnimations(bool enabled);
// action: -1 reads the current user's actual task, 0 removes it, 1 registers it.
HRESULT startup(int action,bool& enabled);
}
