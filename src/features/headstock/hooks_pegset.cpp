#include "features/colours/colours.h"
#include "features/headstock/assetload_scene.h"
#include "features/headstock/hooks.h"
#include "features/headstock/pegcolour.h"
#include "features/headstock/state.h"
#include "features/scene/scene.h"
#include "model/groups.h"
#include "platform/log.h"
#include "platform/safecopy.h"
#include <intrin.h>
#include <new>

// The PegSet glue: what PSC1 / PSL2 / PSN1 / PSN2 call, and N5's per-frame step (raise peg 7, refresh the cached peg
// colours). Game thread except PSC1 / PSL2 (the PegSet ctor / load of Rnd_Guitar_LoadStep,
// on resource-loader jobs): those touch only the PegSet and the counters, no Win32 call, no C++ exception frame.

namespace {
using namespace rsxrhead;

uint8_t* PegSetOf(uint8_t* guitar) {
    uint8_t* head = Rsxr_SafeRead<uint8_t*>(guitar, kGuitarHead);

    return head ? UncheckedField<uint8_t*>(head, kHeadPegs) : nullptr;
}

uint8_t* ColourManager() {  // *X_CM, null before the game made it
    return g_rsxr_colormgr ? *reinterpret_cast<uint8_t**>(g_rsxr_colormgr) : nullptr;
}

// ---- the active count: raise to 7 (8 on an 8-string guitar with the 8-peg model) ----
uint8_t& Loaded(uint8_t* ps) {
    return UncheckedField<uint8_t>(ps, kTail + 1);
}

// ---- seats for the extra pegs on a frame without their locators (the stock frames, issue #511; bass too) ----
constexpr uint32_t kNodeCopy = 0xC0;        // NiAVObject up to and including its world transform
constexpr uint32_t kNodeRefs = 0x04;        // NiRefObject reference count
constexpr uint32_t kNodeWorldPos = 0xA4;    // world translation (what Rnd_PegSet_ApplyTransforms reads)
constexpr uint32_t kSeatRefs = 0x10000000;  // the game's NiPointer releases never bring it to 0 (never freed)
volatile long g_logSeat = 0;

bool IsSeat(const uint8_t* locator) {
    uint32_t refs = 0;

    return locator && Rsxr_SafeCopy(&refs, locator + kNodeRefs, sizeof refs) && refs >= kSeatRefs / 2;
}

// The pegs the frame itself has locators for: the leading bound slots whose locator is the model's own (6 on a stock
// guitar frame, 4 on a stock bass frame, every loaded peg on the mod's frames).
int FrameSlots(uint8_t* ps) {
    int n = 0;

    while (n < kCapacity) {
        uint8_t* slot = Slot(ps, n);
        const uint8_t* locator = UncheckedField<uint8_t*>(slot, kSlotLocator);
        if (!slot[0] || !locator || IsSeat(locator)) {
            break;
        }

        ++n;
    }

    return n;
}

// The last frame peg's world position and the step past it; false unless the `n` frame slots sit on locators in one
// line (InLineStep).
bool StockLine(uint8_t* ps, int n, float tip[3], float step[3], uint8_t** tipNode) {
    float pos[kCapacity][3];

    if (n < 2 || n > kCapacity) {
        return false;
    }

    for (int s = 0; s < n; ++s) {
        *tipNode = UncheckedField<uint8_t*>(Slot(ps, s), kSlotLocator);
        if (!Rsxr_SafeCopy(pos[s], *tipNode + kNodeWorldPos, sizeof pos[s])) {
            return false;
        }
    }

    for (int i = 0; i < 3; ++i) {
        tip[i] = pos[n - 1][i];
    }

    return InLineStep(pos, n, step);
}

// A seat = the last frame peg's locator (its world rotation) moved `k` peg steps further along the line.
bool PlaceSeat(uint8_t* seat, const uint8_t* tipNode, const float tip[3], const float step[3], float k) {
    if (!Rsxr_SafeCopy(seat, tipNode, kNodeCopy)) {
        return false;
    }

    *reinterpret_cast<uint32_t*>(seat + kNodeRefs) = kSeatRefs;
    float* p = reinterpret_cast<float*>(seat + kNodeWorldPos);

    for (int i = 0; i < 3; ++i) {
        p[i] = tip[i] + k * step[i];
    }

    return true;
}

// Each extra slot whose peg is loaded but found no locator gets a locator of its own (PlaceSeat), so the stock
// placement, render layer, fades and tuner letters treat it like any other peg. The copy is never part of the scene
// graph: PSS1 moves it with the last frame peg whenever the game places the pegs. The few bytes per load stay
// allocated (the game only ever releases it). Game thread (N5).
void SeatExtraPegs(uint8_t* ps, int frame) {
    float tip[3], step[3];
    uint8_t* tipNode = nullptr;

    if (!StockLine(ps, frame, tip, step, &tipNode)) {
        if (RsxrLog_Once(&g_logSeat)) {
            Rsxr_HeadLog("headstock: PegSet %p: the frame has locators for %u pegs only and they are not in line "
                         "(3+3 or 2+2): no seat for the extra pegs",
                         ps, reinterpret_cast<void*>(uintptr_t(frame)), nullptr);
        }

        return;
    }

    unsigned seated = 0;

    for (int s = frame; s < Loaded(ps) && s < kCapacity; ++s) {
        uint8_t* slot = Slot(ps, s);
        if (slot[0] || !UncheckedField<uint8_t*>(slot, kSlotEntity) || UncheckedField<uint8_t*>(slot, kSlotLocator)) {
            break;
        }

        uint8_t* seat = new (std::nothrow) uint8_t[kNodeCopy];

        if (!seat || !PlaceSeat(seat, tipNode, tip, step, float(s - (frame - 1)))) {
            delete[] seat;
            break;
        }

        UncheckedField<uint8_t*>(slot, kSlotLocator) = seat;
        slot[0] = 1;
        ++seated;
    }

    if (seated && RsxrLog_Upto(&g_head.logRaise, 6)) {
        Rsxr_HeadLog("headstock: PegSet %p: the frame has too few peg locators, %u extra pegs seated past the tip", ps,
                     reinterpret_cast<void*>(uintptr_t(seated)), nullptr);
    }
}

bool Raise(uint8_t* ps, const char* by) {
    const unsigned count = UncheckedField<uint16_t>(ps, kPegCount);
    if (count >= 7) {
        return true;
    }

    const unsigned target = ReadyCount(ps);

    if (count != 6 || !UncheckedField<uint8_t>(ps, kPegLoaded) || target <= unsigned(kStockSlots)) {
        if (Loaded(ps) >= 7 && RsxrLog_Once(&g_head.logNoSlot)) {
            Rsxr_HeadLog("headstock: PegSet %p: no 7th peg to show (slot 6 %s; the model has no Locator_Peg_7?)", ps,
                         Slot(ps, kStockSlots)[0] ? "taken" : "NOT taken: the stock binder 0x59C980 found no locator",
                         nullptr);
        }

        return false;
    }

    UncheckedField<uint16_t>(ps, kPegCount) = uint16_t(target);
    GamePegSetCall(g_rsxr_fn_pegplace, ps);  // Rnd_PegSet_ApplyTransforms over the raised count
    GamePegSetCall(g_rsxr_fn_peglayer, ps);  // the render layer, as 0x58DD20 does
    // The extra pegs join the PegSet's current fade state, with the call the stock fade loops make per peg.
    const bool out = UncheckedField<uint8_t>(ps, kPegFadedOut) != 0, in = UncheckedField<uint8_t>(ps, kPegFadedIn) != 0;

    for (unsigned s = kStockSlots; s < target; ++s) {
        uint8_t* peg = UncheckedField<uint8_t*>(Slot(ps, int(s)), kSlotEntity);

        GameShowEntity(peg, 1);
        if (out) {
            GameFade(g_rsxr_fn_fadeout, peg, 0.01f);
        } else if (in) {
            GameFade(g_rsxr_fn_fadein, peg, kRaiseFadeIn);
        }
    }

    _InterlockedIncrement(&g_head.active7);

    if (RsxrLog_Upto(&g_head.logRaise, 6)) {
        Rsxr_HeadLog(in || out
                         ? "headstock: PegSet %p: %u pegs active (%s), the extra pegs join the PegSet's fade state"
                         : "headstock: PegSet %p: %u pegs active (%s), the extra pegs (no fade requested yet)",
                     ps, reinterpret_cast<void*>(uintptr_t(target)), by);  // 32-bit: %u reads the pointer-sized count
    }

    return true;
}
}  // namespace

