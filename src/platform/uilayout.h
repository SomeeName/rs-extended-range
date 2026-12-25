#pragma once
#include <cstddef>
#include <cstdint>

// The F9 overlay's tab contents as data. overlay/ui.cpp draws them.
//
// Each feature owns an RsxrUiTable next to its settings table. It lists which settings show in which tab and order,
// the section titles and the live status rows. kRsxrUiTables lists every table once.
//
// The Player items form the default view for players. Each Section starts one player tab, and the Settings after it
// belong to that tab. A last "Advanced" tab holds the other tabs. Player settings use a plain label and a short hint.

enum class RsxrUiTab : uint8_t { Status, Colour, Neck, Tuner, Debug, Window, Player };

enum class RsxrUiKind : uint8_t {
    Section,  // section title. In Player it starts a player tab with label as the tab label
    Setting,  // a setting id, with control, label and help from the settings table
    Row,      // row name, live writes the value
    OnOff,    // row name, live returns ON/off and writes the detail
    Note,     // text: a wrapped paragraph
};

// At most kRsxrUiMaxTabItems items per tab are drawn. tests/test_uilayout.cpp checks every tab.
constexpr int kRsxrUiMaxTabItems = 64;
constexpr size_t kRsxrUiRowBuf = 512;    // Row value text
constexpr size_t kRsxrUiOnOffBuf = 160;  // OnOff detail text

// Render thread, every frame the tab is shown. Writes a NUL-terminated text of at most n bytes.
using RsxrUiLive = bool (*)(char* buf, size_t n);

struct RsxrUiItem {
    RsxrUiTab tab;
    RsxrUiKind kind;
    const char* text;
    RsxrUiLive live = nullptr;         // Row, OnOff
    const char* label = nullptr;       // Player Setting label, or a Player Section's tab label
    const char* hint = nullptr;        // Player Setting hint below the control
    bool (*locked)() = nullptr;        // Player Setting, true while another setting overrides it
    const char* lockedHint = nullptr;  // hint shown while locked
    const char* zeroText = nullptr;    // float Player Setting, shown instead of 0
};

// A player tab: a section of the Player items. Its tab label is `tabLabel`, or the title if that is null.
constexpr RsxrUiItem RsxrUiPlayerSection(const char* title, const char* tabLabel = nullptr) {
    return {RsxrUiTab::Player, RsxrUiKind::Section, title, nullptr, tabLabel};
}

// A setting in the player view: plain label and hint, no key names or jargon (tests/test_uilayout.cpp checks).
constexpr RsxrUiItem RsxrUiPlayer(const char* id, const char* label, const char* hint) {
    return {RsxrUiTab::Player, RsxrUiKind::Setting, id, nullptr, label, hint};
}

// The same, disabled and showing lockedHint while locked() is true.
constexpr RsxrUiItem RsxrUiPlayerLocked(const char* id, const char* label, const char* hint, bool (*locked)(),
                                        const char* lockedHint) {
    return {RsxrUiTab::Player, RsxrUiKind::Setting, id, nullptr, label, hint, locked, lockedHint};
}

// The same for a float slider that shows zeroText (for example "Automatic") at 0.
constexpr RsxrUiItem RsxrUiPlayerZero(const char* id, const char* label, const char* hint, const char* zeroText) {
    return {RsxrUiTab::Player, RsxrUiKind::Setting, id, nullptr, label, hint, nullptr, nullptr, zeroText};
}

struct RsxrUiTable {
    const RsxrUiItem* items;
    int count;
};

// One player tab: the Settings of a Player section. first/count index the list RsxrUi_TabItems(Player) returns.
struct RsxrUiPlayerTab {
    const char* title;
    const char* label;  // as shown. The tab command ignores case and takes '-' for a space
    int first = 0;
    int count = 0;   // items until the next section
    int locked = 0;  // Settings that can show a lockedHint line
};

constexpr int kRsxrUiMaxPlayerTabs = 8;

// The player tabs in display order, at most `max`. Returns the count. Player items before the first section belong
// to no tab, and tests/test_uilayout.cpp rejects them.
int RsxrUi_PlayerTabs(RsxrUiPlayerTab* out, int max);

extern const RsxrUiTable* const kRsxrUiTables[];
extern const int kRsxrUiTableCount;

// The items of `tab` in display order, at most `max`. Returns the count.
int RsxrUi_TabItems(RsxrUiTab tab, const RsxrUiItem** out, int max);
