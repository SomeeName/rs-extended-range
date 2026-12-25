#include "features/nslot/match.h"
#include "features/pitch/pitch.h"
#include "model/instrument.h"
#include "platform/field.h"
#include "platform/seh.h"
#include <windows.h>
#include <cstring>
#include <utility>

extern "C" __declspec(dllexport) uintptr_t g_rsxr_fn_msort = 0, g_rsxr_fn_mins1 = 0, g_rsxr_fn_mins2 = 0,
                                           g_rsxr_fn_mcmp = 0, g_rsxr_matcher_table = 0;
extern "C" __declspec(dllexport) uintptr_t g_rsxr_match_misses = 2;

namespace {
volatile LONG g_stock6 = 0, g_portN = 0, g_portHits = 0;

// The candidate vector element of the stock matcher (12 bytes): MIDI bin, summed strength and an unused byte.
struct Cand {
    int32_t bin;
    float s;
    uint32_t pad;
};

// The stock sort sequence of 0x4E7B30 (0x4E802D..0x4E8078) over v[0..127). First std::sort's introsort loop
// 0x4E3EE0 (cdecl first, last, 0, depth 2*log2(127) = 12, comparator 0x4E1940 = descending strength), then the
// insertion sorts 0x4E86B0 (EDI = first, [esp+4] = first + 16) and 0x4E45A0 (cdecl first + 16, last). v[127] stays
// where it is, as in stock.
void GameSort(Cand* v, const rsxrmatch::Game& g) {
    const uintptr_t s = g.sort, i1 = g.ins1, i2 = g.ins2, c = g.cmp;

    __asm {
        push ebx
        push edi
        mov edx, v
        lea ebx, [edx+5F4h]
        push c
        push 12
        push 0
        push ebx
        push edx
        call s
        add esp, 14h
        mov edi, v
        lea eax, [edi+0C0h]
        push eax
        call i1
        add esp, 4
        lea eax, [edi+0C0h]
        push ebx
        push eax
        call i2
        add esp, 8
        pop edi
        pop ebx
    }
}

// M * c > U exactly as stock evaluates it. FLD float M, FMUL double c at the thread's x87 precision, then compare
// with float U (TEST AH,41h means not below, not equal and ordered).
bool ScaledGreater(float m, double c, float u) {
    unsigned short sw;

    __asm {
        fld u
        fld m
        fmul c
        fcompp
        fnstsw ax
        mov sw, ax
    }

    return (sw & 0x4100) == 0;
}

// Whether the matcher's detector is set up for a bass.
bool OnBass(const uint8_t* matcher) {
    using rsxrmem::UncheckedRead;
    const auto* det = UncheckedRead<const uint8_t*>(matcher, rsxr::kMatcherDetector);

    return det && rsxr::IsBassKind(UncheckedRead<int32_t>(det, rsxr::kDetInstrument));
}
}  // namespace

