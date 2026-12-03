#include "features/frets/frets.h"
#include "features/headstock/hooks.h"
#include "features/headstock/pegset.h"
#include "features/scene/scene.h"
#include "features/string7/string7.h"
#include "platform/seh.h"
#include <windows.h>

// The game functions the PegSet glue and the model's peg placement call (hooks.h). Game thread.

namespace {
constexpr uint32_t kWorldRot = 0x80;  // NiAVObject world rotation (3x3)
constexpr uint32_t kWorldPos = 0xA4;  // NiAVObject world translation

}  // namespace

void rsxrhead::GameShowEntity(uint8_t* entity, uint32_t show) {
    if (entity) {
        rsxrscene::ShowEntity(entity, show);
    }
}

void rsxrhead::GamePegSetCall(uintptr_t fn, uint8_t* pegset) {
    if (!fn || !pegset) {
        return;
    }

    __asm {
        push ebx
        push esi
        push edi
        push pegset
        call dword ptr [fn]
        pop edi
        pop esi
        pop ebx
    }
}

// As the PegSet fade loops 0x59C95C / 0x59C89C call them: EAX = entity, (ClipFade manager, seconds, 0, 1.0) ret 10h.
void rsxrhead::GameFade(uintptr_t fn, uint8_t* entity, float seconds) {
    rsxrscene::FadeEntity(fn, entity, seconds);
}

bool rsxrhead::GamePlacePegs(uint8_t* pegset, unsigned count) {
    if (!pegset || !g_rsxr_fn_setpos || !g_rsxr_fn_setrot || !g_rsxr_fn_euler) {
        return false;
    }

    __try {
        for (unsigned s = 0; s < count && s < unsigned(kCapacity); ++s) {
            uint8_t* slot = Slot(pegset, int(s));
            uint8_t* peg = UncheckedField<uint8_t*>(slot, kSlotEntity);
            uint8_t* loc = UncheckedField<uint8_t*>(slot, kSlotLocator);
            if (!peg || !loc || !slot[0]) {
                continue;
            }

            float e[3] = {};

            rsxrscene::EulerDegrees(loc + kWorldRot, e);
            rsxrscene::SetEntityPos(peg, reinterpret_cast<const float*>(loc + kWorldPos));
            rsxrscene::SetEntityRot(peg, e);
        }

        return true;
    } __except (Rsxr_FaultFilter(GetExceptionCode())) {
        return false;
    }
}