// ---- stub entry points ----
// PSS1: Rnd_PegSet_ApplyTransforms is about to place the active pegs on their locators' world transforms. The game
// keeps its locators' world transforms current; the seats of the extra pegs follow the last frame peg here.
extern "C" __declspec(dllexport) void __cdecl Rsxr_PegSetPlace(uint8_t* ps) {
    if (!IsNative(ps)) {
        return;
    }

    const unsigned count = UncheckedField<uint16_t>(ps, kPegCount);
    float tip[3], step[3];
    uint8_t* tipNode = nullptr;
    int line = -1;  // StockLine, once a seat needs it
    const int frame = FrameSlots(ps);

    for (unsigned s = unsigned(frame); s < count && s < unsigned(kCapacity); ++s) {
        uint8_t* seat = UncheckedField<uint8_t*>(Slot(ps, int(s)), kSlotLocator);
        if (!IsSeat(seat)) {
            continue;
        }

        if (line < 0) {
            line = StockLine(ps, frame, tip, step, &tipNode) ? 1 : 0;
        }
        if (line) {
            PlaceSeat(seat, tipNode, tip, step, float(int(s) - (frame - 1)));
        }
    }
}

extern "C" void __cdecl Rsxr_PegSetCtor(uint8_t* ps) {
    if (!ps) {
        return;
    }

    InitTail(ps);
    _InterlockedIncrement(&g_head.ctors);
}

