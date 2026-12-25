#include "d3d/devscan.h"
#include "d3d/present.h"
#include "d3d_fixture.h"
#include "test.h"
#include <windows.h>
#include <algorithm>
#include <cstring>
#include <d3d9.h>
#include <vector>

namespace {
using rsxrd3d::Device;
constexpr uintptr_t kBase = 0x10000000, kFn = 0x6F000000, kFnStep = 0x10;

void MakeRef(uintptr_t* ref) {
    for (unsigned i = 0; i < kRsxrDevSlots; ++i) {
        ref[i] = kFn + i * kFnStep;
    }
}

// A buffer of zeros with a copy of `table` at byte offset `at`.
std::vector<uint8_t> WithTable(size_t size, size_t at, const uintptr_t* table) {
    std::vector<uint8_t> buf(size);

    std::memcpy(buf.data() + at, table, kRsxrDevSlots * sizeof(uintptr_t));

    return buf;
}

int g_presents;
IDirect3DDevice9* g_seen;

void OnPresent(IDirect3DDevice9* dev) {
    ++g_presents;
    g_seen = dev;
}

bool Install(void** vt) {
    return RsxrPresent_InstallOnVtable(vt, RsxrPresentCallbacks{OnPresent, nullptr, nullptr, nullptr});
}

void Frame(IDirect3DDevice9* dev) {
    dev->BeginScene();
    dev->EndScene();
    dev->Present(nullptr, nullptr, nullptr, nullptr);
}
}  // namespace

TEST(devscan_matches_counts_equal_slots) {
    uintptr_t ref[kRsxrDevSlots], vt[kRsxrDevSlots];

    MakeRef(ref);
    std::memcpy(vt, ref, sizeof vt);
    CHECK_EQ(RsxrDevScan_Matches(vt, ref), kRsxrDevSlots);
    CHECK(RsxrDevScan_IsDeviceTable(vt, ref));

    vt[17] = 0x12345678;
    CHECK_EQ(RsxrDevScan_Matches(vt, ref), kRsxrDevSlots - 1);
    CHECK(RsxrDevScan_IsDeviceTable(vt, ref));

    vt[0] = 0x12345678;  // QueryInterface differs, so not a device table
    CHECK(!RsxrDevScan_IsDeviceTable(vt, ref));
}

TEST(devscan_needs_half_of_the_slots) {
    uintptr_t ref[kRsxrDevSlots], vt[kRsxrDevSlots];

    MakeRef(ref);
    std::memcpy(vt, ref, sizeof vt);

    for (unsigned i = kRsxrDevMinMatches; i < kRsxrDevSlots; ++i) {
        vt[i] = 0;
    }

    CHECK_EQ(RsxrDevScan_Matches(vt, ref), kRsxrDevMinMatches);
    CHECK(RsxrDevScan_IsDeviceTable(vt, ref));

    vt[1] = 0;
    CHECK(!RsxrDevScan_IsDeviceTable(vt, ref));
}

TEST(devscan_find_in_reports_tables_before_the_limit_only) {
    uintptr_t ref[kRsxrDevSlots];
    std::vector<uintptr_t> out;
    constexpr size_t kSize = 4096, kAt = 64;

    MakeRef(ref);
    const std::vector<uint8_t> buf = WithTable(kSize, kAt, ref);

    RsxrDevScan_FindIn(buf.data(), buf.size(), buf.size(), kBase, ref, 0, out);
    CHECK_EQ(out.size(), size_t(1));
    CHECK(!out.empty() && out[0] == kBase + kAt);

    out.clear();
    RsxrDevScan_FindIn(buf.data(), buf.size(), kAt, kBase, ref, 0, out);
    CHECK(out.empty());

    RsxrDevScan_FindIn(buf.data(), buf.size(), buf.size(), kBase, ref, kBase + kAt, out);  // the skipped table
    CHECK(out.empty());
}

TEST(devscan_find_in_ignores_a_table_cut_off_at_the_end) {
    uintptr_t ref[kRsxrDevSlots];
    std::vector<uintptr_t> out;
    const size_t size = kRsxrDevSlots * sizeof(uintptr_t) + sizeof(uintptr_t);
    std::vector<uint8_t> buf(size);

    MakeRef(ref);
    std::memcpy(buf.data() + 2 * sizeof(uintptr_t), ref, size - 2 * sizeof(uintptr_t));
    RsxrDevScan_FindIn(buf.data(), buf.size(), buf.size(), kBase, ref, 0, out);
    CHECK(out.empty());
    RsxrDevScan_FindIn(buf.data(), sizeof(uintptr_t), sizeof(uintptr_t), kBase, ref, 0, out);
    CHECK(out.empty());
}

// A device of the test process is found without being passed in, and the hook adopts it at its first Present.
TEST(devscan_finds_a_live_device_and_adopts_it_at_present) {
    Device d;
    if (!rsxrd3d::Have(d)) {
        return;
    }

    RsxrPresent_UninstallForTests();
    g_presents = 0;
    g_seen = nullptr;
    RsxrDevRef ref;

    CHECK(RsxrDevScan_MakeRef(ref));
    RsxrDevScanStats st;
    const std::vector<uintptr_t> tables = RsxrDevScan_Find(ref, &st);
    const auto vt = *reinterpret_cast<uintptr_t* const*>(d.dev);

    CHECK(std::find(tables.begin(), tables.end(), reinterpret_cast<uintptr_t>(vt)) != tables.end());
    CHECK(ref.shared || std::find(tables.begin(), tables.end(), ref.ownTable) == tables.end());
    CHECK(st.bytes > 0);

    CHECK(Install(reinterpret_cast<void**>(vt)));
    CHECK(!RsxrPresent_Adopted());
    Frame(d.dev);
    CHECK(RsxrPresent_Adopted());
    Frame(d.dev);
    CHECK(g_seen == d.dev);
    CHECK_EQ(g_presents, 2);  // the Present that names the device already draws
    RsxrPresent_UninstallForTests();
}

TEST(devscan_uninstall_vtable_restores_an_unused_table) {
    Device d;
    if (!rsxrd3d::Have(d)) {
        return;
    }

    RsxrPresent_UninstallForTests();
    void** vt = *reinterpret_cast<void***>(d.dev);
    void* const o16 = vt[16];
    void* const o17 = vt[17];

    CHECK(Install(vt));
    CHECK(vt[17] == reinterpret_cast<void*>(&Rsxr_Thunk_Present));
    RsxrPresent_UninstallVtable();
    CHECK(vt[16] == o16 && vt[17] == o17);
    CHECK(!RsxrPresent_Installed());
    CHECK(Install(vt));
    RsxrPresent_UninstallForTests();
}

// While we waited, the table's memory was freed and used for something else.
TEST(devscan_uninstall_vtable_leaves_reused_memory_alone) {
    void* table[kRsxrDevSlots] = {};
    void* const reused = &table[3];

    RsxrPresent_UninstallForTests();
    table[16] = &table[1];
    table[17] = &table[2];
    CHECK(Install(table));
    table[16] = reused;
    RsxrPresent_UninstallVtable();
    CHECK(table[16] == reused);
    CHECK(table[17] == &table[2]);
    CHECK(!RsxrPresent_Installed());
    RsxrPresent_UninstallForTests();
}
