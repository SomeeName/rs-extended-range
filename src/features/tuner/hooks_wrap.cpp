// The tuning names' Wrap mid-hooks (ARCHITECTURE.md sections 8 and 15 "Wrap placement"): TJ, TU and TN enter the three
// tuning-name resolvers, run the stock resolver on copies of its arguments and name a 7-string tuning before and after
// it; the handle of the open call goes from the before to the after callback in WrapFrame::user. Full mode: measured in
// game, TJ about 194 calls per song-list build, TU one per song start, TN one every 2-3 s in a tuner, none per frame
// (ARCHITECTURE.md section 14). Converted from naked stubs (frozen at b72bc52, tools/tests/test_midhook_wrap_sites.py).
// TSUM (Wrap) and TFLT (After) move extended charts out of the stock tuning groups and filters; they run about as often
// as TJ (tools/tests/test_midhook_tunesort.py).
#include "features/tuner/hooks.h"
#include "features/tuner/tuningsort.h"
#include "platform/safecopy.h"

using RsxrMid::Context;
using RsxrMid::Frame;

namespace {
constexpr uint32_t kTfllMenuAt = uint32_t(-0x58);                 // TFLL: [ebp-58h] = the song list menu
constexpr uint32_t kTflmStateAt = 8;                              // TFLM: [ebp+8] = the filter state
constexpr uint32_t kTflmSongAt = 0xC;                             // TFLM: [ebp+0Ch] = the song
constexpr uint32_t kTflmReleaseFromResume = 0x4ED67C - 0x4ED61B;  // TFLM: the JSON release after the compare
constexpr uint32_t kLbsaAttributesAt = 0x28;                      // LBSA: [esp+28h] = the Attributes
constexpr uint32_t kLbnspIdAt = uint32_t(-0x130);                 // LBNSP: [ebp-130h] = the arrangement id
}  // namespace

