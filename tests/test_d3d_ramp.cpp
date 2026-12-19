// The stock ramps: painted in place (eagerly and at the bind), refusals, recolour, stale, busy and gone candidates.
#include "d3d/swap.h"
#include "d3d/worker.h"
#include "features/colours/colours.h"
#include "swap_fixture.h"
#include "test.h"
#include <cstring>
#include <vector>

using namespace rsxrswapfix;

namespace {
// A stock candidate on a hooked device, painted by the first bind. Returns it (caller releases).
IDirect3DTexture9* Painted(IDirect3DDevice9* dev, const std::vector<RsxrImage>& lv, const RsxrSwapCfg& cfg = kCfg) {
    Begin(cfg);
    IDirect3DTexture9* stock = rsxrd3d::MakeTex(dev, lv);

    Add(stock);
    RsxrSwap_InstallOn(dev);
    dev->SetTexture(1, stock);

    return stock;
}
}  // namespace

TEST(d3d_stock_ramp_is_painted_in_place_and_stays_bound) {
    Device d;
    if (!rsxrd3d::Have(d)) {
        return;
    }

    Capturing cap;
    IDirect3DTexture9* stock = Painted(d.dev, Stock(1));

    CHECK(Bound(d.dev, 1) == static_cast<IDirect3DBaseTexture9*>(stock));  // never another texture
    CHECK(RsxrCand_Find(stock)->state == RsxrCandState::Painted);
    CHECK(rsxrd3d::SameImages(rsxrd3d::ReadTex(stock), Expected(Stock(1))));
    // The first-sight line: what the ramp is, rows 7 / 15, what the paint did.
    CHECK(Logged("ramp: note d3d=", "fmt=22 pool=1 levels=1 256x128 usage=00000000"));
    CHECK(Logged("row 7 (lines 56-63): R ", "row 15 (lines 120-127): R "));
    CHECK(Logged("painted levels 0-0 (", "lines), read-back ok"));
    CHECK(Has(Stats(), "paints=1 paint-failures=0"));
    CHECK_EQ(Refs(stock), 1ul);  // no reference kept
    End(d.dev);
    CHECK_EQ(stock->Release(), 0ul);
}

TEST(d3d_levels_where_the_bands_collide_stay_as_they_were) {
    Device d;
    if (!rsxrd3d::Have(d)) {
        return;
    }

    for (unsigned levels : {1u, 4u, 9u}) {
        Capturing cap;
        IDirect3DTexture9* stock = Painted(d.dev, Stock(levels));

        CHECK(rsxrd3d::SameImages(rsxrd3d::ReadTex(stock), Expected(Stock(levels))));
        CHECK(Logged(levels > 1 ? "painted levels 0-1 (" : "painted levels 0-0 ("));
        End(d.dev);
        CHECK_EQ(stock->Release(), 0ul);
    }
}

TEST(d3d_found_ramp_is_painted_before_its_first_bind) {
    Device d;
    if (!rsxrd3d::Have(d)) {
        return;
    }

    Begin();
    IDirect3DTexture9* stock = rsxrd3d::MakeTex(d.dev, Stock(1));
    IDirect3DTexture9* other = rsxrd3d::MakeTex(d.dev, Stock(1));

    Add(stock);
    RsxrSwap_InstallOn(d.dev);
    d.dev->SetTexture(0, other);  // any bind: the found ramp is painted now
    CHECK(RsxrCand_Find(stock)->state == RsxrCandState::Painted);
    CHECK(rsxrd3d::SameImages(rsxrd3d::ReadTex(stock), Expected(Stock(1))));
    CHECK(rsxrd3d::SameImages(rsxrd3d::ReadTex(other), Stock(1)));  // not a candidate, no RSMods: untouched
    End(d.dev);
    other->Release();
    CHECK_EQ(stock->Release(), 0ul);
}

TEST(d3d_default_pool_ramp_is_left_as_it_is) {
    Device d;
    if (!rsxrd3d::Have(d)) {
        return;
    }

    Begin();
    IDirect3DTexture9* stock = rsxrd3d::MakeTex(d.dev, Stock(1), D3DFMT_X8R8G8B8, D3DPOOL_DEFAULT);

    CHECK(stock != nullptr);
    if (!stock) {
        return;
    }

    Add(stock);
    RsxrSwap_InstallOn(d.dev);
    Capturing cap;

    d.dev->SetTexture(1, stock);
    CHECK(Bound(d.dev, 1) == static_cast<IDirect3DBaseTexture9*>(stock));
    CHECK(RsxrCand_Find(stock)->state == RsxrCandState::Refused);
    CHECK(Logged("pool=0", "not painted: pool is not MANAGED"));
    CHECK(Has(Stats(), "paint-failures=1"));
    End(d.dev);
    CHECK_EQ(stock->Release(), 0ul);
}

