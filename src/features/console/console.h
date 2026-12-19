#pragma once
#include <windows.h>

// rsxr.ini [window] console_quickedit_off=0|1 (default 1).
// The CDLC enabler (D3DX9_42.dll) opens a console with AllocConsole. With QuickEdit on, one mouse
// click into that window starts a selection ("Auswaehlen"/"Select" in the title) and from then on
// every write to the console blocks until the selection ends (Enter / Esc / right click). A game
// thread that writes to the console stalls with it. 1: once the process has a console (polled for
// up to 60 s from startup on its own thread), clear ENABLE_QUICK_EDIT_MODE on its input buffer
// (ENABLE_EXTENDED_FLAGS set so the change is applied). A selection started via the system menu
// (Edit > Mark) still blocks; mouse clicks no longer do. Logged as "console: ...".
void RsxrConsole_Start(const wchar_t* iniPath);

// Pure helper (exposed for tests): the input mode with QuickEdit off, everything else unchanged.
DWORD RsxrConsole_QuickEditOffMode(DWORD mode);
// [window] console_quickedit_off as read at startup: missing or invalid = 1 (QuickEdit off, the safe side, like
// [debug] log_redact), 0 = console left stock. An invalid value is logged.
bool RsxrConsole_QuickEditOffSetting(const wchar_t* iniPath);

// [window] console_quickedit_off (overlay and template).
struct RsxrSetTable;
extern const RsxrSetTable kRsxrConsoleSettings;