extern "C" {
// TJ - entry of the manifest tuning-name resolver 0x56C950 (ECX = raw out, EDX = display out, [esp+4] = owned Tuning
// JSON, [esp+8] = CentOffset; cdecl, void). Before: Rsxr_TnJsonPre reads a 7-string Tuning (the original releases it);
// after the original: Rsxr_TnJsonPost assigns the outputs.
__declspec(dllexport) void __cdecl Rsxr_Mid_TJBefore(Context& c) {
    const RsxrMid::GameFcw fcw(c);  // game code runs below: the game's x87 control word

    if (g_rsxr_tn_on) {
        RsxrMid::WrapFrame& f = Frame(c, kRsxrWrapTJ);

        f.user = Rsxr_TnJsonPre(RsxrMid::Ptr<void>(c.ecx), RsxrMid::Ptr<void>(c.edx), RsxrMid::Ptr<void>(f.Arg(0)),
                                int(f.Arg(1)));
    }
}

__declspec(dllexport) void __cdecl Rsxr_Mid_TJ(Context& c) {
    const RsxrMid::GameFcw fcw(c);  // game code runs below: the game's x87 control word

    if (const uint32_t handle = Frame(c, kRsxrWrapTJ).user) {
        Rsxr_TnJsonPost(handle);
    }
}

// TU - entry of the arrangement-UUID resolver 0x56C300 (ECX = UUID*, EDX = output; EAX = output; no stack arguments).
// The original runs between Rsxr_TnUuidPre and Rsxr_TnUuidPost; TUT tells the open call which Tuning it found.
__declspec(dllexport) void __cdecl Rsxr_Mid_TUBefore(Context& c) {
    if (g_rsxr_tn_on) {
        Frame(c, kRsxrWrapTU).user = Rsxr_TnUuidPre(RsxrMid::Ptr<void>(c.edx));
    }
}

__declspec(dllexport) void __cdecl Rsxr_Mid_TU(Context& c) {
    const RsxrMid::GameFcw fcw(c);  // game code runs below: the game's x87 control word

    if (const uint32_t handle = Frame(c, kRsxrWrapTU).user) {
        Rsxr_TnUuidPost(handle);
    }
}

// TN - entry of the tuner's array resolver 0x5B7750 (cdecl: [esp+4] = output string, [esp+8] = int[6]; EAX = output).
// Rsxr_TnArrayPre constructs a known 7-string name itself (the original is skipped, EAX = the output); an unknown
// 7-string tuning runs the original and Rsxr_TnArrayPost marks its result.
__declspec(dllexport) void __cdecl Rsxr_Mid_TNBefore(Context& c) {
    const RsxrMid::GameFcw fcw(c);  // game code runs below: the game's x87 control word

    RsxrMid::WrapFrame& f = Frame(c, kRsxrWrapTN);

    if (g_rsxr_tn_on && Rsxr_TnArrayPre(RsxrMid::Ptr<void>(f.Arg(0)), RsxrMid::Ptr<const int>(f.Arg(1)), &f.user)) {
        RsxrMid::WrapReturn(c, kRsxrWrapTN, f.Arg(0));
    }
}

__declspec(dllexport) void __cdecl Rsxr_Mid_TN(Context& c) {
    const RsxrMid::GameFcw fcw(c);  // game code runs below: the game's x87 control word

    RsxrMid::WrapFrame& f = Frame(c, kRsxrWrapTN);

    if (f.user) {
        Rsxr_TnArrayPost(RsxrMid::Ptr<void>(f.Arg(0)), f.user);
    }
}

// TSUM - entry of 0x56D0B0, which writes a song row's tuning sum (+180h) and key (+168h) for the sort and the group
// headers ([esp+4] = owned Tuning JSON, [esp+8] = int* sum, [esp+12] = key string; cdecl, void). Before: classify the
// Tuning (the original releases it); after the original: move the sum and key of an extended chart (tuningsort.h).
__declspec(dllexport) void __cdecl Rsxr_Mid_TSUMBefore(Context& c) {
    const RsxrMid::GameFcw fcw(c);  // game code runs below: the game's x87 control word

    if (g_rsxr_tn_on) {
        RsxrMid::WrapFrame& f = Frame(c, kRsxrWrapTSUM);

        f.user = Rsxr_TnSortKind(RsxrMid::Ptr<void>(f.Arg(0)));
    }
}

__declspec(dllexport) void __cdecl Rsxr_Mid_TSUM(Context& c) {
    const RsxrMid::GameFcw fcw(c);  // game code runs below: the game's x87 control word

    RsxrMid::WrapFrame& f = Frame(c, kRsxrWrapTSUM);

    if (f.user) {
        Rsxr_TnSortPost(f.user, RsxrMid::Ptr<int>(f.Arg(1)), RsxrMid::Ptr<void>(f.Arg(2)));
    }
}

// TFLT - after the call at 0x4ED667 in the tuning filter 0x4ED5B0, which compares the song's string0..5 with the
// selected filter entry (AL = 0: the song matches). The filter entries are the stock six-string tunings, so an extended
// chart is a mismatch for all of them (AL = 1). ANY TUNING never gets here. [ebp-4] = the song's Tuning JSON.
__declspec(dllexport) uintptr_t g_rsxr_target_TFLT = 0;

__declspec(dllexport) void __cdecl Rsxr_Mid_TFLT(Context& c) {
    const RsxrMid::GameFcw fcw(c);  // game code runs below: the game's x87 control word

    uint32_t json = 0;

    if (g_rsxr_tn_on && Rsxr_SafeCopy(&json, RsxrMid::Ptr<void>(c.ebp - 4), sizeof json) &&
        Rsxr_TnSortKind(RsxrMid::Ptr<void>(json))) {
        c.eax = (c.eax & ~0xFFu) | 1u;
    }
}

// TFLL - 0x67B36D in the song list menu builder 0x67A630, right after the last stock tuning filter label (C Standard)
// went in: `mov esi,[ebp-58h]; mov edx,[esi+310h]` (replayed). [ebp-58h] = the menu. The extended entries go after
// the stock nine (issue #620).
__declspec(dllexport) void __cdecl Rsxr_Mid_TFLL(Context& c) {
    const RsxrMid::GameFcw fcw(c);  // game code runs below: the game's x87 control word

    uint32_t menu = 0;

    if (g_rsxr_tn_on && Rsxr_SafeCopy(&menu, RsxrMid::Ptr<void>(c.ebp + kTfllMenuAt), sizeof menu)) {
        Rsxr_TnFilterAppend(RsxrMid::Ptr<void>(menu));
    }
}

// TFLM - 0x4ED612 in the tuning filter 0x4ED5B0, once the song's Tuning JSON is in EDI (held, released at 0x4ED67C):
// `mov esi,[ebp+8]; add esi,0E0h` (replayed). [ebp+8] = the filter state, [ebp+0Ch] = the song (its attributes are
// the first dword). For an extended entry's id the stock code has no definition and matches nothing; the callback
// answers in BL instead and goes to the release at 0x4ED67C (resume + 61h). Stock ids run the stock code (and TFLT).
__declspec(dllexport) uintptr_t g_rsxr_resume_TFLM = 0;

__declspec(dllexport) void __cdecl Rsxr_Mid_TFLM(Context& c) {
    const RsxrMid::GameFcw fcw(c);  // game code runs below: the game's x87 control word

    uint32_t state = 0, id = 0, song = 0, attrs = 0;

    if (!g_rsxr_tn_on || !Rsxr_SafeCopy(&state, RsxrMid::Ptr<void>(c.ebp + kTflmStateAt), sizeof state) ||
        !Rsxr_SafeCopy(&id, RsxrMid::Ptr<void>(state + rsxrtn::kFilterSelectedAt), sizeof id) ||
        !rsxrtn::FilterOf(id)) {
        return;
    }

    if (Rsxr_SafeCopy(&song, RsxrMid::Ptr<void>(c.ebp + kTflmSongAt), sizeof song)) {
        Rsxr_SafeCopy(&attrs, RsxrMid::Ptr<void>(song), sizeof attrs);
    }

    const uint32_t match = Rsxr_TnFilterMatch(RsxrMid::Ptr<void>(c.edi), RsxrMid::Ptr<void>(attrs), id);

    c.ebx = (c.ebx & ~0xFFu) | match;
    c.jump = static_cast<uint32_t>(g_rsxr_resume_TFLM) + kTflmReleaseFromResume;
}

// LBREC, LBSA and LBNSP (issue #692) sit right after the three calls of the label function 0x56A440, which returns a
// localized "Lead" or "Alternate Bass".
//
// LBREC - 0x6268AD in the arrangement record builder 0x625E70: EDI = the label, EBX = the Attributes. The builder
// copies the label to record +1Ch next, and 0x6292B0 numbers equal labels after that.
__declspec(dllexport) void __cdecl Rsxr_Mid_LBREC(Context& c) {
    const RsxrMid::GameFcw fcw(c);  // game code runs below: the game's x87 control word

    if (g_rsxr_tn_on) {
        Rsxr_TnLabelAttributes(RsxrMid::Ptr<void>(c.edi), RsxrMid::Ptr<void>(c.ebx));
    }
}

// LBSA - 0x5DDB1C in the Score Attack item builder 0x5DD8D0: EAX = the label.
__declspec(dllexport) void __cdecl Rsxr_Mid_LBSA(Context& c) {
    const RsxrMid::GameFcw fcw(c);  // game code runs below: the game's x87 control word

    uint32_t attributes = 0;

    if (g_rsxr_tn_on && Rsxr_SafeCopy(&attributes, RsxrMid::Ptr<void>(c.esp + kLbsaAttributesAt), sizeof attributes)) {
        Rsxr_TnLabelAttributes(RsxrMid::Ptr<void>(c.eax), RsxrMid::Ptr<void>(attributes));
    }
}

// LBNSP - 0x675A78 in the Nonstop Play entry builder 0x675430: EDI = the label. The Attributes are not at hand here.
__declspec(dllexport) void __cdecl Rsxr_Mid_LBNSP(Context& c) {
    const RsxrMid::GameFcw fcw(c);  // game code runs below: the game's x87 control word

    uint32_t id = 0;

    if (g_rsxr_tn_on && Rsxr_SafeCopy(&id, RsxrMid::Ptr<void>(c.ebp + kLbnspIdAt), sizeof id)) {
        Rsxr_TnLabelUuid(RsxrMid::Ptr<void>(c.edi), RsxrMid::Ptr<void>(id));
    }
}
}