TEST(d3d_dxt1_ramp_is_left_as_it_is) {
    Device d;
    if (!rsxrd3d::Have(d)) {
        return;
    }

    IDirect3DTexture9* stock = nullptr;

    if (FAILED(d.dev->CreateTexture(256, 128, 1, 0, D3DFMT_DXT1, D3DPOOL_MANAGED, &stock, nullptr))) {
        CHECK(!"DXT1 texture");
        return;
    }

    Begin();
    Add(stock);
    RsxrSwap_InstallOn(d.dev);

    {
        Capturing cap;

        d.dev->SetTexture(0, stock);
        CHECK(RsxrCand_Find(stock)->state == RsxrCandState::Refused);
        CHECK(Logged("ramp: note", "not painted: DXT ramps are not painted"));
        CHECK(Bound(d.dev, 0) == static_cast<IDirect3DBaseTexture9*>(stock));
    }

    End(d.dev);
    CHECK_EQ(stock->Release(), 0ul);
}

TEST(d3d_embedded_texture_that_is_no_ramp_is_left_as_it_is) {
    Device d;
    if (!rsxrd3d::Have(d)) {
        return;
    }

    Begin();
    IDirect3DTexture9* tex = rsxrd3d::MakeTex(d.dev, Stock(1));  // every line differs: no colour ramp
    IDirect3DTexture9* ramp = rsxrd3d::MakeTex(d.dev, rsxrfix::UniformStock(1));

    Add(tex, RsxrFamily::Embedded, "(NIF texture)");
    Add(ramp, RsxrFamily::Embedded, "(NIF ramp)");
    RsxrSwap_InstallOn(d.dev);
    Capturing cap;

    d.dev->SetTexture(0, tex);
    d.dev->SetTexture(0, ramp);
    CHECK(RsxrCand_Find(tex)->state == RsxrCandState::Refused);
    CHECK(Logged("not painted: not a colour ramp"));
    CHECK(rsxrd3d::SameImages(rsxrd3d::ReadTex(tex), Stock(1)));
    CHECK(RsxrCand_Find(ramp)->state == RsxrCandState::Painted);
    CHECK(rsxrd3d::SameImages(rsxrd3d::ReadTex(ramp), Expected(rsxrfix::UniformStock(1))));
    End(d.dev);
    tex->Release();
    ramp->Release();
}

TEST(d3d_recolour_paints_every_ramp_again) {
    Device d;
    if (!rsxrd3d::Have(d)) {
        return;
    }

    const auto lv = Stock(4);
    IDirect3DTexture9* stock = Painted(d.dev, lv);
    IDirect3DTexture9* other = rsxrd3d::MakeTex(d.dev, Stock(1));
    RsxrSwapCfg next = kCfg;

    next.rgb[0] = 0x123456;
    next.rgb[1] = 0x654321;
    Capturing cap;

    RsxrSwap_RequestRecolour(next.rgb);
    d.dev->SetTexture(0, other);  // the next bind on the render thread
    CHECK(Logged("ramp: new colours 123456 / 654321", "1 stock ramps to paint again"));
    CHECK(RsxrCand_Find(stock)->state == RsxrCandState::Painted);
    CHECK(rsxrd3d::SameImages(rsxrd3d::ReadTex(stock), Expected(lv, next)));
    CHECK(!Logged("painted levels"));    // a repaint logs only failures
    RsxrSwap_RequestRecolour(next.rgb);  // the same colours again: nothing to do
    d.dev->SetTexture(0, other);
    CHECK(Has(Stats(), "paints=2 "));
    End(d.dev);
    CHECK_EQ(other->Release(), 0ul);
    CHECK_EQ(stock->Release(), 0ul);
}

