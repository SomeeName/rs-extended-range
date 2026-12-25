#include "features/diagrams/diagrams.h"
#include "movie_fixture.h"
#include "test.h"
#include "testutil.h"
#include <windows.h>
#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>

static std::vector<uint8_t> Bytes(const std::filesystem::path& p) {
    std::ifstream f(p, std::ios::binary);

    return std::vector<uint8_t>(std::istreambuf_iterator<char>(f), {});
}

TEST(diagrammovie_paths_are_exact_case_insensitive_and_support_data_prefix) {
    CHECK_EQ(rsxrdiagram::MovieTarget("DATA\\GFXASSETS\\LIBS\\CommonLib.GFX"), 0);
    CHECK_EQ(rsxrdiagram::MovieTarget("gfxassets/views/contentpanel.gfx"), 1);
    CHECK_EQ(rsxrdiagram::MovieTarget("data/gfxassets/views/ge_game.gfx"), 2);
    CHECK_EQ(rsxrdiagram::MovieTarget("other/gfxassets/libs/commonlib.gfx"), -1);
    CHECK_EQ(rsxrdiagram::MovieTarget("gfxassets/libs/commonlib.gfx.old"), -1);
    CHECK_EQ(rsxrdiagram::MovieTarget(nullptr), -1);
}

TEST(diagrammovie_cpp_swap_matches_all_three_owner_movies_and_refuses_tampering) {
    wchar_t exe[MAX_PATH];

    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    auto repo = std::filesystem::path(exe).parent_path().parent_path().parent_path();
    wchar_t home[MAX_PATH];

    GetEnvironmentVariableW(L"USERPROFILE", home, MAX_PATH);
    auto root = std::filesystem::path(home) / L"Desktop" / L"rocksmith-assets";
    const char* const paths[] = {"libs/commonlib.gfx", "views/contentpanel.gfx", "views/ge_game.gfx"};
    const char* const recipes[] = {"commonlib.rsxrda", "contentpanel.rsxrda", "ge_game.rsxrda"};
    const uint16_t sprites[] = {1103, 28, 26};

    for (int i = 0; i < 3; ++i) {
        auto original = Bytes(root / "static.psarc" / "gfxassets" / paths[i]);
        auto expected = Bytes(root / "edited2" / "gfx" / paths[i]);

        if (original.empty() || expected.empty()) {
            rsxrtest::Skip(paths[i]);  // absent owner movie
            continue;
        }

        auto recipe = Bytes(repo / "data" / "chord-diagrams" / recipes[i]);
        std::vector<uint8_t> out{42};

        CHECK(rsxrdiagram::SwapMovie(original.data(), original.size(), recipe.data(), recipe.size(), sprites[i], &out));
        CHECK(out == expected);

        for (auto malformed : {expected, std::vector<uint8_t>{1, 2, 3}}) {
            auto saved = out;

            CHECK(!rsxrdiagram::SwapMovie(malformed.data(), malformed.size(), recipe.data(), recipe.size(), sprites[i],
                                          &out));
            CHECK(saved == out);
        }

        auto r = recipe;

        r[20] ^= 1;
        CHECK(!rsxrdiagram::SwapMovie(original.data(), original.size(), r.data(), r.size(), sprites[i], &out));
        r = recipe;
        r[52] ^= 1;
        CHECK(!rsxrdiagram::SwapMovie(original.data(), original.size(), r.data(), r.size(), sprites[i], &out));
        CHECK(!rsxrdiagram::SwapMovie(original.data(), original.size(), recipe.data(), recipe.size() - 1, sprites[i],
                                      &out));
        auto compressed = original;

        compressed[0] = 'C';
        CHECK(!rsxrdiagram::SwapMovie(compressed.data(), compressed.size(), recipe.data(), recipe.size(), sprites[i],
                                      &out));
        std::printf("  %s C++ byte-identical (%zu bytes)\n", paths[i], expected.size());
    }
}

