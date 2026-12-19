// The vtable hook: install and recheck of slot 65 (SetTexture only), overlay draws, other devices, faults.
// clang-format off: initguid.h must come before d3d9.h (sorting would put it after)
#include <windows.h>
#include <initguid.h>   // this file only: defines the SDK's IIDs for iid_texture9_matches_the_sdk
#include <d3d9.h>
// clang-format on
#include "d3d/iids.h"
#include "d3d/sehread.h"
#include "d3d/swap.h"
#include "d3d/worker.h"
#include "swap_fixture.h"
#include "test.h"
#include <cstring>

using namespace rsxrswapfix;

TEST(d3d_device_discovery_accepts_our_installed_texture_hooks) {
    Device d;
    if (!rsxrd3d::Have(d)) {
        return;
    }

    Begin();
    IDirect3DTexture9* stock = rsxrd3d::MakeTex(d.dev, Stock(1));
    uintptr_t lo = 0, hi = 0;

    CHECK(Rsxr_ImageRange(GetModuleHandleW(L"d3d9.dll"), &lo, &hi));
    CHECK(RsxrRamp_DeviceOfForTests(reinterpret_cast<uintptr_t>(stock), lo, hi) == d.dev);
    CHECK(RsxrSwap_InstallOn(d.dev));
    CHECK(RsxrRamp_DeviceOfForTests(reinterpret_cast<uintptr_t>(stock), lo, hi) == d.dev);
    End(d.dev);
    CHECK_EQ(stock->Release(), 0ul);
}

TEST(d3d_overlay_binds_never_paint) {
    Device d;
    if (!rsxrd3d::Have(d)) {
        return;
    }

    Begin();
    IDirect3DTexture9* stock = rsxrd3d::MakeTex(d.dev, Stock(1));

    Add(stock);
    CHECK(RsxrSwap_InstallOn(d.dev));
    RsxrSwap_SetOverlayDrawing(d.dev, true);
    CHECK(SUCCEEDED(d.dev->SetTexture(0, stock)));
    CHECK(RsxrCand_Find(stock)->state == RsxrCandState::Pending);
    CHECK(rsxrd3d::SameImages(rsxrd3d::ReadTex(stock), Stock(1)));
    RsxrSwap_SetOverlayDrawing(d.dev, false);
    CHECK(SUCCEEDED(d.dev->SetTexture(0, stock)));
    CHECK(RsxrCand_Find(stock)->state == RsxrCandState::Painted);
    CHECK(Bound(d.dev, 0) == static_cast<IDirect3DBaseTexture9*>(stock));
    End(d.dev);
    CHECK_EQ(stock->Release(), 0ul);
}

TEST(iid_texture9_matches_the_sdk) {
    CHECK(IsEqualGUID(kRsxrIID_Texture9, IID_IDirect3DTexture9));
}

TEST(thunk_prologue_is_hotpatchable) {
    const uint8_t want[5] = {0x8B, 0xFF, 0x55, 0x8B, 0xEC};

    CHECK(std::memcmp(reinterpret_cast<const void*>(&Rsxr_Thunk_SetTexture), want, 5) == 0);
}

TEST(d3d_install_patches_slot_65_only_and_is_idempotent) {
    Device d;
    if (!rsxrd3d::Have(d)) {
        return;
    }

    Begin();
    void** vt = *reinterpret_cast<void***>(d.dev);
    void* const o64 = vt[64];
    void* const o65 = vt[65];
    HMODULE m = nullptr;

    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       static_cast<LPCWSTR>(o65), &m);
    CHECK(m == GetModuleHandleW(L"d3d9.dll"));  // the slot is d3d9's SetTexture before we touch it
    Capturing cap;

    CHECK(RsxrSwap_InstallOn(d.dev));
    CHECK(vt[64] == o64);  // GetTexture stays d3d9's: nothing is swapped, nothing to hide
    CHECK(vt[65] == reinterpret_cast<void*>(&Rsxr_Thunk_SetTexture));
    CHECK(Logged("-> hooked; RSMods (xinput1_3.dll) absent", "(body d3d9.dll)"));
    CHECK(RsxrSwap_InstallOn(d.dev));
    CHECK(vt[65] == reinterpret_cast<void*>(&Rsxr_Thunk_SetTexture));
    CHECK_EQ(Lines().size(), size_t(1));  // the second install changes and logs nothing
    End(d.dev);
    CHECK(vt[64] == o64 && vt[65] == o65);
}

