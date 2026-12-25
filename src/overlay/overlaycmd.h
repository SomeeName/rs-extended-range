#pragma once
#include <string>

// Overlay commands for test driving, sent as "o ..." lines on the DirectInput pipe \\.\pipe\rsxr. The Present hook
// runs them. Each logs one "overlay: cmd ..." line, also when it is refused.
//
//   o toggle | o show | o hide        overlay visibility
//   o tab <name>                      select a tab (names: RsxrOverlayUi_RequestTab, overlay/ui.h)
//   o set <key> <value>               like editing it in the overlay. A bare key works when unique.
//   o save                            write the changed keys into rsxr.ini
//   o status                          log a status line (frames, visibility, dirty keys)

enum class RsxrCmdKind { Toggle, Show, Hide, Tab, Set, Save, Status };

struct RsxrCmd {
    RsxrCmdKind kind = RsxrCmdKind::Status;
    std::string key;  // tab name or setting key
    std::string value;
};

// "o set neck.spacing_guitar7 1.2" gives {Set, "neck.spacing_guitar7", "1.2"}. False for anything else.
bool RsxrCmd_Parse(const char* line, RsxrCmd* out);

// Pipe thread. At most 64 commands wait, more are dropped and logged. False if not queued.
bool RsxrCmd_Post(const char* line);
bool RsxrCmd_Pop(RsxrCmd* out);
// Nothing will run the commands. Drops the waiting ones and refuses new ones with `why` in the log. nullptr accepts
// them again.
void RsxrCmd_Refuse(const char* why);

// Key name such as "F9", "INSERT" or "0x78" to a virtual-key code, 0 if unknown. A "VK_" prefix is allowed.
int Rsxr_ParseHotkey(const char* text);
// The table name of a key like INSERT, nullptr if it has none. F keys, letters and digits are not in the table.
const char* Rsxr_HotkeyTableName(int vk);