// FileOpener hook frame. Vtable 0x121F2C4 slot 3 is thiscall with 4 stack args and ret 0x10.
namespace {
struct FakeFile {
    const void* const* vt;
    std::vector<uint8_t> bytes;
    uint32_t pos = 0;
    int released = 0;
};

LONG __fastcall FfRel(FakeFile* f, void*) {
    return ++f->released;
}

uint32_t __fastcall FfRead(FakeFile* f, void*, void* p, uint32_t n) {
    n = std::min<uint32_t>(n, uint32_t(f->bytes.size()) - f->pos);
    std::memcpy(p, f->bytes.data() + f->pos, n);
    f->pos += n;

    return n;
}

uint32_t __fastcall FfSize(FakeFile* f, void*) {
    return uint32_t(f->bytes.size());
}

uint32_t __fastcall FfTell(FakeFile* f, void*) {
    return f->pos;
}

bool __fastcall FfSeek(FakeFile* f, void*, uint32_t p) {
    if (p > f->bytes.size()) {
        return false;
    }

    f->pos = p;

    return true;
}

const void* const kFfVt[] = {nullptr,        nullptr,        (void*)&FfRel, (void*)&FfRead,
                             (void*)&FfSize, (void*)&FfTell, (void*)&FfSeek};

struct Wrapper {
    uintptr_t vt;
    uint32_t refs;
    uint8_t* adapter;
};

struct Opened {
    void* self;
    const char* url;
    void* heap;
    int flags;
    int mode;
    int calls = 0;
    void* ret = nullptr;
};

Opened g_opened;

void* __fastcall FakeOpen(void* self, void*, const char* url, void* heap, int flags, int mode) {
    g_opened.self = self;
    g_opened.url = url;
    g_opened.heap = heap;
    g_opened.flags = flags;
    g_opened.mode = mode;
    ++g_opened.calls;

    return g_opened.ret;
}

using OpenCall = void*(__thiscall*)(void*, const char*, void*, int, int);
}  // namespace

TEST(diagrammovie_open_hook_frame_failure_paths_leave_wrapper_untouched) {
    auto hook = reinterpret_cast<OpenCall>(rsxrdiagram::OpenHookForTest());

    rsxrdiagram::SetOpenForTest(reinterpret_cast<void*>(&FakeOpen));
    rsxrtest::Restore restore_g_rsxr_diagrams(g_rsxr_diagrams);

    g_rsxr_diagrams = 1;
    // Recipe present but the movie is garbage, so SwapMovie refuses.
    rsxrdiagram::SetRecipeForTest(0, std::vector<uint8_t>(100, 7));
    FakeFile ff{kFfVt, std::vector<uint8_t>(64, 1)};
    uint8_t adapter[0x1c] = {};

    {
        FakeFile* pf = &ff;

        std::memcpy(adapter + 0x18, &pf, 4);
    }

    adapter[4] = 9;
    adapter[0x10] = 1;
    Wrapper w{0x121F748, 1, adapter};
    int dummy;

    // A non-target url calls the original with all four args and swaps nothing.
    g_opened.ret = &w;
    void* r = hook((void*)0x1234, "data\\gfxassets\\views\\other.gfx", &dummy, 0x21, 0x1B6);

    CHECK(r == &w);
    CHECK_EQ(g_opened.calls, 1);
    CHECK(g_opened.self == (void*)0x1234);
    CHECK(g_opened.heap == &dummy);
    CHECK_EQ(g_opened.flags, 0x21);
    CHECK_EQ(g_opened.mode, 0x1B6);
    // target url, unusable movie
    r = hook((void*)0x1234, "data\\gfxassets\\libs\\CommonLib.gfx", &dummy, 0x21, 0x1B6);
    CHECK(r == &w);
    CHECK_EQ(g_opened.calls, 2);
    CHECK(*reinterpret_cast<FakeFile**>(adapter + 0x18) == &ff);
    CHECK_EQ(ff.released, 0);
    CHECK_EQ(adapter[4], 9);
    CHECK_EQ(ff.pos, 0u);
    // null wrapper from the opener
    g_opened.ret = nullptr;
    CHECK(hook((void*)0x1234, "data\\gfxassets\\libs\\CommonLib.gfx", &dummy, 0x21, 0x1B6) == nullptr);
    // adapter / IFile missing
    g_opened.ret = &w;
    w.adapter = nullptr;
    CHECK(hook((void*)0x1234, "data\\gfxassets\\libs\\CommonLib.gfx", &dummy, 0x21, 0x1B6) == &w);
    w.adapter = adapter;
    *reinterpret_cast<void**>(adapter + 0x18) = nullptr;
    CHECK(hook((void*)0x1234, "data\\gfxassets\\libs\\CommonLib.gfx", &dummy, 0x21, 0x1B6) == &w);
    // With diagrams7=0 nothing is touched, even for a target url.
    *reinterpret_cast<FakeFile**>(adapter + 0x18) = &ff;
    g_rsxr_diagrams = 0;
    CHECK(hook((void*)0x1234, "data\\gfxassets\\libs\\CommonLib.gfx", &dummy, 0x21, 0x1B6) == &w);
    CHECK(*reinterpret_cast<FakeFile**>(adapter + 0x18) == &ff);
    const char* why = nullptr;

    rsxrdiagram::SetRecipeForTest(0, {});
    CHECK(!rsxrdiagram::SwapWrapperFile(&w, "data\\gfxassets\\libs\\CommonLib.gfx", &why));
    CHECK(why != nullptr);
    // A stream that was already read is never swapped, because the patched movie has no matching position.
    rsxrdiagram::SetRecipeForTest(0, {1});
    ff.pos = 3;
    why = nullptr;
    CHECK(!rsxrdiagram::SwapWrapperFile(&w, "data\\gfxassets\\libs\\CommonLib.gfx", &why));
    CHECK(why != nullptr && std::strstr(why, "position") != nullptr);
    CHECK(*reinterpret_cast<FakeFile**>(adapter + 0x18) == &ff);
    CHECK_EQ(ff.pos, 3u);
    ff.pos = 0;
    rsxrdiagram::SetRecipeForTest(0, {});
    rsxrdiagram::SetOpenForTest(nullptr);
}