// PSC1 / PSL2 run inside the resource jobs of the guitar load: they only touch the PegSet and
// counters; N5 logs (LogLoads).
extern "C" void __cdecl Rsxr_PegSetLoaded(uint8_t* ps) {
    if (!IsNative(ps)) {
        return;
    }

    const unsigned loaded = UncheckedField<uint16_t>(ps, kPegCount);

    LoadedCounts(ps);

    for (unsigned s = kStockSlots; s < loaded && s < unsigned(kCapacity); ++s) {
        GameShowEntity(UncheckedField<uint8_t*>(Slot(ps, int(s)), kSlotEntity), 0);  // the take showed it (0x595B99)
    }

    if (loaded >= 7) {
        _InterlockedIncrement(&g_head.loads7);
    }
    LoadRec r{reinterpret_cast<uintptr_t>(ps), loaded, Slot(ps, kStockSlots)[0] ? 1u : 0u};

    g_head.loads.Push(r);
}

namespace {
void LogLoads() {  // N5, game thread: the loads PSL2 recorded since the last frame
    LoadRec r;

    for (;;) {
        const LoadRing::Result res = g_head.loads.Pop(r);
        if (res == LoadRing::Empty) {
            break;
        }
        if (res == LoadRing::Dropped || !RsxrLog_Upto(&g_head.logLoad, 8)) {
            continue;
        }

        Rsxr_HeadLog(r.loaded >= 7 ? "headstock: PegSet %p loaded %u pegs natively (slot 6 %s), 6 active"
                                   : "headstock: PegSet %p loaded %u pegs (the instrument's count)",
                     reinterpret_cast<void*>(r.ps), reinterpret_cast<void*>(uintptr_t(r.loaded)),
                     r.slot6 ? "taken, on its Locator_Peg_7" : "not taken: no Locator_Peg_7 in the model");
    }

    if (g_head.ctors && RsxrLog_Once(&g_head.logCtor)) {
        Rsxr_HeadLog("headstock: PegSets constructed natively so far: %u (8 slots, pegColor at +14Ch, size 1D4h)",
                     reinterpret_cast<void*>(uintptr_t(g_head.ctors)), nullptr, nullptr);
    }
}
}  // namespace

