// The CL* mid-hooks that run the chord loops over eight strings with the native strings. The CLB*, CLCT* and CLNF*
// sites are byte patches. C8/T8 prefixes are unchanged and tracker child queries already cover eight slots.
//   CLBM  chord bend mask test: C8 mask[8]           CLGU  chord chart bend -> ghost string (6/7)
//   CLBA  bend data address: C8 bends[8]             CLGE  chord ghost bend release (6/7)
//   CLVB  stop-pluck path (6/7)                     CLVE  note-end stop-pluck path (6/7)
// Strings 0-5 do what the stock instructions did. Strings 6 and 7 get their object from RsxrChordLoops_Target.
// The light mid-hooks run per chord note and use integer code only, so the live x87 bend values survive. Each
// callback does the replaced instructions itself. Only CLBM's flags are read after it.
#include "features/chords/chords.h"
#include "features/strings/strings.h"
#include "model/instrument.h"
#include "platform/midhook.h"

using RsxrMid::Context;
using RsxrMid::Dword;

extern "C" {
__declspec(dllexport) uintptr_t g_rsxr_resume_CLBM = 0, g_rsxr_resume_CLBA = 0, g_rsxr_resume_CLGU = 0;
__declspec(dllexport) uintptr_t g_rsxr_resume_CLGE = 0, g_rsxr_resume_CLVB = 0, g_rsxr_resume_CLVE = 0;
}

namespace {
uint32_t Low8(uint32_t r) {
    return r & 0xFF;
}

// The stock `cmp string,[info+0Bh]; jae reject`: accepts string s below the string count, with the compare's flags.
bool InStockCount(Context& c, uint32_t s, uint32_t info) {
    const uint32_t count = RsxrMid::Byte(info + rsxr::kInfoStrings);

    c.Compare(s, count, 8);

    return s < count;
}

// The native main (ghost = 0) or ghost (1) string object of string 6/7, 0 when there is none.
uint32_t NativeString(uint32_t owner, uint32_t s, uint32_t ghost) {
    return static_cast<uint32_t>(
        reinterpret_cast<uintptr_t>(RsxrChordLoops_Target(reinterpret_cast<uint8_t*>(owner), s, ghost)));
}

uint32_t Resume(uintptr_t resume, uint32_t offset = 0) {
    return static_cast<uint32_t>(resume) + offset;
}
}  // namespace

// CLBM - 0x7A62D4: `test dword [edx+eax*4+948h],1000h` over the C8 mask[8]; the SETA CL at the resume reads its flags.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_CLBM(Context& c) {
    c.Test(Dword(c.edx + c.eax * 4 + 0x948), 0x1000, 32);
    c.jump = Resume(g_rsxr_resume_CLBM);
}

// CLBA - 0x7E3C62: `imul eax,eax,184h; lea eax,[eax+ecx+18h]` -> C8 bends[8] base +0x988, same stride.
// 0x7E3C6C is a branch target and not part of the site.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_CLBA(Context& c) {
    c.eax = c.eax * 0x184 + c.ecx + 0x988;
    c.jump = Resume(g_rsxr_resume_CLBA);
}

namespace {
// CLGU's join after the ghost prefix read: EDX = the string (the stock `movzx edx,al`), ECX = its ghost string.
void JoinGhost(Context& c, uint32_t s, uint32_t ghost) {
    c.edx = s;
    c.ecx = ghost;
    c.jump = Resume(g_rsxr_resume_CLGU, 4);
}
}  // namespace