namespace {
// Opens `movie` at `url` through the hook with recipe `target` loaded. The game's file must be released once and the
// new one, at position 0, must hold exactly `expected`.
void ExpectSwapped(int target, const char* url, const std::vector<uint8_t>& movie, const std::vector<uint8_t>& recipe,
                   const std::vector<uint8_t>& expected) {
    auto hook = reinterpret_cast<OpenCall>(rsxrdiagram::OpenHookForTest());

    rsxrdiagram::SetOpenForTest(reinterpret_cast<void*>(&FakeOpen));
    rsxrtest::Restore restore_g_rsxr_diagrams(g_rsxr_diagrams);

    g_rsxr_diagrams = 1;
    rsxrdiagram::SetRecipeForTest(target, recipe);
    FakeFile ff{kFfVt, movie, 0};
    uint8_t adapter[0x1c] = {};
    FakeFile* p = &ff;

    std::memcpy(adapter + 0x18, &p, 4);
    adapter[4] = 5;
    adapter[0x10] = 1;
    Wrapper w{0x121F748, 1, adapter};

    g_opened.ret = &w;
    CHECK(hook((void*)1, url, nullptr, 0x21, 0x1B6) == &w);
    rsxrdiagram::SetOpenForTest(nullptr);
    rsxrdiagram::SetRecipeForTest(target, {});
    CHECK_EQ(ff.released, 1);
    CHECK_EQ(adapter[4], 0);
    CHECK_EQ(adapter[0x10], 1);
    auto* nf = *reinterpret_cast<void***>(adapter + 0x18);

    CHECK(static_cast<void*>(nf) != static_cast<void*>(&ff));
    if (static_cast<void*>(nf) == static_cast<void*>(&ff)) {
        return;
    }

    auto vtable = *reinterpret_cast<void***>(nf);
    auto size = reinterpret_cast<uint32_t(__thiscall*)(void*)>(vtable[4])(nf);

    CHECK_EQ(size, uint32_t(expected.size()));
    std::vector<uint8_t> got(size);

    CHECK_EQ(reinterpret_cast<uint32_t(__thiscall*)(void*)>(vtable[5])(nf), 0u);
    CHECK_EQ(reinterpret_cast<uint32_t(__thiscall*)(void*, void*, uint32_t)>(vtable[3])(nf, got.data(), size), size);
    CHECK(got == expected);
    reinterpret_cast<LONG(__thiscall*)(void*)>(vtable[2])(nf);  // an owned file starts at refs=1 and is freed
}
}  // namespace

TEST(diagrammovie_open_hook_swaps_an_authored_movie) {
    const auto movie = rsxrtest::Movie();

    ExpectSwapped(1, "data\\gfxassets\\views\\ContentPanel.gfx", movie, rsxrtest::GrowingRecipe(movie),
                  rsxrtest::GrownMovie());
}

TEST(diagrammovie_open_hook_installs_owned_file_for_owner_movie) {
    wchar_t exe[MAX_PATH];

    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    auto repo = std::filesystem::path(exe).parent_path().parent_path().parent_path();
    wchar_t home[MAX_PATH];

    GetEnvironmentVariableW(L"USERPROFILE", home, MAX_PATH);
    auto root = std::filesystem::path(home) / L"Desktop" / L"rocksmith-assets";
    auto original = Bytes(root / "static.psarc" / "gfxassets" / "libs/commonlib.gfx");
    auto expected = Bytes(root / "edited2" / "gfx" / "libs/commonlib.gfx");

    if (original.empty() || expected.empty()) {
        rsxrtest::Skip("absent owner movie");
        return;
    }

    ExpectSwapped(0, "data\\gfxassets\\libs\\CommonLib.gfx", original,
                  Bytes(repo / "data" / "chord-diagrams" / "commonlib.rsxrda"), expected);
}
