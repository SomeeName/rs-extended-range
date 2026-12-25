// The PegSet's mid-hook callbacks on cold paths, ctor, load and the tuner's color reset and selection. The 8-slot
// counts of free, dtor, unload and mesh collection are byte sites. tools/tests/test_midhook_cold.py checks them
// against the old naked stubs. Must not throw.
#include "features/headstock/assetload.h"
#include "features/headstock/headstock.h"
#include "features/headstock/hooks.h"
#include "features/headstock/pegset.h"
#include "features/headstock/state.h"
#include "model/instrument.h"

using RsxrMid::Dword;

// PSC1 0x59C2F4, the tail of Rnd_PegSet_Ctor 0x59C190, EDI = PegSet. Sets up slots 6/7, pegColor[8] and the tail.
// The thunk replays the tail.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_PSC1(RsxrMid::Context& c) {
    Rsxr_PegSetCtor(reinterpret_cast<uint8_t*>(c.edi));
}

// PSL1 0x59C4D0 in Rnd_PegSet_Load 0x59C440, EDI = info, EBX = PegSet. `movzx eax,byte [edi+0x0B]; xor ecx,ecx` is the
// count the load takes. A 6-string guitar's native PegSet loads g_rsxr_peg_load (7). An 8-string guitar loads 8 with
// the 8-peg model, else 7, since an 8th peg would have nowhere to sit. The callback does both instructions. Flags dead.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_PSL1(RsxrMid::Context& c) {
    const uint32_t strings = *reinterpret_cast<const uint8_t*>(c.edi + rsxr::kInfoStrings);
    const bool native = rsxrhead::IsNative(reinterpret_cast<const uint8_t*>(c.ebx));
    const bool lefty = *reinterpret_cast<const uint8_t*>(c.edi + rsxr::kInfoLefty) != 0;
    const int kind = *reinterpret_cast<const uint8_t*>(c.edi + rsxr::kInfoKind);

    c.eax = rsxrhead::LoadCount(strings, native, g_rsxr_head_on != 0, uint32_t(g_rsxr_peg_load),
                                uint32_t(rsxrhead::g_head.hands[lefty ? rsxrhead::kLeft : rsxrhead::kRight].modelPegs),
                                kind);
    c.ecx = 0;
    c.jump = uint32_t(g_rsxr_resume_PSL1);
}

// PSL2 0x59C60C, the call of 0x59CBC0 at the end of Rnd_PegSet_Load, EBX = PegSet, callee `ret 4`. After placement, it
// does the stock `mov byte [ebx+8],1` and then Rsxr_PegSetLoaded. Full mode, once per guitar load on a loader job.
// Not a jmp over 0x59C611, because 0x59C587 `jne 0x59C615` enters the second instruction there. Under `E9 rel32 90 90`
// that is the rel32's top byte 0x5D, which is `pop ebp`, and the return went through the caller's EDI. A boot crash.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_PSL2(RsxrMid::Context& c) {
    const RsxrMid::GameFcw fcw(c);  // game code runs below with the game's x87 control word

    uint8_t* pegset = reinterpret_cast<uint8_t*>(c.ebx);

    pegset[8] = 1;
    Rsxr_PegSetLoaded(pegset);
}

// PSS1 0x59C636 in Rnd_PegSet_ApplyTransforms 0x59C630, `mov edx,[ebp+8]; push ebx; xor ecx,ecx` replayed, [EBP+8] =
// PegSet. Moves pegs 7/8 on a frame without Locator_Peg_7/8 next to peg 6 before the loop reads them (issue #511).
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_PSS1(RsxrMid::Context& c) {
    Rsxr_PegSetPlace(reinterpret_cast<uint8_t*>(RsxrMid::Dword(c.ebp + 8)));
}

// PSR1 0x5B0A21 in the peg color_reset 0x5B0960, ESI = session, EBX = peg index. The loop bound `mov ecx,[esi+0x2C];
// mov edx,[ecx+0x24]; movzx eax,byte [edx+0x0B]` becomes the PegSet's active count [[[session+0x2C]+0x18]+0x0C]+4.
// No flags are written.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_PSR1(RsxrMid::Context& c) {
    c.ecx = Dword(c.esi + 0x2C);
    c.edx = Dword(Dword(c.ecx + rsxr::kGuitarHead) + 0x0C);
    c.eax = *reinterpret_cast<const uint16_t*>(c.edx + 4);
    c.jump = uint32_t(g_rsxr_resume_PSR1);
}

// PSN1 0x5B089D in UI_PlayerTuner_SetPegColorAnim 0x5B0880, EBX = peg index. `mov ecx,[ebx*4 + 0x12ED0C0]` reads the
// six color names. Index >= 6 would read glyph data, so it takes name 0 and 0x59BF80 runs its string-color branch.
// PSN2 then gives the slot the 7th string's color. Flags as from `cmp index,6`.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_PSN1(RsxrMid::Context& c) {
    RsxrHead_TrackColourPlayer(reinterpret_cast<uint8_t*>(c.esi));
    const uint32_t* names = reinterpret_cast<const uint32_t*>(g_rsxr_pegnames);

    c.Compare32(c.ebx, 6);
    c.ecx = names[c.ebx < 6 ? c.ebx : 0];
    c.jump = uint32_t(g_rsxr_resume_PSN1);
}

// LT1 0x5B1B53 in UI_PlayerTuner_PlacePegLetters 0x5B1A10, EDI = info. `xor al,al; cmp [edi+0x0A],al` reads the
// in-line flag (CONFIRMED 0x58ABEC), which decides which tuner letters are turned round. RsxrAsset_LetterInline answers
// 1 for a guitar showing the in-line headstock on a 3+3 frame. The answer is kept in g_rsxr_lt1_inline, and the stock
// `jz` reads the compare's flags.
extern "C" __declspec(dllexport) uintptr_t g_rsxr_lt1_inline = 0;

// LT0 0x5B1AA0 in 0x5B1A10, EAX = slot EDX's PegSet record or 0, ECX = PegSet. The replayed `mov esi,[eax+4]` crashed
// on an empty slot (CONFIRMED, a 5/6-string bass frame with stock 4 pegs). The empty slot borrows the nearest seated
// slot's record.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_LT0(RsxrMid::Context& c) {
    if (!c.eax) {
        c.eax = rsxrhead::LetterSeat(RsxrMid::Ptr<const uint8_t>(c.ecx), c.edx & 0xFF);
    }
}

extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_LT1(RsxrMid::Context& c) {
    g_rsxr_lt1_inline = static_cast<uint32_t>(RsxrAsset_LetterInline(RsxrMid::Ptr(c.edi)));
    c.eax &= ~0xFFu;
    c.Compare(g_rsxr_lt1_inline & 0xFF, 0, 8);
    c.jump = static_cast<uint32_t>(g_rsxr_resume_LT1);
}

// AL1 is the entry of Res_NifMemHandler 0x4A8560, cdecl(name, buf, size, ctx), called from Res_ParseFileJob_Load
// 0x4A7AB0 on a loader thread. With g_rsxr_asset_on it continues in Rsxr_NifHandler with the same stack, else it
// replays `push ebp; mov ebp,esp; mov eax,[0x135FBFC]`. Flags are dead.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_AL1(RsxrMid::Context& c) {
    if (g_rsxr_asset_on) {
        c.jump = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&Rsxr_NifHandler));
    }
}
