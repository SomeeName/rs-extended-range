#include "model/status.h"
#include "platform/branch.h"
#include "platform/build.h"
#include "platform/pattern.h"
#include "platform/sha256.h"
#include "tempfile.h"
#include "test.h"
#include <windows.h>
#include <cstring>
#include <vector>

namespace {
// FIPS 180-2 example: SHA-256("abc").
constexpr char kAbcHex[] = "BA7816BF8F01CFEA414140DE5DAE2223B00361A396177A9CB410FF61F20015AD";
// SHA-256 of the two Rocksmith2014.exe files that Steam installs.
constexpr char kSept2022Hex[] = "0D42E2FF3C7AF6843ECB81259CC64F1DDEFA1397B7CE53FDCF0A05D0B61A0DC3";
constexpr char kLearnAndPlayHex[] = "BB056959C0C6371D4ECF78F84C5D27E2FAE93A9D0258830C2A36F33E6A2778EB";

std::string HexOf(const RsxrSha256& h) {
    char hex[kRsxrSha256HexSize] = {};

    Rsxr_Sha256Hex(h, hex);

    return hex;
}
}  // namespace

TEST(sha256_of_a_buffer_and_a_file_agree_with_the_standard_vector) {
    const uint8_t abc[] = {'a', 'b', 'c'};
    RsxrSha256 mem{}, file{};

    CHECK(Rsxr_Sha256(abc, sizeof abc, mem));
    CHECK_EQ(HexOf(mem), std::string(kAbcHex));

    const std::wstring path = rsxrtest::TempIni(L"sha256", "abc");

    CHECK(Rsxr_Sha256File(path.c_str(), file));
    CHECK(Rsxr_Sha256Equal(mem, file));
    DeleteFileW(path.c_str());
    CHECK(!Rsxr_Sha256File(path.c_str(), file));  // gone, so false rather than a stale hash
}

TEST(known_exe_hashes_belong_to_their_builds) {
    CHECK(RsxrBuild_KnownExeSha256(RsxrBuild::September2022) == &kRsxrExeSha256Sept2022);
    CHECK(RsxrBuild_KnownExeSha256(RsxrBuild::LearnAndPlay) == &kRsxrExeSha256LearnAndPlay);
    CHECK(RsxrBuild_KnownExeSha256(RsxrBuild::Unknown) == nullptr);
    CHECK_EQ(HexOf(kRsxrExeSha256Sept2022), std::string(kSept2022Hex));
    CHECK_EQ(HexOf(kRsxrExeSha256LearnAndPlay), std::string(kLearnAndPlayHex));
}

TEST(exe_check_status_starts_pending_and_needs_a_known_hash_to_match) {
    RsxrExeCheckStatus s = RsxrStatus_ExeCheck();  // no other test sets it

    CHECK(!s.done && !s.known && !s.matches);
    RsxrStatus_SetExeCheck(false, true);  // no known hash is never reported as a match
    s = RsxrStatus_ExeCheck();
    CHECK(s.done && !s.known && !s.matches);
    RsxrStatus_SetExeCheck(true, false);
    s = RsxrStatus_ExeCheck();
    CHECK(s.known && !s.matches);
    RsxrStatus_SetExeCheck(true, true);
    CHECK(RsxrStatus_ExeCheck().matches);
}

TEST(branch_decoding_reads_detours) {
    const uint8_t jmp[] = {0xE9, 0x10, 0x00, 0x00, 0x00};
    RsxrBranch b = Rsxr_DecodeBranch(jmp, sizeof jmp, 0x401000);

    CHECK(b.kind == RsxrBranchKind::Jmp);
    CHECK_EQ(b.target, uintptr_t(0x401015));

    const uint8_t back[] = {0xE8, 0xFB, 0xFF, 0xFF, 0xFF};  // call to itself

    b = Rsxr_DecodeBranch(back, sizeof back, 0x401000);
    CHECK(b.kind == RsxrBranchKind::Call);
    CHECK_EQ(b.target, uintptr_t(0x401000));

    const uint8_t indirect[] = {0xFF, 0x25, 0x78, 0x56, 0x34, 0x12};

    b = Rsxr_DecodeBranch(indirect, sizeof indirect, 0x401000);
    CHECK(b.kind == RsxrBranchKind::JmpIndirect);
    CHECK_EQ(b.target, uintptr_t(0x12345678));

    const uint8_t plain[] = {0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x08};

    CHECK(Rsxr_DecodeBranch(plain, sizeof plain, 0x401000).kind == RsxrBranchKind::None);
    CHECK(Rsxr_DecodeBranch(jmp, sizeof jmp - 1, 0x401000).kind == RsxrBranchKind::None);
    CHECK(Rsxr_DecodeBranch(indirect, 5, 0x401000).kind == RsxrBranchKind::None);
    CHECK(Rsxr_DecodeBranch(nullptr, 0, 0).kind == RsxrBranchKind::None);
}

TEST(closest_match_finds_a_detoured_pattern) {
    RsxrPattern p;

    CHECK(Rsxr_ParsePattern("8D 4D A0 51 8B FE E8 ?? ?? ?? ?? 43 83 FB 08", p));
    std::vector<uint8_t> code(64, 0x90);
    const uint8_t hooked[] = {0x8D, 0x4D, 0xA0, 0x51, 0x8B, 0xFE, 0xE9, 1, 2, 3, 4, 0x43, 0x83, 0xFB, 0x08};
    const size_t at = 40;

    std::memcpy(code.data() + at, hooked, sizeof hooked);
    RsxrClosestMatch m;

    CHECK(Rsxr_FindClosest(code.data(), code.size(), p, p.bytes.size() / 2, m));
    CHECK_EQ(m.offset, at);
    CHECK_EQ(m.mismatches, size_t(1));  // E9 for E8; the rel32 is a wildcard
    CHECK_EQ(m.fixed, size_t(11));

    std::vector<uint8_t> nops(64, 0x90);

    CHECK(!Rsxr_FindClosest(nops.data(), nops.size(), p, p.bytes.size() / 2, m));     // nothing close enough
    CHECK(!Rsxr_FindClosest(code.data(), p.bytes.size() - 1, p, p.bytes.size(), m));  // shorter than the pattern
}
