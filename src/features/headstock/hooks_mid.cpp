// The PegSet's C++ mid-hook callbacks: each replaced a naked stub on a cold path (the PegSet's ctor and load, the
// tuner's colour reset and selection). The 8-slot counts of the free, destructor, unload and mesh collection are byte
// sites (PSA2, PSD1/PSD2, PSU1-PSU3, PSM1/PSM2): every PegSet is constructed after the batch writes the Pegs group
// (pegset.h). Equivalence against the frozen stubs: tools/tests/test_midhook_cold.py. Callbacks must not throw.
#include "features/headstock/assetload.h"
#include "features/headstock/headstock.h"
#include "features/headstock/hooks.h"
#include "features/headstock/pegset.h"
#include "features/headstock/state.h"
#include "model/instrument.h"

using RsxrMid::Dword;

// ---- the PegSet's ctor and load ----
// PSC1 0x59C2F4, the tail of Rnd_PegSet_Ctor 0x59C190 (EDI = PegSet; the stock `mov eax,edi; pop ebx; mov
// esp,ebp` follows): slots 6/7, pegColor[8] and the tail. The thunk replays the tail.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_PSC1(RsxrMid::Context& c) {
    Rsxr_PegSetCtor(reinterpret_cast<uint8_t*>(c.edi));
}

// PSL1 0x59C4D0 in Rnd_PegSet_Load 0x59C440 (EDI = instrument info, EBX = PegSet): `movzx eax,byte
// [edi+0Bh]; xor ecx,ecx` = the count the load takes / binds / prepares. A 6-string guitar's native
// PegSet loads g_rsxr_peg_load (7); every other count loads itself. A guitar built
// with 8 strings loads 8 on a native PegSet when the 8-peg model (rsxr_inline8, Locator_Peg_8) is
// the merged one, else 7: an 8th peg would be taken from the pool with nowhere to sit (rsxrhead::LoadCount). The
// callback does both stock instructions itself. Flags dead (`xor edx,edx` follows).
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

// PSL2 0x59C60C, the call of 0x59CBC0 at the end of a completed Rnd_PegSet_Load (EBX = PegSet, callee-saved; the
// callee pops its PegSet argument, `ret 4`). A call site, After placement (the callee has run, EAX is its result): the
// stock `mov byte [ebx+8],1` (the game repeats it after the return), then Rsxr_PegSetLoaded (loaded count kept, active
// count 6, peg 7 culled). Full mode: once per guitar load, on a resource-loader job. Flags are dead. Not a jmp over
// 0x59C611: 0x59C587 `jne 0x59C615` ([ebp+8] != 2) enters the second instruction there, and under `E9 rel32 90 90` that
// is the rel32's top byte - 0x5D for any stub in this DLL (fixed base 0x5E000000) = `pop ebp`: EBP = the saved EDI,
// `mov esp,ebp; pop ebp; ret 8` returned through the caller's EDI object (often to 0): a boot crash.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_PSL2(RsxrMid::Context& c) {
    const RsxrMid::GameFcw fcw(c);  // game code runs below: the game's x87 control word

    uint8_t* pegset = reinterpret_cast<uint8_t*>(c.ebx);

    pegset[8] = 1;
    Rsxr_PegSetLoaded(pegset);
}

// PSS1 0x59C636 in Rnd_PegSet_ApplyTransforms 0x59C630, after its frame setup: `mov edx,[ebp+8]; push ebx;
// xor ecx,ecx` (replayed). [EBP+8] = the PegSet. Moves the seats of pegs 7/8 on a frame without Locator_Peg_7/8
// (issue #511) to their place next to peg 6 before the loop reads them.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_PSS1(RsxrMid::Context& c) {
    Rsxr_PegSetPlace(reinterpret_cast<uint8_t*>(RsxrMid::Dword(c.ebp + 8)));
}

// ---- the colour reset and selection ----
// PSR1 0x5B0A21 in the peg color_reset 0x5B0960 (ESI = session, EBX = peg index): the loop bound `mov
// ecx,[esi+2Ch]; mov edx,[ecx+24h]; movzx eax,byte [edx+0Bh]` (instrument string count) becomes the
// PegSet's active count word [[[session+2Ch]+18h]+0Ch]+4 (the loop body reads the same PegSet at
// 0x5B09A6). No flags are written, before or after.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_PSR1(RsxrMid::Context& c) {
    c.ecx = Dword(c.esi + 0x2C);
    c.edx = Dword(Dword(c.ecx + rsxr::kGuitarHead) + 0x0C);
    c.eax = *reinterpret_cast<const uint16_t*>(c.edx + 4);
    c.jump = uint32_t(g_rsxr_resume_PSR1);
}

// PSN1 0x5B089D in UI_PlayerTuner_SetPegColorAnim 0x5B0880 (EBX = peg index): `mov ecx,[ebx*4 + 0x12ED0C0]`
// reads the six colour names. Index >= 6 (past the table: glyph data) takes name 0, a string-colour name,
// so 0x59BF80 runs its string-colour branch; PSN2 then gives the slot the 7th string's colour. The stub
// compared the index with 6 and left those flags (Compare32 reproduces them).
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_PSN1(RsxrMid::Context& c) {
    RsxrHead_TrackColourPlayer(reinterpret_cast<uint8_t*>(c.esi));
    const uint32_t* names = reinterpret_cast<const uint32_t*>(g_rsxr_pegnames);

    c.Compare32(c.ebx, 6);
    c.ecx = names[c.ebx < 6 ? c.ebx : 0];
    c.jump = uint32_t(g_rsxr_resume_PSN1);
}

// ---- the 7-string model and the tuner letters (group Core) ----
// LT1 0x5B1B53 in UI_PlayerTuner_PlacePegLetters 0x5B1A10 (EDI = InstrumentInfo): `xor al,al; cmp [edi+0Ah],al`
// (+0Ah = the in-line flag, CONFIRMED 0x58ABEC) decides which tuner letters are turned round (3+3: the pegs from
// count/2 on). RsxrAsset_LetterInline answers 1 for a guitar that shows the 7-string in-line headstock on a 3+3 frame,
// so its letters follow the in-line rule; else the stock byte. The answer stays in g_rsxr_lt1_inline (the compared
// byte); the flags are that compare's, which the stock `jz` after the site reads.
extern "C" __declspec(dllexport) uintptr_t g_rsxr_lt1_inline = 0;

// LT0 0x5B1AA0 in 0x5B1A10 (EAX = the PegSet record of slot EDX, 0 for an empty slot; ECX = PegSet): the replayed
// `mov esi,[eax+4]; test esi,esi` reads [0+4] for an empty slot (CONFIRMED crash 0x5B1AA0, a 5/6-string bass whose
// frame has no model of ours: stock 4 pegs). The empty slot takes the record of the nearest seated slot
// (rsxrhead::LetterSeat), so its letter shares that peg instead of crashing.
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

// AL1 - entry of the nif memory handler Res_NifMemHandler 0x4A8560 (cdecl (name, buf, size, ctx) -> resource; called
// through the handler map from Res_ParseFileJob_Load 0x4A7AB0 on a loader thread). [assets] headstocks=1: continue in
// the cdecl C wrapper Rsxr_NifHandler (same signature, same stack: it calls the stock body through
// Rsxr_NifHandlerStock). Otherwise the replay `push ebp; mov ebp,esp; mov eax,[0x135FBFC]`. Flags are dead at a
// function entry; the old stub left its switch test's (contract "dead").
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_AL1(RsxrMid::Context& c) {
    if (g_rsxr_asset_on) {
        c.jump = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&Rsxr_NifHandler));
    }
}
