// Per frame (from N5, Rsxr_GuitarFrame, game thread): shows or hides the added string objects of a native GuitarStrings
// by raising or lowering its active count (strings.h "Counts").
#include "features/headstock/headstock.h"
#include "features/strings/hooks.h"
#include "model/instrument.h"
#include "model/slots.h"
#include "model/stringcolour.h"
#include "model/switches.h"
#include "platform/log.h"

using namespace rsxrgs;

namespace {
// Shown again; its fade state = the strings' (+39h faded in, +38h faded out, else still un-faded like them: the
// coming stock FadeIn covers it, it is in the active count now).
void ShowLikeStrings(uint8_t* gs, uint8_t* obj) {
    if (uint8_t* e = Entity(obj)) {
        GameShow(e, 1);
        if (UncheckedRead<uint8_t>(gs, kGsFadedIn)) {
            GameFade(e, true, rsxrhead::kRaiseFadeIn);
        } else if (UncheckedRead<uint8_t>(gs, kGsFadedOut)) {
            GameFade(e, false, 0.05f);
        }
    }
}

// Culls a string and its ghost (the ghost also leaves the scene).
void Hide(uint8_t* main, uint8_t* ghost) {
    if (uint8_t* e = Entity(main)) {
        GameShow(e, 0);
    }

    if (uint8_t* e = Entity(ghost)) {
        GameShow(e, 0);
        GameDetach(e, 1);
    }
}

// C-lite keeps the build count for gameplay; string7_line only changes the added objects' visibility.
// The first frame after a load starts from the stock width, so the added strings fade in with the stock ones.
void FrameBuildCount(uint8_t* guitar, uint8_t* gs, uint8_t* info) {
    const bool bass = rsxr::IsBassKind(UncheckedRead<uint8_t>(info, rsxr::kInfoKind));
    const uint8_t stock = uint8_t(rsxr::StockStrings(bass));
    const uint8_t now = g_rsxr_string7_on ? UncheckedRead<uint8_t>(info, kInfoActive) : stock;
    uint8_t& shown = UncheckedField<uint8_t>(gs, kTailShown);
    const uint8_t before = shown ? shown : stock;  // first frame: the stock width
    const bool loaded = UncheckedRead<uint8_t>(gs, kTailCulledGen) != UncheckedRead<uint8_t>(gs, kTailLoadGen);

    if (now != before && RsxrLog_Upto(&g_strings.logRaise, 6)) {
        RsxrLog("gsnative: guitar %p shows %u strings (was %u)", guitar, now, before);
    }

    for (int s = stock; s < int(rsxr::MaxSlots(bass)); ++s) {
        if (s < now) {
            if (s >= before || loaded) {
                ShowLikeStrings(gs, Child(gs, s, false));
            }
        } else if (s < before || loaded || !shown) {
            Hide(Child(gs, s, false), Child(gs, s, true));
        }
    }

    shown = now;
    UncheckedField<uint8_t>(gs, kTailCulledGen) = UncheckedRead<uint8_t>(gs, kTailLoadGen);
}

// Without the publication (a runtime loss of the Publish group) no string is added. A guitar that still shows more
// than it loads is lowered to that count after kLowerFrames frames, as the native PegSet does, and string 6 is culled
// after every load.
void FrameWithoutPublication(uint8_t* guitar, uint8_t* gs, uint8_t* info) {
    const uint8_t stock = UncheckedRead<uint8_t>(info, rsxr::kInfoStrings);
    const uint8_t loaded = UncheckedRead<uint8_t>(info, kInfoLoaded);
    const uint8_t before = UncheckedRead<uint8_t>(info, kInfoActive);
    const uint8_t lo = stock < loaded ? stock : loaded;
    uint8_t& unwanted = UncheckedField<uint8_t>(gs, kTailUnwanted);

    if (unwanted < kLowerFrames) {
        ++unwanted;
    }
    const uint8_t now = before > lo && unwanted < kLowerFrames ? before : lo;
    uint8_t* m6 = Child(gs, kStock, false);

    if (now < before) {
        UncheckedField<uint8_t>(info, kInfoActive) = now;
        _InterlockedIncrement(&g_strings.lowered);
        _InterlockedDecrement(&g_strings.active7);
        Hide(m6, Child(gs, kStock, true));
        if (RsxrLog_Upto(&g_strings.logLower, 6)) {
            RsxrLog("gsnative: guitar %p hides the 7th string (active %u -> %u)", guitar, before, now);
        }
    }

    // Inactive: the load's take un-culled string 6 (0x595B40); cull it after every load.
    if (now <= kStock && UncheckedRead<uint8_t>(gs, kTailCulledGen) != UncheckedRead<uint8_t>(gs, kTailLoadGen)) {
        UncheckedField<uint8_t>(gs, kTailCulledGen) = UncheckedRead<uint8_t>(gs, kTailLoadGen);
        if (uint8_t* e = Entity(m6)) {
            GameShow(e, 0);
        }
        if (RsxrLog_Upto(&g_strings.logLoad, 4)) {
            RsxrLog("gsnative: guitar %p loaded, 7th string culled (not shown)", guitar);
        }
    }
}
}  // namespace

uint8_t* RsxrGs_Active(uint8_t* gs, int s, bool ghost) {
    if (!g_rsxr_native_strings || !IsNative(gs) || s < kStock || s >= kCapacity) {
        return nullptr;
    }

    uint8_t* info = UncheckedRead<uint8_t*>(gs, kInfo);
    if (!RsxrGs_InfoNative(info) || UncheckedRead<uint8_t>(info, kInfoActive) <= s) {
        return nullptr;
    }

    uint8_t* obj = Child(gs, s, ghost);
    if (!obj || !Entity(obj) || !UncheckedRead<uint8_t>(obj, kObjLoaded)) {
        return nullptr;
    }

    return obj;
}

bool RsxrGs_Frame(uint8_t* guitar, uint8_t* gs) {
    if (!g_rsxr_native_strings || !IsNative(gs)) {
        return false;
    }

    uint8_t* info = UncheckedRead<uint8_t*>(gs, kInfo);
    if (!RsxrGs_InfoNative(info) || !UncheckedRead<uint8_t>(gs, kTailComplete)) {
        return true;
    }

    RefreshCounts(info);
    if (g_rsxr_native_publish) {
        FrameBuildCount(guitar, gs, info);
    } else {
        FrameWithoutPublication(guitar, gs, info);
    }

    return true;
}
