#pragma once
#include <cstdint>
#include <vector>

struct RsxrSite;

// The game builds RSXR runs on, told apart by the exe's PE checksum (startup.cpp FindGameText).
//
// Every game address in the mod is written as the September 2022 address (its fixed base 0x400000). Learn & Play has
// ASLR: its own site table (sites_lp.json, tools/gen_lp_sites.py) stores image addresses as they would be at the
// preferred base 0x400000, and the load offset `RsxrBuild_Delta` (load base - 0x400000, 0 for September 2022) is
// added at run time. Rsxr_GameVA turns a September 2022 address into the running build's address.
enum class RsxrBuild : uint8_t {
    Unknown,
    September2022,  // Steam Remastered, PE checksum 0x00B13D7C, fixed image base
    LearnAndPlay,   // Steam Remastered Learn & Play (December 2024), PE checksum 0x0176EC34, ASLR
};

constexpr uint32_t kRsxrChecksumSept2022 = 0x00B13D7Cu;
constexpr uint32_t kRsxrChecksumLearnAndPlay = 0x0176EC34u;
constexpr uintptr_t kRsxrPreferredBase = 0x400000u;

// One entry of the Learn & Play address map (tools/gen_addrmap.py, sorted by `sept`).
struct RsxrAddrPair {
    uint32_t sept;  // September 2022 address
    uint32_t lp;    // Learn & Play address at the preferred base 0x400000
};

// From the PE checksum; Unknown for any other exe.
RsxrBuild RsxrBuild_FromChecksum(uint32_t checksum);
// Set once at startup, before any site is resolved. `map` is the Learn & Play address map (startup.cpp passes the
// generated one); it must stay valid for the whole process.
void RsxrBuild_Set(RsxrBuild build, uintptr_t imageBase, const RsxrAddrPair* map, int count);
RsxrBuild RsxrBuild_Current();
uintptr_t RsxrBuild_Delta();
const char* RsxrBuild_Name(RsxrBuild build);

// The running build's address of the September 2022 address `va`: `va` itself on September 2022, the mapped address
// (tools/lp_addrmap.py, src/generated/addrmap.generated.h) plus the load offset on Learn & Play. 0 when Learn & Play
// has no mapping for it (the caller's feature must then stay off).
uintptr_t Rsxr_GameVA(uint32_t va);

// A September 2022 game address that becomes the running build's address wherever it is used as a number
// (`uintptr_t(kX)`, `vt == kX`, `c.jump = kX`). For constants: `constexpr RsxrVA kFindPath{0x889CA0};`.
struct RsxrVA {
    uint32_t sept;

    constexpr explicit RsxrVA(uint32_t va) : sept(va) {}

    operator uintptr_t() const { return Rsxr_GameVA(sept); }
};

// The same for inline asm, which can only read memory: `value` (the first member, so `mov eax, dword ptr g_x` reads
// it) holds the September 2022 address until RsxrBuild_Set puts the running build's address there. Declare one with
// RSXR_GAME_VAR: it is constant-initialised (correct before any constructor runs) and lives in the section
// RsxrBuild_Set walks.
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
