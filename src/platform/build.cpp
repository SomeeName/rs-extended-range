#include "platform/build.h"
#include "platform/sites.h"
#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace {
RsxrBuild g_build = RsxrBuild::Unknown;
uintptr_t g_delta = 0;
const RsxrAddrPair* g_map = nullptr;
int g_mapCount = 0;
// Bounds of the RSXR_GAME_VAR section. The linker sorts .rsxrgv$a, $m, $z and may pad between objects with zeros.
__declspec(allocate(".rsxrgv$a")) RsxrGameVar g_varsBegin{0};
__declspec(allocate(".rsxrgv$z")) RsxrGameVar g_varsEnd{0};
}  // namespace

RsxrBuild RsxrBuild_FromChecksum(uint32_t checksum) {
    switch (checksum) {
        case kRsxrChecksumSept2022:
            return RsxrBuild::September2022;
        case kRsxrChecksumLearnAndPlay:
            return RsxrBuild::LearnAndPlay;
        default:
            return RsxrBuild::Unknown;
    }
}

void RsxrBuild_Set(RsxrBuild build, uintptr_t imageBase, const RsxrAddrPair* map, int count) {
    g_build = build;
    g_map = map;
    g_mapCount = map ? count : 0;
    g_delta = build == RsxrBuild::LearnAndPlay ? imageBase - kRsxrPreferredBase : 0;

    for (RsxrGameVar* v = &g_varsBegin + 1; v < &g_varsEnd; ++v) {
        if (v->sept) {
            v->value = Rsxr_GameVA(v->sept);
        }
    }
}

RsxrBuild RsxrBuild_Current() {
    return g_build;
}

uintptr_t RsxrBuild_Delta() {
    return g_delta;
}

const char* RsxrBuild_Name(RsxrBuild build) {
    switch (build) {
        case RsxrBuild::September2022:
            return "September 2022";
        case RsxrBuild::LearnAndPlay:
            return "Learn & Play";
        default:
            return "unknown";
    }
}

const RsxrSha256* RsxrBuild_KnownExeSha256(RsxrBuild build) {
    switch (build) {
        case RsxrBuild::September2022:
            return &kRsxrExeSha256Sept2022;
        case RsxrBuild::LearnAndPlay:
            return &kRsxrExeSha256LearnAndPlay;
        default:
            return nullptr;
    }
}

uintptr_t Rsxr_GameVA(uint32_t va) {
    if (g_build != RsxrBuild::LearnAndPlay) {
        return va;
    }

    const RsxrAddrPair* end = g_map + g_mapCount;
    const RsxrAddrPair* it =
        std::lower_bound(g_map, end, va, [](const RsxrAddrPair& p, uint32_t v) { return p.sept < v; });

    return it != end && it->sept == va ? it->lp + g_delta : 0;
}

bool Rsxr_ApplyRelocs(const RsxrSite& site, std::vector<uint8_t>& bytes) {
    if (!site.relocs || !*site.relocs) {
        return true;
    }

    const char* p = site.relocs;

    while (*p) {
        char* end = nullptr;
        const unsigned long off = std::strtoul(p, &end, 10);

        if (end == p || off + 4 > bytes.size()) {
            return false;
        }

        uint32_t v;

        std::memcpy(&v, bytes.data() + off, 4);
        v += static_cast<uint32_t>(g_delta);
        std::memcpy(bytes.data() + off, &v, 4);
        p = end;

        while (*p == ' ') {
            ++p;
        }
    }

    return true;
}
