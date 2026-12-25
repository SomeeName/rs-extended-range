#pragma once
#include "model/slots.h"
#include "model/tuning.h"
#include <cstdint>

// Extended bass adds a fifth string, the low B (string 4, B0 = MIDI 23), and a sixth, the high C (string 5,
// C3 = MIDI 48). Stock bass strings stay 0..3. Like the 7-string guitar, C-lite builds the bass with 5 or 6 strings
// and the game lays out lanes, strings, frets and pegs itself. This unit adds what the game can't know, the expected
// pitch and the detector's open notes and lowest open note.
//
// It's only active for a chart whose extension block has STRS instrument 1, played on a bass detector.
// Everything else keeps the stock behavior.
namespace rsxrbass {
constexpr uint32_t kStockStrings = rsxr::kStockBassStrings;  // count of a stock bass chart
constexpr int kBaseB = rsxr::kBassOpenMidi[4];               // string 4: B0
constexpr int kBaseC = rsxr::kBassOpenMidi[5];               // string 5: C3
constexpr int kNoBase = -1;

// The song's bass string count. 5 or 6 for an extended bass chart on a bass detector (instrument 2), else 0.
uint32_t SongStrings(bool hasBlock, int blockInstrument, int blockStrings, int detInstrument);

// The chart's bass string count for the colors, whatever the detector. In Emulated Bass the game gives the player a
// guitar detector, so SongStrings is 0, but the highway still shows the bass strings.
uint32_t ChartStrings(bool hasBlock, int blockInstrument, int blockStrings);

// Base MIDI of extra string 4 (23) or 5 (48) when strings includes it, else kNoBase. Inline and integer only,
// because the light-mode pitch callbacks call it.
inline int ExtraBase(uint32_t string, uint32_t strings) {
    if (strings > 6 || string < kStockStrings || string >= strings) {
        return kNoBase;
    }

    return string == 4 ? kBaseB : kBaseC;
}

constexpr uintptr_t kSongTuning = 0x110;  // SNG song: tuning vector, S4 passes song + 0x110

// In local co-op S4 runs once per player on that player's detector. Each setup is kept per detector, so a guitar
// player's setup doesn't clear the bass player's mode. A setup more than kRoundMs older than a new one is from an
// earlier song and is dropped. HYPOTHESIS: the players' setups of one song run back to back.
constexpr int kPlayers = 2;
constexpr uint32_t kRoundMs = 5000;

struct Setup {
    const void* det;   // the player's detector
    uint32_t strings;  // 5 or 6 for an extended bass, else 0
    int instrument;    // 2 = bass
    uint32_t ms;       // GetTickCount of the setup
    uint32_t chart;    // 5 or 6 if the chart is an extended bass, also on a guitar detector
};

struct Players {
    Setup p[kPlayers];
};

// Records det's setup at ms and drops setups of an earlier song. chart is at least strings.
void SetupPlayer(Players& t, const void* det, int instrument, uint32_t strings, uint32_t ms, uint32_t chart = 0);
// The extended-bass string count set up on det, 0 for none.
uint32_t StringsOf(const Players& t, const void* det);
// The largest extended-bass string count of this song's players, 0 for none.
uint32_t MaxStrings(const Players& t);
// The largest extended-bass chart of this song's players, Emulated Bass included.
uint32_t MaxChartStrings(const Players& t);
// Whether a player plays a guitar chart, meaning a guitar detector without an extended-bass chart. A stock bass
// chart in Emulated Bass counts too, because nothing marks it as bass here.
bool AnyGuitar(const Players& t);

// The lowest open note of an active song, lowered to base + tuning of every extra string.
int Lowest(int stock, const int16_t tuning[6], uint32_t strings);

// The low B's bend follows the detected pitch, read through 0x4EA090 in Rnd_Note_UpdateInProgress. A failed read or
// a negative value releases the bend at full speed. At B0..F#1 (31-46 Hz) the tracker drops out or falls back to the
// unbent note for single frames, so the string snapped back and the bend never showed. With a real bass it also
// loses the decaying low B for long stretches. BendHold keeps the last good reading while the note lasts. A reading
// more than kBendDrop lower only counts after it stays down for kBendReleaseSec. Rises count at once.
constexpr float kBendReleaseSec = 0.15f;  // song seconds a lower reading must last to release
constexpr float kBendDrop = 0.75f;        // semitones, a larger fall is a dropout until it lasts

struct BendHold {
    const void* note = nullptr;  // a new note starts over
    float semis = 0.0f;          // the held reading
    float time = 0.0f;           // song time of the last read
    float lowSince = -1.0f;      // since when the readings are below the held one, -1 if they aren't
    bool valid = false;
    // Per-note counts for the log.
    uint32_t reads = 0, missed = 0, low = 0;
    float gapSince = -1.0f, longestGap = 0.0f, peak = 0.0f;
};

// One read of the bend. ok says the stock read succeeded and now is the song time. Returns whether the read counts
// as successful. *semis may be replaced by the held value.
bool HoldBend(BendHold& h, const void* note, bool ok, float* semis, float now);

}  // namespace rsxrbass

extern "C" {
// 0 = off, else 5 or 6 for the largest extended bass of this song's players. The per-note pitch callbacks read it
// without a lock. They only ask about strings 4 and 5, which only an extended bass plays.
__declspec(dllexport) extern volatile uint32_t g_rsxr_bass_strings;
// The players' setups. Written by the game thread.
__declspec(dllexport) extern rsxrbass::Players g_rsxr_bass_players;
}

// S4 binds or clears the mode for the song whose SNG tuning vector is tuning (song + 0x110, CONFIRMED at 0x7DF0CC)
// on detector det. Returns the song's bass string count, 0 = stock. Never throws.
uint32_t RsxrBass_OnSong(const void* det, const void* tuning, int detInstrument) noexcept;
// The bass string count set up on this detector, 0 for none or another detector.
uint32_t RsxrBass_DetectorStrings(const void* det) noexcept;
