#pragma once
#include "platform/sha256.h"
#include <cstdint>
#include <vector>

struct RsxrSite;

// The game builds RSXR supports, told apart by the exe's PE checksum.
//
// Game addresses in the mod are September 2022 addresses at the fixed base 0x400000. Learn & Play uses ASLR. Its site
// table stores addresses at base 0x400000, and RsxrBuild_Delta (load base - 0x400000) is added at run time.
enum class RsxrBuild : uint8_t {
    Unknown,
    September2022,  // PE checksum 0x00B13D7C, fixed image base
    LearnAndPlay,   // Steam Remastered Learn & Play (December 2024), PE checksum 0x0176EC34, ASLR
};

constexpr uint32_t kRsxrChecksumSept2022 = 0x00B13D7Cu;
constexpr uint32_t kRsxrChecksumLearnAndPlay = 0x0176EC34u;
constexpr uintptr_t kRsxrPreferredBase = 0x400000u;

// SHA-256 of each build's packed Rocksmith2014.exe. A matching checksum with a different hash means a modified exe.
// Sept 2022: 0D42E2FF3C7AF6843ECB81259CC64F1DDEFA1397B7CE53FDCF0A05D0B61A0DC3
// Learn & Play: BB056959C0C6371D4ECF78F84C5D27E2FAE93A9D0258830C2A36F33E6A2778EB
inline constexpr RsxrSha256 kRsxrExeSha256Sept2022 = {{
    0x0D, 0x42, 0xE2, 0xFF, 0x3C, 0x7A, 0xF6, 0x84, 0x3E, 0xCB, 0x81, 0x25, 0x9C, 0xC6, 0x4F, 0x1D,
    0xDE, 0xFA, 0x13, 0x97, 0xB7, 0xCE, 0x53, 0xFD, 0xCF, 0x0A, 0x05, 0xD0, 0xB6, 0x1A, 0x0D, 0xC3,
}};
inline constexpr RsxrSha256 kRsxrExeSha256LearnAndPlay = {{
    0xBB, 0x05, 0x69, 0x59, 0xC0, 0xC6, 0x37, 0x1D, 0x4E, 0xCF, 0x78, 0xF8, 0x4C, 0x5D, 0x27, 0xE2,
    0xFA, 0xE9, 0x3A, 0x9D, 0x02, 0x58, 0x83, 0x0C, 0x2A, 0x36, 0xF3, 0x3E, 0x6A, 0x27, 0x78, 0xEB,
}};

// One entry of the Learn & Play address map (tools/gen_addrmap.py, sorted by `sept`).
struct RsxrAddrPair {
    uint32_t sept;
    uint32_t lp;  // at base 0x400000
};

// From the PE checksum; Unknown for any other exe.
RsxrBuild RsxrBuild_FromChecksum(uint32_t checksum);
// Set once at startup before any site resolves. `map` must stay valid for the process.
void RsxrBuild_Set(RsxrBuild build, uintptr_t imageBase, const RsxrAddrPair* map, int count);
RsxrBuild RsxrBuild_Current();
uintptr_t RsxrBuild_Delta();
const char* RsxrBuild_Name(RsxrBuild build);
// The known exe hash of `build`, nullptr for Unknown.
const RsxrSha256* RsxrBuild_KnownExeSha256(RsxrBuild build);

// The running build's address of September 2022 address `va`. On Learn & Play it is the mapped address plus the load
// offset, or 0 without a mapping, and the feature must then stay off. Before RsxrBuild_Set it returns `va` unchanged,
// so code that reads the settings must not call it.
uintptr_t Rsxr_GameVA(uint32_t va);

// A September 2022 game address that becomes the running build's address wherever it is used as a number
// (`uintptr_t(kX)`, `vt == kX`, `c.jump = kX`). For constants: `constexpr RsxrVA kFindPath{0x889CA0};`.
struct RsxrVA {
    uint32_t sept;

    constexpr explicit RsxrVA(uint32_t va) : sept(va) {}

    operator uintptr_t() const { return Rsxr_GameVA(sept); }
};

// The same for inline asm, which can only read memory. `value` is the first member and holds the running build's
// address after RsxrBuild_Set. Declare one with RSXR_GAME_VAR so it is constant-initialized in the walked section.
struct RsxrGameVar {
    uintptr_t value;
    uint32_t sept;

    constexpr explicit RsxrGameVar(uint32_t va) : value(va), sept(va) {}
};

#pragma section(".rsxrgv$a", read, write)
#pragma section(".rsxrgv$m", read, write)
#pragma section(".rsxrgv$z", read, write)
#define RSXR_GAME_VAR(name, va)                                                                                        \
    __declspec(allocate(".rsxrgv$m")) RsxrGameVar name {                                                               \
        va                                                                                                             \
    }

// A site's image-address fields (`relocs`: byte offsets, "2 9") get the load offset added. `bytes` holds the site's
// expect or write bytes. False when a field runs past the bytes or the list does not parse.
bool Rsxr_ApplyRelocs(const RsxrSite& site, std::vector<uint8_t>& bytes);
