#pragma once
#include <windows.h>

// [window] console_quickedit_off, default 1.
// The CDLC enabler opens a console. With QuickEdit on, one mouse click into it starts a selection, and every write to
// the console then blocks until the selection ends. A game thread that writes to it stalls too. With 1 we clear
// ENABLE_QUICK_EDIT_MODE once the process has a console, polling for up to 60 s on our own thread. A selection
// started from the system menu still blocks, but mouse clicks don't.
void RsxrConsole_Start(const wchar_t* iniPath);

// The input mode with QuickEdit off, everything else unchanged. Exposed for tests.
DWORD RsxrConsole_QuickEditOffMode(DWORD mode);
// Missing or invalid means 1, QuickEdit off, which is the safe side. 0 leaves the console alone. Invalid values
// are logged.
bool RsxrConsole_QuickEditOffSetting(const wchar_t* iniPath);

struct RsxrSetTable;
extern const RsxrSetTable kRsxrConsoleSettings;
