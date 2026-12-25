// The dinput8.dll host of RSXR. It starts the mod with this DLL's folder, rsxr.ini and rsxr.log.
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