namespace rsxrmatch {

bool OctaveDyad(const int32_t* in, int n) {
    int count = 0, first = 0;
    bool octave = false;

    for (int i = 0; i < n; ++i) {
        const int v = in[i];
        if (v <= 0) {
            continue;
        }

        ++count;
        if (first <= 0) {
            first = v;
        } else if (first + 12 == v) {
            octave = true;
        } else {
            return false;
        }
    }

    return octave && count == 2;
}

bool OrderExtraOctave(int32_t* in, int n) {
    int first = -1, second = -1;

    for (int i = 0; i < n; ++i) {
        if (in[i] <= 0) {
            continue;
        }
        if (second >= 0) {
            return false;  // three notes
        }

        (first < 0 ? first : second) = i;
    }

    if (second < int(rsxr::kStockBassStrings) || in[first] != in[second] + 12) {
        return false;
    }

    std::swap(in[first], in[second]);

    return true;
}

bool LowChord(const int32_t* in, int n) {
    int count = 0, low = 0x80;

    for (int i = 0; i < n; ++i) {
        bool repeat = false;

        for (int j = 0; j < i; ++j) {
            repeat = repeat || in[j] == in[i];
        }

        if (in[i] < 0 || repeat) {
            continue;
        }

        ++count;
        if (in[i] > 0 && in[i] < low) {
            low = in[i];
        }
    }

    return count >= 2 && count <= 3 && low < kLowOctave;
}

bool Compact6(const int32_t* in, int n, int32_t* out6) {
    int k = 0;

    for (int i = 0; i < 6; ++i) {
        out6[i] = -1;
    }

    for (int i = 0; i < n; ++i) {
        if (in[i] < 0) {
            continue;
        }
        if (k == 6) {
            return false;
        }

        out6[k++] = in[i];
    }

    return true;
}

namespace {

// Dedupe against the input (0x4E7B5B): a repeated value becomes -1. Returns the targets left.
int Dedupe(const int32_t* in, int n, int32_t* loc) {
    for (int i = 0; i < n; ++i) {
        loc[i] = in[i];

        for (int j = 0; j < i; ++j) {
            if (in[i] == in[j]) {
                loc[i] = -1;
                break;
            }
        }
    }

    int active = 0;

    for (int i = 0; i < n; ++i) {
        active += loc[i] > -1;
    }

    return active;
}

// With three or fewer targets the lowest one (< 65) matches on its fundamental only (special row). Returns that
// target, -1 if the lowest is 65 or higher, and 0x80 with more than three targets.
int32_t SpecialTarget(const int32_t* loc, int n, int active) {
    int32_t low = 0x80;

    if (active <= 3) {
        for (int i = 0; i < n; ++i) {
            if (loc[i] > 0 && loc[i] < low) {
                low = loc[i];
            }
        }

        if (low >= 0x41) {
            low = -1;
        }
    }

    return low;
}

// The summed peak strength per MIDI bin of the detector frame `hist` frames back.
void FrameBins(const uint8_t* m, int hist, float* bins) {
    const uint8_t* input = *reinterpret_cast<uint8_t* const*>(m);
    const uint8_t* h = *reinterpret_cast<uint8_t* const*>(input + 4);
    if (*reinterpret_cast<const int32_t*>(h + 0xDC8) <= 0) {
        return;
    }

    int idx = *reinterpret_cast<const int32_t*>(h + 0xDBC);

    for (int k = hist; k > 0; --k) {
        if (--idx < 0) {
            idx = *reinterpret_cast<const int32_t*>(h + 0xDC0) - 1;
        }
    }

    uint8_t fr[2000];

    std::memcpy(fr, *reinterpret_cast<uint8_t* const*>(h + 0xDB8) + static_cast<intptr_t>(idx) * 2000, 2000);
    float level;

    std::memcpy(&level, fr + 0x700, 4);

    if (level > -55.0) {  // FCOMP double -55.0, TEST AH,41h: not taken when NaN
        int32_t peaks;

        std::memcpy(&peaks, fr + 0xBC, 4);

        for (int k = 0; k < peaks; ++k) {
            int32_t b;
            float s;

            std::memcpy(&b, fr + 0x1C + 8 * k, 4);
            std::memcpy(&s, fr + 0x20 + 8 * k, 4);
            if (b > -1 && b < 128) {
                bins[b] = s + bins[b];
            }
        }
    }
}

int CountFound(const int32_t* cnt, int n) {
    int found = 0;

    for (int i = 0; i < n; ++i) {
        found += cnt[i] > 0;
    }

    return found;
}

// The strength the targets' rows matched and did not match, and how many fundamentals matched.
struct Score {
    float matched = 0.0f, unmatched = 0.0f;
    int fund = 0;
};

// Walks the sorted candidates, strongest first, until the strength runs out or every target is found. cnt[i] counts
// the candidates on target i's row.
Score ScoreCandidates(const Cand* v, const int32_t* const* row, int n, int active, int32_t* cnt) {
    Score r;

    for (int e = 0; e < 128; ++e) {
        const float s = v[e].s;
        if (!(0.0f < s) && !(s != s)) {
            break;  // FCOM 0.0 with s: continue while 0 < s or unordered
        }

        bool hit = false;

        for (int i = 0; i < n; ++i) {
            if (!row[i]) {  // no row when loc[i] is -1 or outside the table (MatchN)
                continue;
            }

            for (int k = 0; k < 6; ++k) {
                if (row[i][k] == v[e].bin) {
                    if (k == 0) {
                        ++r.fund;
                    }
                    r.matched = s + r.matched;
                    ++cnt[i];
                    hit = true;
                }
            }
        }

        if (CountFound(cnt, n) == active) {
            break;
        }

        if (!hit) {
            r.unmatched = s + r.unmatched;
        }
    }

    return r;
}

// The float 0.2f widened to double. With some targets missing, a chord passes when unmatched < 0.2 x matched.
constexpr double kMissingRatio = 0.20000000298023224;

// The stock acceptance rule per target count over the found targets and the matched / unmatched strength.
int Verdict(int active, int found, const Score& r, int tol, int misses) {
    const bool less = r.unmatched < r.matched;
    if (active == 6) {
        return (found >= 6 - tol && less) || (found == 5 - tol && ScaledGreater(r.matched, kMissingRatio, r.unmatched));
    }
    if (active == 5) {
        return (found >= 5 - tol && less) || (found == 4 - tol && ScaledGreater(r.matched, kMissingRatio, r.unmatched));
    }
    // Only the port sees seven or eight targets. Stock has no case for them, and its branch below would require every
    // target. [chords] wide_misses (g.misses, default 2) allows up to that many missing targets with the five/six
    // target rule. Either all are found and unmatched is less than matched strength, or at most g.misses are
    // missing and unmatched < 0.2 x matched.
    if (active >= 7 && misses > 0) {
        return (found >= active - tol && less) || (found < active - tol && found >= active - misses - tol &&
                                                   ScaledGreater(r.matched, kMissingRatio, r.unmatched));
    }

    return r.fund == active || (found >= active - tol && less);
}

}  // namespace

namespace {
// The note alone, one row per MIDI note.
struct NoteRows {
    int32_t row[kMidiNotes][kTableColumns];

