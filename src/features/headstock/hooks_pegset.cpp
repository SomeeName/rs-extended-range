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

// The PegSet glue that the PS* hooks call, and N5's per-frame step. PSC1 and PSL2 run on loader jobs and touch only
// the PegSet and the counters, with no Win32 call and no C++ exception frame.

namespace {
using namespace rsxrhead;

uint8_t* PegSetOf(uint8_t* guitar) {
    uint8_t* head = Rsxr_SafeRead<uint8_t*>(guitar, kGuitarHead);

    return head ? UncheckedField<uint8_t*>(head, kHeadPegs) : nullptr;
}

uint8_t* ColourManager() {  // *X_CM, null before the game made it
    return g_rsxr_colormgr ? *reinterpret_cast<uint8_t**>(g_rsxr_colormgr) : nullptr;
}

uint8_t& Loaded(uint8_t* ps) {
    return UncheckedField<uint8_t>(ps, kTail + 1);
}

// Seats for extra pegs on a frame without their locators (issue #511).
constexpr uint32_t kNodeCopy = 0xC0;  // NiAVObject up to its world transform
constexpr uint32_t kNodeRefs = 0x04;
constexpr uint32_t kNodeWorldPos = 0xA4;    // read by Rnd_PegSet_ApplyTransforms
constexpr uint32_t kSeatRefs = 0x10000000;  // the game's releases never bring it to 0
volatile long g_logSeat = 0;

bool IsSeat(const uint8_t* locator) {
    uint32_t refs = 0;

    return locator && Rsxr_SafeCopy(&refs, locator + kNodeRefs, sizeof refs) && refs >= kSeatRefs / 2;
}

// The pegs the frame has its own locators for, 6 on a stock guitar frame and 4 on a bass frame.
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

// The last frame peg's world position and the step past it. False unless the frame slots sit in one line. `placed`
// tells whether the frame's locators have world positions yet.
bool StockLine(uint8_t* ps, int n, float tip[3], float step[3], uint8_t** tipNode, bool* placed = nullptr) {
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

    if (placed) {
        *placed = LocatorsPlaced(pos, n);
    }

    return InLineStep(pos, n, step);
}

// A seat is the last frame peg's locator moved `k` peg steps further along the line.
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

// Each extra slot whose peg found no locator gets a locator of its own, so stock placement, layer, fades and letters
// treat it like any other peg. The copy is never in the scene graph, and PSS1 moves it with the last frame peg. The
// few bytes stay allocated. Game thread.
void SeatExtraPegs(uint8_t* ps, int frame) {
    float tip[3], step[3];
    uint8_t* tipNode = nullptr;
    bool placed = true;

    if (!StockLine(ps, frame, tip, step, &tipNode, &placed)) {
        if (placed && RsxrLog_Once(&g_logSeat)) {  // unplaced locators get another try next frame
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
    GamePegSetCall(g_rsxr_fn_pegplace, ps);  // over the raised count
    GamePegSetCall(g_rsxr_fn_peglayer, ps);  // as 0x58DD20 does
    // The extra pegs join the PegSet's fade state with the stock per-peg fade call.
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
                     ps, reinterpret_cast<void*>(uintptr_t(target)), by);  // %u reads the pointer-sized count
    }

    return true;
}
}  // namespace

// PSS1. Rnd_PegSet_ApplyTransforms is about to place the pegs. The extra seats follow the last frame peg here.
extern "C" __declspec(dllexport) void __cdecl Rsxr_PegSetPlace(uint8_t* ps) {
    if (!IsNative(ps)) {
        return;
    }

    const unsigned count = UncheckedField<uint16_t>(ps, kPegCount);
    float tip[3], step[3];
    uint8_t* tipNode = nullptr;
    int line = -1;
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

// PSC1 and PSL2 run inside the guitar load's resource jobs. They only touch the PegSet and counters, and N5 logs.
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
void LogLoads() {  // N5 logs the loads PSL2 recorded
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

    UncheckedField<uint32_t>(slot, kSlotNamed) = 2 + index;  // 2..7 are strings 0..5 at 0x59BF80, 8 and 9 ours
}

void RsxrHead_TrackColourPlayer(uint8_t* session) {
    uint8_t* guitar = session ? UncheckedField<uint8_t*>(session, kSessionGuitar) : nullptr;
    uint8_t* ps = PegSetOf(guitar);
    const unsigned player = session ? UncheckedField<uint32_t>(session, kSessionPlayer) : 2;

    if (IsNative(ps) && player < 2) {
        ps[kColourPlayer] = uint8_t(player);
    }
}

namespace {
// The cached named colors follow the color manager.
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
    // Pegs without frame locators get seats past the last frame peg, before any raise.
    const int frame = FrameSlots(ps);

    if (g_rsxr_head_on && frame < kCapacity && Loaded(ps) > frame && !Slot(ps, frame)[0]) {
        SeatExtraPegs(ps, frame);
    }
    // C-lite. A guitar built with 7 or 8 strings raises its extra pegs once after the load and keeps them.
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
