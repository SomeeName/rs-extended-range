#pragma once
#include "platform/config.h"
#include <cstdint>
#include <string>

// Every rsxr.ini key as the overlay and the pipe commands see it. Each key has its value, the value the game runs
// with now, the value in the ini, and a rule for when a change takes effect.
//
// Each feature owns a settings table in features/<name>/settings.cpp. src/settings_tables.cpp lists every table once.
// That order is the order of the keys and of the release ini template.
//
// Live means the change reaches the game at once. NextSession keys are read when a session starts, and no key uses
// it now. Restart keys are read once at startup, so a new value is only saved until the game restarts.
//
// RsxrSet_InitFromIni runs once on the startup worker before the overlay exists. The worker also uses the getters
// afterwards. Changes and saves run on the render thread, where the overlay's Present hook handles pipe commands.

enum class RsxrSetType : uint8_t { Bool, Int, Float, Rgb, Text };
enum class RsxrSetWhen : uint8_t { Live, NextSession, Restart };

constexpr int kRsxrSetTextMax = kRsxrIniValueMax + 1;  // the longest ini value and its terminator

struct RsxrSetValue {
    int i = 0;                        // Bool (0/1), Int
    float f[1] = {0};                 // Float
    uint32_t rgb = 0;                 // Rgb, 0xRRGGBB
    char text[kRsxrSetTextMax] = {};  // Text (ASCII)
};

bool RsxrSet_Equal(RsxrSetType t, const RsxrSetValue& a, const RsxrSetValue& b);

struct RsxrSetDef {
    const char* id;  // "section.key", e.g. "neck.spacing_guitar7"
    const wchar_t* section;
    const wchar_t* key;
    RsxrSetType type;
    RsxrSetWhen when;
    const char* def;  // default, as ini text
    float lo, hi;     // Int / Float range (inclusive)
    const char* label;
    const char* help;
    void (*apply)(const RsxrSetValue&);  // Live / NextSession: hands the value to the game
    // Optional. The value from the feature's own startup read, for keys the feature validates itself.
    void (*startup)(RsxrSetValue&) = nullptr;
};

// One feature's keys, in their order, and its typed startup read.
struct RsxrSetTable {
    const RsxrSetDef* defs;  // nullptr for a table with only a read
    int count;
    // Optional. Reads the feature's startup values. iniPath is nullptr when the file is missing.
    void (*read)(const wchar_t* iniPath);
};

// The app's table list registers itself during static initialization. The rows are collected at the first use, so a
// later call does not change the keys.
void RsxrSet_Register(const RsxrSetTable* const* tables, int count);

// Runs every table's read. Returns whether the file exists. With an invalid path every table gets its defaults.
bool RsxrSet_ReadIni(const wchar_t* iniPath);

// Reads a Bool or Int key with the row's default and range, so a feature's startup read does not repeat them.
// A missing key gives the default. A bad value is logged and gives 0, or the default when 0 is out of range.
// RsxrSet_InitFromIni then does not log it a second time.
int RsxrSet_ReadTableInt(const RsxrSetTable& t, const char* id, const wchar_t* iniPath);
// Parses a Float row's text with the overlay's rules. On failure it returns false and *out gets the
// default, or 0 when the id is no Float row.
bool RsxrSet_ParseTableFloat(const RsxrSetTable& t, const char* id, const wchar_t* text, float* out);

struct RsxrSetState {
    RsxrSetValue value;    // the overlay's value, which Save writes
    RsxrSetValue running;  // what the game uses now
    RsxrSetValue saved;    // what the ini holds
    bool fromIni = false;  // the key was in the ini at load
};

int RsxrSet_Count();
const RsxrSetDef& RsxrSet_Def(int i);
RsxrSetState& RsxrSet_State(int i);
// "section.key" or a bare key that is unique across sections; -1 if unknown.
int RsxrSet_Find(const char* id);

// Loads every key once at startup. A missing key gets the default. A bad on/off or whole-number value
// becomes 0, or the default when 0 is out of range. Applies nothing, because Rsxr_Startup sets the globals afterwards.
// Returns whether the file exists.
bool RsxrSet_InitFromIni(const wchar_t* iniPath);
// Back to the built-in defaults, with nothing applied.
void RsxrSet_ResetToDefaults();

inline void RsxrSet_ResetForTests() {
    RsxrSet_ResetToDefaults();
}

enum class RsxrSetResult : uint8_t { Live, NextSession, Restart, Unchanged, Invalid, Unknown };
const char* RsxrSet_ResultName(RsxrSetResult r);
// Validates and sets the value. Live and NextSession keys are applied at once.
RsxrSetResult RsxrSet_Commit(int i, const RsxrSetValue& v);
// Parses text with the ini rules and commits it.
RsxrSetResult RsxrSet_SetText(const char* id, const char* text);
// A value as the ini stores it, like "1", "0.4" or "C8C8C8".
std::string RsxrSet_Format(int i, const RsxrSetValue& v);

bool RsxrSet_Dirty(int i);
int RsxrSet_DirtyCount();
// A Restart key whose value differs from the running one.
bool RsxrSet_NeedsRestart(int i);
// Writes every dirty key and keeps the other keys and comments. Returns the number written, or -1 on a write error.
int RsxrSet_Save(const wchar_t* iniPath);

// Typed getters by id. An unknown id gives the default.
bool RsxrSet_Bool(const char* id);
int RsxrSet_Int(const char* id);
float RsxrSet_Float(const char* id);
uint32_t RsxrSet_Rgb(const char* id);
const char* RsxrSet_Text(const char* id);