    constexpr NoteRows() : row() {
        for (int note = 0; note < kMidiNotes; ++note) {
            row[note][0] = note;
        }
    }
};

constexpr NoteRows kNoteRows;
}  // namespace

const int32_t* TableRow(uintptr_t table, int32_t midi) {
    if (!table || midi < 0 || midi >= kMidiNotes) {
        return nullptr;
    }

    if (midi < kTableFirst || midi >= kTableFirst + kTableRows) {
        return kNoteRows.row[midi];
    }

    return reinterpret_cast<const int32_t*>(table + kTableColumns * sizeof(int32_t) *
                                                        static_cast<uintptr_t>(midi - kTableFirst));
}

int MatchN(const uint8_t* m, const int32_t* in, int n, int tol, int hist, const Game& g) {
    if (n > kMaxTargets) {
        n = kMaxTargets;
    }

    int32_t loc[kMaxTargets];
    const int active = Dedupe(in, n, loc);
    const int32_t low = SpecialTarget(loc, n, active);
    int32_t special[6] = {0, 0, 0, 0, 0, 0};

    if (low > 0 && low < 0x41) {
        special[0] = low;
        if (low < g.lowOctave) {
            special[1] = low + 12;
        }
    }

    const int32_t* row[kMaxTargets] = {};
    int32_t cnt[kMaxTargets];

    for (int i = 0; i < n; ++i) {
        cnt[i] = -1;

        if (loc[i] > -1) {
            row[i] = loc[i] == low ? special : TableRow(g.table, loc[i]);
            cnt[i] = row[i] ? 0 : -1;
        }
    }

    float bins[128] = {};

    FrameBins(m, hist, bins);
    Cand v[128];

    for (int b = 0; b < 128; ++b) {
        v[b] = Cand{b, bins[b], 0};
    }

    GameSort(v, g);
    const Score r = ScoreCandidates(v, row, n, active, cnt);
    const int found = CountFound(cnt, n);

    if (OnBass(m) && OctaveDyad(in, n) && m[0x54] && found >= 1 &&
        ScaledGreater(r.matched, 0.30000001192092896, r.unmatched)) {
        return 1;
    }

    return Verdict(active, found, r, tol, g.misses);
}

}  // namespace rsxrmatch

namespace {
rsxrmatch::Game Bound() {
    rsxrmatch::Game g;

    g.sort = g_rsxr_fn_msort;
    g.ins1 = g_rsxr_fn_mins1;
    g.ins2 = g_rsxr_fn_mins2;
    g.cmp = g_rsxr_fn_mcmp;
    g.table = g_rsxr_matcher_table;
    g.misses = static_cast<int>(g_rsxr_match_misses);

    return g;
}
}  // namespace

extern "C" int __cdecl RsxrNs_MatchPort(const uint8_t* matcher, const int32_t* in, int n, int tol, int hist) {
    return rsxrmatch::MatchN(matcher, in, n, tol, hist, Bound());
}

namespace {
// The port behind an SEH guard, where a fault counts as "not matched". It is kept out of RsxrNs_DetectChord so the
// compaction path, which the emulator tests run, has no SEH frame.
__declspec(noinline) int PortGuarded(const uint8_t* matcher, const int32_t* in8, int tol, int hist, bool low) {
    rsxrmatch::Game g = Bound();

    if (low) {
        g.lowOctave = rsxrmatch::kLowOctave;
    }

    __try {
        return rsxrmatch::MatchN(matcher, in8, rsxrmatch::kMaxTargets, tol, hist, g);
    } __except (Rsxr_FaultFilter(GetExceptionCode())) {
        return 0;
    }
}
}  // namespace

extern "C" int __cdecl RsxrNs_DetectChord(const uint8_t* matcher, const int32_t* in8, int tol, int hist,
                                          int32_t* out6) {
    int32_t ordered[rsxrmatch::kMaxTargets];

    std::memcpy(ordered, in8, sizeof ordered);

    if (OnBass(matcher) && rsxrmatch::OrderExtraOctave(ordered, rsxrmatch::kMaxTargets)) {
        in8 = ordered;
    }

    const bool low = rsxrmatch::LowChord(in8, rsxrmatch::kMaxTargets);

    if (!low && rsxrmatch::Compact6(in8, rsxrmatch::kMaxTargets, out6)) {
        InterlockedIncrement(&g_stock6);
        return -1;
    }

    const int r = PortGuarded(matcher, in8, tol, hist, low);

    InterlockedIncrement(&g_portN);
    if (r) {
        InterlockedIncrement(&g_portHits);
    }

    return r;
}

RsxrMatchStats RsxrNs_MatchStats(bool reset) {
    RsxrMatchStats s;

    s.stock6 = reset ? InterlockedExchange(&g_stock6, 0) : InterlockedCompareExchange(&g_stock6, 0, 0);
    s.portN = reset ? InterlockedExchange(&g_portN, 0) : InterlockedCompareExchange(&g_portN, 0, 0);
    s.portHits = reset ? InterlockedExchange(&g_portHits, 0) : InterlockedCompareExchange(&g_portHits, 0, 0);

    return s;
}