// d3d9.dll 10.0.26100 gives each device its own vtable copy (heap, read-write), so the slot patch reaches
// only the hooked device. A runtime with one shared class vtable would send other devices through the
// hook as well: that path is driven here by calling the thunk directly.
TEST(d3d_install_reaches_only_the_hooked_device) {
    Device d1, d2;
    if (!rsxrd3d::Have(d1) || !rsxrd3d::Have(d2)) {
        return;
    }

    void** vt2 = *reinterpret_cast<void***>(d2.dev);
    void* const o65 = vt2[65];

    Begin();
    CHECK(RsxrSwap_InstallOn(d1.dev));

    if (*reinterpret_cast<void**>(d1.dev) != *reinterpret_cast<void**>(d2.dev)) {
        std::printf("  d3d9: per-device vtables (the hook reaches only the hooked device)\n");
        CHECK(vt2[65] == o65);
    } else {
        std::printf("  d3d9: one shared device vtable\n");
    }

    End(d1.dev);
}

TEST(d3d_other_device_is_never_painted_from) {
    using SetTex = HRESULT(__stdcall*)(IDirect3DDevice9*, DWORD, IDirect3DBaseTexture9*);
    const auto hook = reinterpret_cast<SetTex>(&Rsxr_Thunk_SetTexture);
    Device d1, d2;
    if (!rsxrd3d::Have(d1) || !rsxrd3d::Have(d2)) {
        return;
    }

    Begin();
    IDirect3DTexture9* s1 = rsxrd3d::MakeTex(d1.dev, Stock(1));
    IDirect3DTexture9* s2 = rsxrd3d::MakeTex(d2.dev, Stock(1));

    Add(s2, RsxrFamily::Note, "dev2/note_gradient_map.dds");
    RsxrSwap_InstallOn(d1.dev);
    CHECK(SUCCEEDED(hook(d2.dev, 1, s2)));  // as if d2 shared the hooked vtable
    CHECK(Bound(d2.dev, 1) == static_cast<IDirect3DBaseTexture9*>(s2));
    CHECK(RsxrCand_Find(s2)->state == RsxrCandState::Pending);  // painted only from the hooked device's thread
    Add(s1);
    d1.dev->SetTexture(1, s1);
    CHECK(RsxrCand_Find(s1)->state == RsxrCandState::Painted || RsxrCand_Find(s2)->state == RsxrCandState::Painted);
    d2.dev->SetTexture(1, nullptr);
    End(d1.dev);
    s2->Release();
    CHECK_EQ(s1->Release(), 0ul);
}

TEST(d3d_recheck_rehooks_only_when_d3d9_restored_the_slot) {
    Device d;
    if (!rsxrd3d::Have(d)) {
        return;
    }

    Begin();
    void** vt = *reinterpret_cast<void***>(d.dev);
    void* const o64 = vt[64];
    void* const o65 = vt[65];

    RsxrSwap_InstallOn(d.dev);
    Capturing cap;

    RsxrSwap_Recheck();  // ours: nothing to do
    CHECK(Lines().empty());
    vt[65] = o65;  // the runtime rewrote its copy
    RsxrSwap_Recheck();
    CHECK(vt[65] == reinterpret_cast<void*>(&Rsxr_Thunk_SetTexture) && vt[64] == o64);
    CHECK(Logged("slot 65 was reset", "hooked again"));
    void* const foreign = o64;

    vt[65] = foreign;  // someone else's hook: left alone
    RsxrSwap_Recheck();
    CHECK(vt[65] == foreign);
    CHECK(Logged("not ours, not d3d9's"));
    vt[65] = reinterpret_cast<void*>(&Rsxr_Thunk_SetTexture);
    End(d.dev);
    CHECK(vt[64] == o64 && vt[65] == o65);
}

TEST(d3d_hook_survives_a_fault) {
    Device d;
    if (!rsxrd3d::Have(d)) {
        return;
    }

    Begin();
    IDirect3DTexture9* stock = rsxrd3d::MakeTex(d.dev, Stock(1));

    Add(stock);
    RsxrSwap_InstallOn(d.dev);
    RsxrSwap_InjectFaultForTests(true);
    Capturing cap;

    CHECK(SUCCEEDED(d.dev->SetTexture(1, stock)));
    CHECK(Bound(d.dev, 1) == static_cast<IDirect3DBaseTexture9*>(stock));
    CHECK(Logged("left as it is: fault while painting"));
    CHECK(Has(Stats(), "faults=1"));
    CHECK(RsxrCand_Find(stock)->state == RsxrCandState::Refused);
    RsxrSwap_InjectFaultForTests(false);
    d.dev->SetTexture(1, stock);  // refused: left as it is from now on, no second fault
    CHECK(rsxrd3d::SameImages(rsxrd3d::ReadTex(stock), Stock(1)));
    CHECK(Has(Stats(), "faults=1"));
    End(d.dev);
    CHECK_EQ(stock->Release(), 0ul);
}
