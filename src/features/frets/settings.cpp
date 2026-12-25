// The fret bars' overlay status row. They have no ini keys since 1.0 and always span the extra strings.
#include "features/frets/frets.h"
#include "platform/uilayout.h"
#include <cstdio>
#include <iterator>

namespace {
bool LiveFrets(char* buf, size_t n) {
    RsxrFretsStats fr{};

    RsxrFrets_Stats(&fr);
    std::snprintf(buf, n, "%d guitar(s) applied", fr.applied);

    return g_rsxr_frets_on != 0;
}

using U = RsxrUiTab;
using K = RsxrUiKind;

const RsxrUiItem kUi[] = {
    {U::Status, K::OnOff, "fret extend", LiveFrets},
};
}  // namespace

const RsxrUiTable kRsxrFretUi = {kUi, int(std::size(kUi))};
