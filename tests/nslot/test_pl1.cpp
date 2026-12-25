// PL1 plucks strings 6 and 7 of a chord. It leaves every register as it came, so the replayed `mov al,[ebp-10h]` keeps
// EAX's upper bytes like the stock code.
#include "bytes.h"
#include "executable.h"
#include "features/nslot/hooks.h"
#include "features/nslot/nslot.h"
#include "features/strings/strings.h"
#include "model/instrument.h"
#include "model/switches.h"
#include "platform/midhook.h"
#include "test.h"
#include "testutil.h"
#include <cstdint>
#include <cstring>
#include <vector>

extern "C" __declspec(dllexport) uintptr_t g_rsxr_fncopy_GSPK;

namespace {
struct Pluck {
    uint32_t string, sngFret, fret;
    const void* strings;
};

std::vector<Pluck> g_plucks;

void __fastcall Record(uint32_t string, uint32_t sngFret, const void* strings, uint32_t fret) {
    g_plucks.push_back({string, sngFret, fret, strings});
}

// Stands in for the native copy of Rnd_GuitarStrings_Pluck 0x59AD30: AL = string, EDX = SNG fret, then the
// GuitarStrings and the fret on the stack, `ret 8`. That is __fastcall except for AL.
struct FakePluck {
    rsxrtest::Executable code{0x0F, 0xB6, 0xC8,         // movzx ecx, al
                              0xE9, 0,    0,    0, 0};  // jmp Record

    FakePluck() {
        const auto rel = reinterpret_cast<uintptr_t>(&Record) - reinterpret_cast<uintptr_t>(code.p + 8);

        std::memcpy(code.p + 4, &rel, sizeof rel);
    }

    uintptr_t Entry() const { return reinterpret_cast<uintptr_t>(code.p); }
};

uint32_t Addr(const void* p) {
    return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(p));
}

// A session whose guitar has native strings, and a T8.
struct Rig {
    std::vector<uint8_t> t8 = std::vector<uint8_t>(rsxrns::kT8Size, 0xFF);
    std::vector<uint8_t> strings = std::vector<uint8_t>(rsxrgs::kGsSize);
    std::vector<uint8_t> info = std::vector<uint8_t>(rsxrgs::kInfoSize);
    std::vector<uint8_t> guitar = std::vector<uint8_t>(0x40);
    std::vector<uint8_t> session = std::vector<uint8_t>(0x380);
    FakePluck pluck;
    rsxrtest::Restore<uintptr_t> restoreStrings{g_rsxr_native_strings}, restoreCopy{g_rsxr_fncopy_GSPK};

    Rig() {
        using rsxrtest::Put;

        g_rsxr_native_strings = 1;
        g_rsxr_fncopy_GSPK = pluck.Entry();
        RsxrGs_InfoAllocated(info.data());
        Put<uint8_t>(info, rsxr::kInfoStrings, 8);
        Put(strings, rsxrgs::kMarkerOff, rsxrgs::kMarker);
        Put(strings, rsxrgs::kMagicOff, rsxrgs::kMagic);
        Put<uint8_t>(strings, rsxrgs::kTailComplete, 1);
        Put<void*>(strings, rsxrgs::kInfo, info.data());
        Put<void*>(guitar, rsxr::kGuitarStrings, strings.data());
        Put<void*>(session, rsxr::kSessionGuitar, guitar.data());
        g_plucks.clear();
    }

    ~Rig() { RsxrGs_InfoFreeSize(info.data()); }

    Rig(const Rig&) = delete;
    Rig& operator=(const Rig&) = delete;

    // One PL1 hit. EDI = T8 + 0x0A, [EBP+8] = the session.
    void Hit(uint8_t fret6, uint8_t fret7) {
        uint32_t frame[3] = {0, 0, Addr(session.data())};
        RsxrMid::Context c{};

        g_plucks.clear();
        t8[rsxrns::kT8Frets + 6] = fret6;
        t8[rsxrns::kT8Frets + 7] = fret7;
        c.edi = Addr(t8.data() + rsxrns::kTplFrets + 6);
        c.ebp = Addr(frame);
        c.eax = 0xA5A5A507;
        c.jump = 0x1234;
        Rsxr_Mid_PL1(c);
        CHECK(c.eax == 0xA5A5A507);
        CHECK(c.jump == 0x1234);
    }

    bool Plucked(size_t i, uint32_t string, uint32_t sngFret, uint32_t fret) const {
        return i < g_plucks.size() && g_plucks[i].string == string && g_plucks[i].sngFret == sngFret &&
               g_plucks[i].fret == fret && g_plucks[i].strings == strings.data();
    }
};
}  // namespace

TEST(nslot_pl1_plucks_the_played_extra_strings) {
    constexpr uint8_t kNone = 0xFF;
    Rig rig;

    rig.Hit(5, kNone);
    CHECK_EQ(g_plucks.size(), 1u);
    CHECK(rig.Plucked(0, 6, 5, 5));

    rig.Hit(kNone, 3);
    CHECK_EQ(g_plucks.size(), 1u);
    CHECK(rig.Plucked(0, 7, 3, 3));

    rig.Hit(0, 2);  // an open string is plucked at fret 1
    CHECK_EQ(g_plucks.size(), 2u);
    CHECK(rig.Plucked(0, 6, 0, 1));
    CHECK(rig.Plucked(1, 7, 2, 2));
}

TEST(nslot_pl1_without_an_extra_string_reads_no_session) {
    Rig rig;

    rsxrtest::Put<void*>(rig.session, rsxr::kSessionGuitar, nullptr);
    rig.Hit(0xFF, 0xFF);
    CHECK(g_plucks.empty());
}
