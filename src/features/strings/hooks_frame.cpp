// Per frame on the game thread. Shows or hides the added strings.
#include "features/headstock/headstock.h"
#include "features/strings/hooks.h"
#include "model/instrument.h"
#include "model/slots.h"
#include "model/stringcolour.h"
#include "model/switches.h"
#include "platform/log.h"

using namespace rsxrgs;

namespace {
// Shown again, with the fade state of the strings. +0x39 is faded in, +0x38 faded out, else the coming FadeIn covers
// it.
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

// Culls a string and its ghost.
void Hide(uint8_t* main, uint8_t* ghost) {
    if (uint8_t* e = Entity(main)) {
        GameShow(e, 0);
    }

    if (uint8_t* e = Entity(ghost)) {
        GameShow(e, 0);
        GameDetach(e, 1);
    }
}

// C-lite keeps the build count for gameplay, string7_line only changes visibility. The first frame after a load
// starts from the stock width, so the added strings fade in with the stock ones.
void FrameBuildCount(uint8_t* guitar, uint8_t* gs, uint8_t* info) {
    const bool bass = rsxr::IsBassKind(UncheckedRead<uint8_t>(info, rsxr::kInfoKind));
    const uint8_t stock = uint8_t(rsxr::StockStrings(bass));
    const uint8_t now = g_rsxr_string7_on ? UncheckedRead<uint8_t>(info, kInfoActive) : stock;
    uint8_t& shown = UncheckedField<uint8_t>(gs, kTailShown);
    const uint8_t before = shown ? shown : stock;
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

// Without the publication no string is added. The load un-culls string 6 (0x595B40), so it is culled after every load.
void FrameWithoutPublication(uint8_t* guitar, uint8_t* gs, uint8_t* info) {
    const uint8_t loadGen = UncheckedRead<uint8_t>(gs, kTailLoadGen);
    uint8_t& culledGen = UncheckedField<uint8_t>(gs, kTailCulledGen);

    if (UncheckedRead<uint8_t>(info, kInfoActive) > kStock || culledGen == loadGen) {
        return;
    }

    culledGen = loadGen;
    if (uint8_t* e = Entity(Child(gs, kStock, false))) {
        GameShow(e, 0);
    }
    if (RsxrLog_Upto(&g_strings.logLoad, 4)) {
        RsxrLog("gsnative: guitar %p loaded, 7th string culled (not shown)", guitar);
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