TEST(d3d_reconcile_retires_a_refusal_when_the_engine_object_changes) {
    Begin();
    void* const tex = reinterpret_cast<void*>(0x10000000);

    CHECK(RsxrCand_Add(tex, RsxrFamily::Note, "note_gradient_map.dds", 0x1000) >= 0);
    RsxrCand_Find(tex)->state = RsxrCandState::Refused;
    RsxrTexWalk walk;
    RsxrTexFound found{};

    found.d3d = reinterpret_cast<uintptr_t>(tex);
    found.family = RsxrFamily::Note;
    found.obj = 0x2000;
    walk.found.push_back(found);
    RsxrRamp_Reconcile(walk);
    CHECK(RsxrCand_Find(tex) == nullptr);
    CHECK(RsxrCand_Add(tex, found.family, "note_gradient_map.dds", found.obj) >= 0);
    CHECK(RsxrCand_Find(tex)->state == RsxrCandState::Pending);
    CHECK_EQ(RsxrCand_Find(tex)->obj, uintptr_t(0x2000));
    RsxrCand_ResetForTests();
}

TEST(d3d_reconcile_retires_a_painted_ramp_gone_from_the_list_at_once) {
    Begin();
    void* const tex = reinterpret_cast<void*>(0x10000000);
    void* const busy = reinterpret_cast<void*>(0x10000100);

    RsxrCand_Add(tex, RsxrFamily::Note, "note_gradient_map.dds", 0x1000);
    RsxrCand_Add(busy, RsxrFamily::Additive, "gradient_map_additive.dds", 0x3000);
    RsxrCand_Find(tex)->state = RsxrCandState::Painted;
    RsxrCand_Find(busy)->state = RsxrCandState::Busy;
    Capturing cap;

    RsxrRamp_Reconcile(RsxrTexWalk{});
    CHECK(RsxrCand_Find(tex) == nullptr);  // nothing held: no render-thread release step
    CHECK(Logged("ramp: candidate gone: note", "(painted), slot freed"));
    CHECK(RsxrCand_Find(busy) != nullptr);  // the render thread is painting it
    RsxrCand_ResetForTests();
}

TEST(d3d_stale_candidate_is_retired_not_painted) {
    Device d;
    if (!rsxrd3d::Have(d)) {
        return;
    }

    Begin();
    IDirect3DTexture9* stock = rsxrd3d::MakeTex(d.dev, Stock(1));

    Add(stock);
    RsxrSwap_InstallOn(d.dev);
    g_verdict = 0;  // the engine no longer holds this pointer (freed, address reused)
    Capturing cap;

    d.dev->SetTexture(1, stock);
    CHECK(RsxrCand_Find(stock) == nullptr);
    CHECK(Logged("ramp: drop stale note"));
    CHECK(rsxrd3d::SameImages(rsxrd3d::ReadTex(stock), Stock(1)));
    CHECK_EQ(Refs(stock), 1ul);  // no reference taken
    End(d.dev);
    stock->Release();
}

TEST(d3d_busy_list_lock_leaves_it_pending_until_the_next_bind) {
    Device d;
    if (!rsxrd3d::Have(d)) {
        return;
    }

    Begin();
    IDirect3DTexture9* stock = rsxrd3d::MakeTex(d.dev, Stock(1));

    Add(stock);
    RsxrSwap_InstallOn(d.dev);
    g_verdict = -1;  // the game holds its list lock
    d.dev->SetTexture(1, stock);
    CHECK(RsxrCand_Find(stock)->state == RsxrCandState::Pending);
    CHECK(rsxrd3d::SameImages(rsxrd3d::ReadTex(stock), Stock(1)));
    g_verdict = 1;
    d.dev->SetTexture(1, stock);
    CHECK(RsxrCand_Find(stock)->state == RsxrCandState::Painted);
    End(d.dev);
    CHECK_EQ(stock->Release(), 0ul);
}

TEST(d3d_eager_fault_leaves_the_ramp_as_it_is) {
    Device d;
    if (!rsxrd3d::Have(d)) {
        return;
    }

    Begin();
    IDirect3DTexture9* stock = rsxrd3d::MakeTex(d.dev, Stock(1));
    IDirect3DTexture9* other = rsxrd3d::MakeTex(d.dev, Stock(1));

    CHECK(stock && other);
    if (!stock || !other) {
        return;
    }

    Add(stock);
    CHECK(RsxrSwap_InstallOn(d.dev));
    RsxrSwap_InjectFaultForTests(true);
    d.dev->SetTexture(0, other);
    RsxrSwap_InjectFaultForTests(false);
    CHECK(Bound(d.dev, 0) == static_cast<IDirect3DBaseTexture9*>(other));
    CHECK(RsxrCand_Find(stock) && RsxrCand_Find(stock)->state == RsxrCandState::Refused);
    CHECK(rsxrd3d::SameImages(rsxrd3d::ReadTex(stock), Stock(1)));
    End(d.dev);
    CHECK_EQ(stock->Release(), 0ul);
    other->Release();
}
