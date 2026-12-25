// Song setup S4 widens the song's detector to a 7/8-string guitar's count.
#include "features/pitch/pitch.h"
#include "features/publish/publish.h"
#include "features/strings/strings.h"
#include "model/instrument.h"
#include "model/slots.h"
#include "platform/field.h"
#include "platform/log.h"

namespace {
using rsxrmem::UncheckedField;
}  // namespace

// Lifecycle log line, capped. Exported so the emulator tests can stub it.
extern "C" __declspec(dllexport) __declspec(noinline) void __cdecl RsxrSong_Note(const char* what, const void* info,
                                                                                 unsigned a, unsigned b) {
    static volatile long lines = 0;

    if (RsxrLog_Upto(&lines, 200)) {
        RsxrLog("song detector: %s (info %p, %u, %u)", what, info, a, b);
    }
}

void RsxrSong_WidenDetector(void* session, void* detector, const RsxrInt16Vec* v) {
    if (!g_rsxr_native_publish || !session || !detector || !v) {
        return;
    }

    // Integer range checks avoid undefined pointer subtraction for malformed vectors.
    const uintptr_t begin = reinterpret_cast<uintptr_t>(v->begin), end = reinterpret_cast<uintptr_t>(v->end);
    if (!begin || end < begin || (end - begin) % sizeof(int16_t) ||
        end - begin > rsxr::kStringCapacity * sizeof(int16_t)) {
        return;
    }

    const size_t n = (end - begin) / sizeof(int16_t);
    const unsigned count = rsxr::GuitarStrings(n);
    auto* det = static_cast<uint8_t*>(detector);

    RsxrPitch_SetSongCount(det, 0);  // a previous song of this detector does not carry over
    if (count == rsxr::kStockGuitarStrings || rsxr::IsBassKind(UncheckedField<int>(det, rsxr::kDetInstrument))) {
        return;  // the stock width: nothing to widen
    }

    auto* guitar = UncheckedField<uint8_t*>(static_cast<uint8_t*>(session), rsxr::kSessionGuitar);
    auto* info = rsxr::GuitarInfo(guitar);

    if (!RsxrGs_InfoNative(info)) {
        RsxrSong_Note("not widened: the guitar's InstrumentInfo is not native", info, count, 0);
        return;
    }

    // GridBuild gave up on cells 6/7 after 5 s, so the extra strings have no neck. Keep the stock width.
    if (RsxrPublish_NeckFailed(guitar)) {
        RsxrSong_Note("not widened: the neck of this guitar failed (GridBuild timed out without cells 6/7)", info,
                      count, 0);
        return;
    }

    const unsigned built = UncheckedField<uint8_t>(info, rsxr::kInfoStrings);

    if (built != count) {
        RsxrSong_Note("not widened: the guitar was built with another string count (song, guitar)", info, count, built);
        return;
    }

    if (!RsxrPitch_Tailed(det, rsxrp::kTailDetector)) {
        RsxrSong_Note("not widened: the detector has no native tail", info, count, 0);
        return;
    }

    int16_t tuning[rsxr::kStringCapacity] = {};

    for (size_t i = 0; i < n; ++i) {
        tuning[i] = v->begin[i];
    }

    const int lowest = rsxrpubstate::Lowest(tuning, count);

    RsxrPitch_SetSongCount(det, count);
    UncheckedField<uint32_t>(det, rsxrp::kDetCount) = count;
    UncheckedField<int>(det, rsxr::kDetLowestOpen) = lowest;
    RsxrSong_Note("detector widened", info, count, unsigned(lowest));
}