// CLGU - 0x7E3ED5 (AL = string, DL = the chart bend, ECX = owner, ESI = InstrumentInfo): stock `cmp al,[esi+0Bh]; jae
// reject; cmp dl,0FFh; je reject; movzx edx,al` and the following `mov ecx,[ecx+edx*4+1Ch]` (the ghost prefix entry,
// joined after: resume + 4). Strings 6/7 take the native ghost string. Reject: 0x7E3F14 (resume + 32h).
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_CLGU(Context& c) {
    const uint32_t s = Low8(c.eax);
    const uint32_t reject = Resume(g_rsxr_resume_CLGU, 0x32);

    if (s >= 6) {
        const uint32_t ghost = Low8(c.edx) == 0xFF ? 0 : NativeString(c.ecx, s, 1);

        if (!ghost) {
            c.jump = reject;
            return;
        }

        JoinGhost(c, s, ghost);
        return;
    }

    if (!InStockCount(c, s, c.esi)) {
        c.jump = reject;
        return;
    }

    c.Compare(Low8(c.edx), 0xFF, 8);

    if (Low8(c.edx) == 0xFF) {
        c.jump = reject;
        return;
    }

    JoinGhost(c, s, Dword(c.ecx + s * 4 + 0x1C));
}

// CLGE - 0x7E4347 (CL = string, EDX = owner, ESI = InstrumentInfo; EAX = the tree node, kept): stock `cmp
// cl,[esi+0Bh]; jae reject; movzx ecx,cl; mov ecx,[edx+ecx*4+1Ch]` (the ghost string). Reject: 0x7E4373 (resume + 20h).
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_CLGE(Context& c) {
    const uint32_t s = Low8(c.ecx);

    if (s < 6 && !InStockCount(c, s, c.esi)) {
        c.jump = Resume(g_rsxr_resume_CLGE, 0x20);
        return;
    }

    const uint32_t ghost = s >= 6 ? NativeString(c.edx, s, 1) : Dword(c.edx + s * 4 + 0x1C);

    if (s >= 6 && !ghost) {
        c.jump = Resume(g_rsxr_resume_CLGE, 0x20);
        return;
    }

    c.ecx = ghost;
    c.jump = Resume(g_rsxr_resume_CLGE);
}

// CLVB - 0x7E4178, the stop-pluck path (EAX = owner, CL = string, EDX = InstrumentInfo): stock `cmp cl,[edx+0Bh]; jae
// reject; movzx ecx,cl; mov esi,[eax+ecx*4+4]`, then the call of 0x5992E0 with ESI = the main string.
// Strings 6/7 take the native main string. Reject: resume + 5, after the call.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_CLVB(Context& c) {
    const uint32_t s = Low8(c.ecx);

    if (s >= 6) {
        const uint32_t main = NativeString(c.eax, s, 0);

        if (main) {
            c.esi = main;
        }
        c.jump = Resume(g_rsxr_resume_CLVB, main ? 0 : 5);
        return;
    }

    if (!InStockCount(c, s, c.edx)) {
        c.jump = Resume(g_rsxr_resume_CLVB, 5);
        return;
    }

    c.ecx = s;
    c.esi = Dword(c.eax + s * 4 + 4);
    c.jump = Resume(g_rsxr_resume_CLVB);
}

// CLVE - 0x7E442E, stop-pluck when a note ends (AL = string, ECX = GuitarStrings, EDX = InstrumentInfo, ST0 live):
// stock `cmp al,[edx+0Bh]; jae reject; movzx eax,al`, then `fstp st0; mov esi,[ecx+eax*4+4]` and the call of
// 0x5992E0 (resume + 0xA). The stock load would read ghosts past the six main slots, so main string 6/7 never stopped
// vibrating. For strings 6/7, ECX = native main array - 4. Reject: 0x7E4443 (resume + 0xD), which keeps ST0.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_CLVE(Context& c) {
    const uint32_t s = Low8(c.eax);

    if (s >= 6) {
        const bool main = NativeString(c.ecx, s, 0) != 0;

        if (main) {
            c.eax = s;
            c.ecx += rsxrgs::kMain - 4;
        }

        c.jump = Resume(g_rsxr_resume_CLVE, main ? 0 : 0x0D);
        return;
    }

    if (!InStockCount(c, s, c.edx)) {
        c.jump = Resume(g_rsxr_resume_CLVE, 0x0D);
        return;
    }

    c.eax = s;
    c.jump = Resume(g_rsxr_resume_CLVE);
}
