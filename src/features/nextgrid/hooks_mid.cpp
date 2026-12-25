// Mid-hooks NG1 and NG9. Both skip the replay and do the replaced instructions' work, because the displaced bytes
// carry the stock offsets of the grown frame and grid.
#include "features/nextgrid/nextgrid.h"
#include "platform/midhook.h"
#include <cstdint>

using RsxrMid::Context;
using RsxrMid::Dword;

extern "C" {
__declspec(dllexport) uintptr_t g_rsxr_resume_NG1 = 0;
__declspec(dllexport) uintptr_t g_rsxr_resume_NG9 = 0, g_rsxr_target_NG9 = 0;
}

// NG1 hooks 0x7AA166 in Rnd_NextNoteGrid_Set 0x7AA140. ESI = grid, [ebp+8] string byte, [ebp+0x0C] fret byte,
// ST0 = new time. It replaces 16 bytes that compute EAX = (s+0x1A)*0x1A + f for the stock `lea edi,[esi+eax*4]`.
// We set EAX = s*26 + f + 0x347, which points at G + 0xD1C + (s*26+f)*4, and ECX = s, EDX = f for the store at
// 0x7AA184. For s >= 8 or f >= 26 we go to the stock reject tail 0x7AA198 at resume + 0x22 and store nothing.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_NG1(Context& c) {
    const uint32_t s = RsxrMid::Byte(c.ebp + 8);
    const uint32_t f = RsxrMid::Byte(c.ebp + 0x0C);

    c.ecx = s;
    c.edx = f;

    if (!rsxrng::SetAccepts(s, f)) {
        c.jump = static_cast<uint32_t>(g_rsxr_resume_NG1) + 0x22;
        return;
    }

    c.eax = s * rsxrng::kCells + f + rsxrng::kSetEaxBias;
    c.jump = static_cast<uint32_t>(g_rsxr_resume_NG1);
}

// NG9 hooks 0x7E49D6 in Rnd_NeckTargets_Update 0x7E4870, right after the consumer loop. FPU is empty, no XMM.
// It replaces 15 bytes of the tree release, which jumps to 0x7E49EA, before `call 0x7D06C0`, and redoes them with
// the grown frame's offsets. Grid ebp-0x1060, EBX = renderer, dt [ebp+0x0C], t [ebp-0x106C], fret count
// [ebp-0x1070], active string count [ebp-0x1074]. Tree size, root and header are ebp-0x34C, -0x358 and -0x35C.
// Flags are the tree-size compare's, as stock.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_NG9(Context& c) {
    const RsxrMid::GameFcw fcw(c);  // game code runs below: the game's x87 control word

    const int fret = Rsxr_NeckRow6N(RsxrMid::Ptr(c.ebp - 0x1060), RsxrMid::Ptr<void>(c.ebx), Dword(c.ebp + 0x0C),
                                    Dword(c.ebp - 0x106C), Dword(c.ebp - 0x1070), Dword(c.ebp - 0x1074));

    if (fret >= 0) {
        Rsxr_NeckLog(fret);
    }

    const uint32_t treeSize = Dword(c.ebp - 0x34C);

    c.Compare32(treeSize, 0);
    c.edi = Dword(c.esp);
    c.esi = Dword(c.esp + 4);
    c.esp += 8;

    if (!treeSize) {
        c.jump = static_cast<uint32_t>(g_rsxr_target_NG9);
        return;
    }

    c.edx = Dword(c.ebp - 0x358);
    RsxrMid::Push(c, c.edx);
    c.ecx = c.ebp - 0x35C;
    c.jump = static_cast<uint32_t>(g_rsxr_resume_NG9);
}