extern "C" void __cdecl Rsxr_PegNamed(uint8_t* session, uint32_t index) {
    uint8_t* guitar = session ? UncheckedField<uint8_t*>(session, kSessionGuitar) : nullptr;
    uint8_t* ps = PegSetOf(guitar);
    if (!IsNative(ps) || index >= unsigned(kCapacity) || index >= UncheckedField<uint16_t>(ps, kPegCount)) {
        return;
    }

    uint8_t* slot = Slot(ps, int(index));
    if (!slot[0]) {
        return;
    }

    float rgb[3];
    float palette[6];

    if (!NamedColour(ColourManager(), UncheckedField<uint32_t>(session, kSessionPlayer),
                     rsxrpegcolour::ExtraPalette(index, palette), rgb)) {
        return;
    }

    for (int i = 0; i < 3; ++i) {
        UncheckedField<float>(slot, kSlotRgb + 4 * uint32_t(i)) = rgb[i];
    }

    UncheckedField<uint32_t>(slot, kSlotNamed) =
        2 + index;  // string colour index (2..7 = strings 0..5 at 0x59BF80; 8, 9 ours)
}

void RsxrHead_TrackColourPlayer(uint8_t* session) {
    uint8_t* guitar = session ? UncheckedField<uint8_t*>(session, kSessionGuitar) : nullptr;
    uint8_t* ps = PegSetOf(guitar);
    const unsigned player = session ? UncheckedField<uint32_t>(session, kSessionPlayer) : 2;

    if (IsNative(ps) && player < 2) {
        ps[kColourPlayer] = uint8_t(player);
    }
}

// ---- per frame ----
namespace {
// The cached named colours of a native PegSet follow the colour manager (palette / colour-blind mode changes).
void RefreshColours(uint8_t* ps) {
    const uint8_t* manager = ColourManager();
    const unsigned changed = rsxrpegcolour::Refresh(ps, manager, ps[kColourPlayer]);

    if (changed && g_head.colourLogs < 8) {
        ++g_head.colourLogs;
        RsxrLog("pegcolour: refreshed %u cached peg colour(s), player %u (manager %p, PegSet %p)", changed,
                unsigned(ps[kColourPlayer]), static_cast<const void*>(manager), static_cast<void*>(ps));

        for (unsigned s = 0; s < UncheckedField<uint16_t>(ps, kPegCount); ++s) {
            uint8_t* slot = Slot(ps, int(s));

            if (slot[0] && UncheckedField<uint32_t>(slot, kSlotNamed) >= 2) {
                RsxrLog("pegcolour: selected slot %u name %u RGB %.3f/%.3f/%.3f outline phase %.3f/%.3f", s,
                        UncheckedField<uint32_t>(slot, kSlotNamed), UncheckedField<float>(slot, kSlotRgb),
                        UncheckedField<float>(slot, kSlotRgb + 4), UncheckedField<float>(slot, kSlotRgb + 8),
                        UncheckedField<float>(slot, 0x20), UncheckedField<float>(slot, 0x24));
            }
        }
    }
}
}  // namespace

void RsxrHead_Frame(uint8_t* guitar, bool want) {
    if (!g_rsxr_native_pegset) {
        return;
    }

    LogLoads();
    uint8_t* ps = PegSetOf(guitar);
    if (!IsNative(ps) || !UncheckedField<uint8_t>(ps, kPegLoaded)) {
        return;
    }

    RefreshColours(ps);
    // Pegs the frame has no locators for (a 7/8-string guitar or a 5/6-string bass on a stock frame) get seats past
    // the last frame peg, before any raise so the raised count finds them bound.
    const int frame = FrameSlots(ps);

    if (g_rsxr_head_on && frame < kCapacity && Loaded(ps) > frame && !Slot(ps, frame)[0]) {
        SeatExtraPegs(ps, frame);
    }
    // C-lite: a guitar built with 7 or 8 strings keeps its extra pegs for its whole life (raised once, after the
    // load completed: the extra slots are loaded for every guitar but active, i.e. in the stock loops, only on these).
    if (want && Loaded(ps) >= 7 && UncheckedField<uint16_t>(ps, kPegCount) == 6 && g_rsxr_head_on) {
        Raise(ps, "N5: the guitar was built with 7 or 8 strings");
    }
}

void RsxrHead_Stats(RsxrHeadStats* out) {
    RsxrHeadStats st{};

    st.pegsets = int(g_head.ctors);
    st.loaded7 = int(g_head.loads7);
    st.active7 = int(g_head.active7);
    *out = st;
}

void RsxrHead_ResetLog() {
    for (volatile long* f : {&g_head.logCtor, &g_head.logLoad, &g_head.logRaise, &g_head.logNoSlot}) {
        _InterlockedExchange(f, 0);
    }
}
