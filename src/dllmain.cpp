// The dinput8.dll host of RSXR: starts the mod through the host interface (include/rsxr_api.h) with the defaults,
// which are this DLL's folder, its rsxr.ini and rsxr.log.
#include "rsxr_api.h"
#include <windows.h>

BOOL APIENTRY DllMain(HMODULE self, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(self);
        RsxrHostConfig cfg = {};

        cfg.size = sizeof cfg;
        cfg.module = self;
        RsxrApi_Init(&cfg);
    }

    return TRUE;
}
