// The three hooks that translate a native package while the game loads it. Everything after them sees only the
// internal form.
#include "features/native/native.h"
#include "features/tones/tones.h"
#include "model/extendedsongs.h"
#include "model/nativemanifest.h"
#include "model/nativesng.h"
#include "platform/log.h"
#include "platform/midhook.h"
#include "platform/safecopy.h"
#include <windows.h>
#include <cstring>
#include <string>
#include <vector>

extern "C" {
__declspec(dllexport) uintptr_t g_rsxr_resume_XI1 = 0;
}

namespace {

constexpr uint32_t kXi1Length = 7;
constexpr size_t kMaxBody = 64u << 20;
volatile LONG g_bodyLogged = 0, g_jsonLogged = 0, g_packageLogged = 0, g_sectionLogged = 0;

enum class Result { NotNative, Converted, Failed };

Result ConvertInPlace(uintptr_t buffer, size_t size) {
    uint8_t head[4]{};

    if (!buffer || size < sizeof head || !Rsxr_SafeCopy(head, reinterpret_cast<const void*>(buffer), sizeof head) ||
        !rsxrnative::IsNative(head, sizeof head)) {
        return Result::NotNative;
    }

    const bool log = RsxrLog_Upto(&g_bodyLogged, 200);

    if (size > kMaxBody) {
        if (log) {
            RsxrLog("native: SNXR body of %zu bytes is too large: load refused", size);
        }

        return Result::Failed;
    }

    std::vector<uint8_t> body(size);
    if (!Rsxr_SafeCopy(body.data(), reinterpret_cast<const void*>(buffer), size)) {
        return Result::Failed;
    }

    const unsigned instrument = size > 6 ? body[5] : 0, strings = size > 6 ? body[6] : 0;
    char why[200] = "";
    const rsxrnative::Status st = rsxrnative::Convert(body.data(), size, &body, why, sizeof why);

    if (st != rsxrnative::Status::Ok || body.size() != size ||
        !Rsxr_SafeStore(reinterpret_cast<void*>(buffer), body.data(), size)) {
        if (log) {
            RsxrLog("native: SNXR body (%zu bytes) not converted (status %d: %s): load refused", size, int(st), why);
        }

        return Result::Failed;
    }

    if (log) {
        RsxrLog("native: SNXR body converted in place: %s, %u strings, %zu bytes", instrument ? "bass" : "guitar",
                strings, size);
    }

    return Result::Converted;
}

void RewriteJson(const char** cursor) {
    thread_local std::string buffer;
    const char* text = *cursor;

    if (!text) {
        return;
    }

    // The value's own extent, because the buffer isn't always zero-terminated right after the closing bracket.
    const size_t size = rsxrnative::JsonExtent(text, rsxrnative::kMaxManifestText);
    rsxrnative::ManifestStats stats;

    const bool rewritten = size && rsxrnative::RewriteManifest(text, size, &buffer, &stats);

    for (const std::string& song : stats.extendedSongs) {
        rsxr::AddExtendedSong(song);
    }

    if (stats.sectionProblem && RsxrLog_Upto(&g_sectionLogged, 50)) {
        RsxrLog("native: extended arrangements of a shared package ignored: %s", stats.sectionProblem);
    }

    if (!rewritten) {
        return;
    }

    *cursor = buffer.c_str();

    if (RsxrLog_Upto(&g_jsonLogged, 200)) {
        if (stats.shared) {
            RsxrLog("native: shared package: %d extended arrangement(s) added", stats.shared);
        }

        RsxrLog("native: manifest text of %zu bytes: %d native arrangement(s) rewritten to the current form%s", size,
                stats.rewritten, stats.bad ? " - INVALID native arrangement(s) made six-string" : "");
    }
}

}  // namespace

extern "C" bool __cdecl RsxrNative_OnBody(uintptr_t buffer, uint32_t size) {
    try {
        return ConvertInPlace(buffer, size) != Result::Failed;
    } catch (...) {
        return false;  // the stock parser must not run over an SNXR body
    }
}

extern "C" void __cdecl RsxrNative_OnJson(const char** cursor) {
    try {
        if (cursor) {
            RewriteJson(cursor);
        }
    } catch (...) {
        // Allocation failure: the game parses the original text.
    }
}

// XI1 hooks 0x558DD6 in SNG_Song_Load 0x558BD0 on the loader thread, after the inflate checks. The body stream is at
// ESP + 0x14 (+0x10 buffer, +0x18 size). The thunk replays `lea edx,[esp+0x14]; lea eax,[ebx+0x34]`. A body that
// can't be converted goes to the loader's own failure exit, the target of the `jne rel32` that ends 3 bytes before
// the site. Must not throw.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_XI1(RsxrMid::Context& c) {
    const uint32_t buffer = RsxrMid::Dword(c.esp + 0x24);
    const uint32_t size = RsxrMid::Dword(c.esp + 0x2C);
    const bool accepted = RsxrNative_OnBody(buffer, size);

    RsxrTones_SongLoaded(c.ebx, accepted);

    if (accepted) {
        return;
    }

    const uint32_t site = static_cast<uint32_t>(g_rsxr_resume_XI1) - kXi1Length;

    c.jump = site - 3 + RsxrMid::Dword(site - 7);
}

// JM1 hooks 0x889010, the entry of the game's JSON parser. cdecl args: output, 0, pointer to the text cursor. The
// text is zero-terminated. All callers pass through here, and none uses the cursor after the call or frees it.
// The rewritten text lives in one buffer per thread until that thread's next rewrite. The entry isn't re-entered,
// because nested values go through the value parsers. The thunk replays `push ebp; mov ebp,esp; and esp,-8`.
// Must not throw.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_JM1(RsxrMid::Context& c) {
    RsxrNative_OnJson(RsxrMid::Ptr<const char*>(RsxrMid::Dword(c.esp + 0xC)));
}

// PN1 hooks 0x8A34D0 in the PSARC open function 0x8A3440, a `cmp eax,"PSAR"` on the header's magic. The function has
// just stored the magic byte-swapped at [ebp-0x70], and the header is copied from there. We turn a native magic into
// the stock one in both places and the thunk replays the compare. Without this hook the game drops the package.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_PN1(RsxrMid::Context& c) {
    if (c.eax != rsxrnative::kPackageMagic) {
        return;
    }

    c.eax = rsxrnative::kStockMagic;
    *RsxrMid::Ptr<uint32_t>(c.ebp - 0x70) = rsxrnative::kStockMagic;

    if (RsxrLog_Upto(&g_packageLogged, 50)) {
        RsxrLog("native: package with the PSXR magic accepted");
    }
}
