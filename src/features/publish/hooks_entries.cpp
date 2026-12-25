// Entry dispatch of the publication's function copies. With the ports on, five stock functions run as relocated copies
// that read the published count or the eight-entry tuning tail. Each entry picks the copy or the trampoline to the
// original. Registers, flags, stack and x87 state stay as the game left them. Light, called per note.
//   PUBCL PUBTO         copies of 0x8750C0 (tracker, ECX) and 0x4E58E0 (matcher, ESI)
//   PUBNL PUBAN PUBAC   copies of 0x4E6E90 (matcher), 0x875430 (tracker), 0x8755C0 (chord template, ECX)
#include "features/publish/hooks.h"
#include "model/instrument.h"
#include "model/slots.h"
#include "platform/midhook.h"
#include <cstdint>

using RsxrMid::Context;

namespace {
// 0 means nothing was built for this kind, so the entry replays the stock bytes.
void JumpTo(Context& c, uintptr_t target) {
    if (target) {
        c.jump = static_cast<uint32_t>(target);
    }
}

void Entry(Context& c, unsigned kind, uint32_t object) {
    JumpTo(c, RsxrPublish_Target(kind, RsxrMid::Ptr(object)));
}

void PitchEntry(Context& c, unsigned kind) {
    const uint32_t object = RsxrMid::Dword(c.esp + 4);

    JumpTo(c, RsxrPublishPitch_Target(kind, RsxrMid::Ptr(object)));
}
}  // namespace

extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_PUBCL(Context& c) {
    Entry(c, 0, c.ecx);
}

extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_PUBTO(Context& c) {
    Entry(c, 1, c.esi);
}

// PUBWU 0x58E7A2 in the wire update 0x58E790 turns the wire record count 6 into the guitar's built count.
extern "C" __declspec(dllexport) uintptr_t g_rsxr_resume_PUBWU = 0;

extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_PUBWU(Context& c) {
    const uint8_t* info = g_rsxr_publish_ports ? rsxr::GuitarInfo(RsxrMid::Ptr<uint8_t*>(c.edi)[0]) : nullptr;
    const unsigned n = info ? info[rsxr::kInfoStrings] : 0;

    *RsxrMid::Ptr<uint32_t>(c.ebp + 8) =
        n >= rsxr::kStockBassStrings && n <= rsxr::kStringCapacity ? n : rsxr::kStockGuitarStrings;
    c.jump = static_cast<uint32_t>(g_rsxr_resume_PUBWU);
}

extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_PUBNL(Context& c) {
    PitchEntry(c, 0);
}

extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_PUBAN(Context& c) {
    PitchEntry(c, 1);
}

extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_PUBAC(Context& c) {
    PitchEntry(c, 2);
}
