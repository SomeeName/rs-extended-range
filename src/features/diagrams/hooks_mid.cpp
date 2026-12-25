// Chord-diagram data mid-hooks. The stock serializers run, then C++ adds the LowB and LowFs keys for the 7th and
// 8th string rows. The sites are written only with diagrams7 on.
//   DGB   bind the PostProcess attribute dictionary to its SNG song (RsxrDiagram_Bind)
//   DGM   after the color/handedness finalizer: add the keys (RsxrDiagram_Manifest)
//   DGS   after the loaded-song serializer: add the keys (RsxrDiagram_Loaded)
//   TP13  template lookup of the loaded song: the registered T8 record, else the stock record
// Full-mode mid-hooks. DGB, DGM and DGS call the helper and keep the replay. TP13 does the stock lookup itself.
#include "features/diagrams/diagrams.h"
#include "features/nslot/nslot.h"
#include "platform/midhook.h"
#include <cstdint>

using RsxrMid::Context;
using RsxrMid::Dword;

extern "C" __declspec(dllexport) uintptr_t g_rsxr_resume_TP13 = 0;

namespace {
void* DwordPtr(uint32_t address) {
    return RsxrMid::Ptr<void>(Dword(address));
}
}  // namespace

// DGB - 0x55A02C: PostProcess's UUID attribute lookup 0x8966C0 completed ([ebp+8] = song, [esp+0x50] = attribute
// holder). Binds this exact dictionary to its song. Replay: `mov esi,[esp+50h]; lea ecx,[esp+1B8h]`.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_DGB(Context& c) {
    const RsxrMid::GameFcw fcw(c);  // the game's x87 control word for game code

    RsxrDiagram_Bind(DwordPtr(c.ebp + 8), DwordPtr(c.esp + 0x50));
}

// DGM - 0x757698: the color/handedness finalizer completed, with its argument still on the stack. Object [esp+0x50],
// frets [esp+0x5C], fingers [esp+0x58], capo byte [esp+0x3F], attributes [ebp+0xC], chord [ebp+0x10].
// Replay: `add esp,4; lea ecx,[esp+74h]`.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_DGM(Context& c) {
    const RsxrMid::GameFcw fcw(c);  // the game's x87 control word for game code

    const int capo = RsxrMid::Byte(c.esp + 0x3F);

    RsxrDiagram_Manifest(DwordPtr(c.esp + 0x50), DwordPtr(c.esp + 0x5C), DwordPtr(c.esp + 0x58), DwordPtr(c.ebp + 0x0C),
                         DwordPtr(c.ebp + 0x10), capo);
}

// DGS - 0x7580DF: the loaded-song serializer finished. Holder [ebp+8] and template [ebp+0xC] are borrowed.
// Replay: `mov ecx,[esp+180h]`.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_DGS(Context& c) {
    const RsxrMid::GameFcw fcw(c);  // the game's x87 control word for game code

    RsxrDiagram_Loaded(reinterpret_cast<void**>(DwordPtr(c.ebp + 8)),
                       static_cast<const uint8_t*>(DwordPtr(c.ebp + 0x0C)));
}

// TP13 - 0x7578BC (EAX = template id, ESI = loaded song's holder): stock `mov edx,[esi+94h]; lea ecx,[eax+eax*8];
// lea eax,[edx+ecx*8]` = &templates[id]. With diagrams7 it returns the T8 record, and EDX and ECX keep stock values.
// A miss keeps the stock pointer. DGS checks registered membership before reading widened fields.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_TP13(Context& c) {
    const uint32_t id = c.eax, begin = Dword(c.esi + 0x94);
    const uint32_t record = g_rsxr_diagrams ? RsxrNs_FindTplRecord(begin, id) : 0;

    c.edx = begin;
    c.ecx = id * 9;
    c.eax = record ? record : begin + id * rsxrns::kTplSize;
    c.jump = static_cast<uint32_t>(g_rsxr_resume_TP13);
}
