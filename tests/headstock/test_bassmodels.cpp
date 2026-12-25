#include "asset_state.h"
#include "features/headstock/assetload.h"
#include "features/headstock/assetload_config.h"
#include "features/headstock/assetload_scene.h"
#include "features/headstock/state.h"
#include "test.h"
#include <windows.h>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>

// Which model files a five- or six-string bass frame gets (BassModels), with builds that can't succeed here: there is
// no package in the test folder.

using rsxrhead::g_head;

namespace {
constexpr const char* kFrame = "data/assets/gameplay/guitar_bass_inline/bass_thunder.nif";
constexpr const char* kFrameLh = "data/assets/gameplay/guitar_bass_inline/bass_thunder_lh.nif";
constexpr long kUntried = 0, kBuilt = 2, kFailed = 3;

struct Rtti {
    const char* name;
    const Rtti* parent;
};

const Rtti kNodeRtti{"NiNode", nullptr};

const void* __fastcall NodeRtti(const void*, void*) {
    return &kNodeRtti;
}

void* const kNodeVtable[3] = {nullptr, nullptr, reinterpret_cast<void*>(&NodeRtti)};

struct Node {
    alignas(4) uint8_t b[0xE0] = {};

    explicit Node(const char* name) {
        void* const* vtable = kNodeVtable;

        std::memcpy(b, &vtable, sizeof vtable);
        std::memcpy(b + rsxrasset::kName, &name, sizeof name);
    }
};

// A loaded nif resource whose top node has a peg locator and, for a bass, string_size_7.
struct Frame {
    Node top{"Scene Root"}, peg{"Locator_Peg_1"}, segment;
    uint8_t* kids[2] = {peg.b, segment.b};
    uint8_t* tops[1] = {top.b};
    alignas(4) uint8_t stream[rsxrasset::kStreamTopCount + 4] = {};
    alignas(4) uint8_t resource[rsxrasset::kResStream + 4] = {};

    explicit Frame(const char* segmentName) : segment(segmentName) {
        uint8_t** children = kids;
        uint8_t** objects = tops;
        uint8_t* s = stream;
        const uint16_t slots = 2;
        const uint32_t count = 1;

        std::memcpy(top.b + rsxrasset::kChildren, &children, sizeof children);
        std::memcpy(top.b + rsxrasset::kChildSlots, &slots, sizeof slots);
        std::memcpy(stream + rsxrasset::kStreamTop, &objects, sizeof objects);
        std::memcpy(stream + rsxrasset::kStreamTopCount, &count, sizeof count);
        std::memcpy(resource + rsxrasset::kResStream, &s, sizeof s);
    }
};

// An empty model folder, with selfbuild=1 and nothing tried yet.
class ModelDir {
    const rsxrtest::AssetState state_;
    std::filesystem::path root_;

public:
    ModelDir() {
        wchar_t temp[MAX_PATH] = {};

        GetTempPathW(MAX_PATH, temp);
        root_ = std::filesystem::path(temp) / ("rsxr_bassmodels_" + std::to_string(GetCurrentProcessId()));
        std::filesystem::remove_all(root_);
        std::filesystem::create_directories(root_);
        rsxrasset::g_config = {};
        rsxrasset::g_config.dir = rsxrasset::g_config.sbDllDir = root_.wstring() + L"\\";
        g_head.sbBass = true;
        Builds(kUntried, false);
    }

    ~ModelDir() {
        std::error_code ignored;

        std::filesystem::remove_all(root_, ignored);
    }

    ModelDir(const ModelDir&) = delete;
    ModelDir& operator=(const ModelDir&) = delete;

    static void Builds(long state, bool stale) {
        g_head.sbShared = state;

        for (int hand : {rsxrhead::kRight, rsxrhead::kLeft}) {
            g_head.hands[hand].sbBass = state;
            g_head.hands[hand].sbBassStale = stale;
        }
    }

    std::wstring Path(const wchar_t* name) const { return (root_ / name).wstring(); }

    void Put(const wchar_t* name) const { std::ofstream(root_ / name, std::ios::binary) << "model"; }
};
}  // namespace

TEST(bassmodels_failed_rebuild_keeps_the_earlier_models) {
    const ModelDir dir;
    Frame bass("string_size_7");
    std::wstring fewer;

    dir.Put(L"rsxr_bass5.nif");
    dir.Put(L"rsxr_bass6.nif");
    dir.Builds(kUntried, true);  // an update brought a new package
    CHECK(rsxrasset::BassModels(kFrame, bass.resource, fewer) == dir.Path(L"rsxr_bass6.nif"));
    CHECK(fewer == dir.Path(L"rsxr_bass5.nif"));
    CHECK_EQ(long(g_head.sbShared), kFailed);
    // The next bass frame doesn't build again and gets the same models.
    fewer.clear();
    CHECK(rsxrasset::BassModels(kFrame, bass.resource, fewer) == dir.Path(L"rsxr_bass6.nif"));
    CHECK(fewer == dir.Path(L"rsxr_bass5.nif"));

    // The bass kit alone fails.
    dir.Builds(kUntried, true);
    g_head.sbShared = kBuilt;
    CHECK(rsxrasset::BassModels(kFrame, bass.resource, fewer) == dir.Path(L"rsxr_bass6.nif"));
    CHECK_EQ(long(g_head.hands[rsxrhead::kRight].sbBass), kFailed);
}

TEST(bassmodels_failed_build_uses_the_one_model_that_is_there) {
    const ModelDir dir;
    Frame bass("string_size_7");
    std::wstring fewer;

    CHECK(rsxrasset::BassModels(kFrame, bass.resource, fewer).empty());  // none, so the stock headstock stays
    CHECK(fewer.empty());
    CHECK_EQ(long(g_head.sbShared), kFailed);

    dir.Builds(kUntried, false);
    dir.Put(L"rsxr_bass5.nif");
    CHECK(rsxrasset::BassModels(kFrame, bass.resource, fewer) == dir.Path(L"rsxr_bass5.nif"));
    CHECK(fewer.empty());
    CHECK_EQ(long(g_head.sbShared), kFailed);
}

TEST(bassmodels_left_handed_frame_gets_its_own_models) {
    const ModelDir dir;
    Frame bass("string_size_7");
    std::wstring fewer;

    dir.Put(L"rsxr_bass5.nif");
    dir.Put(L"rsxr_bass6.nif");
    dir.Builds(kUntried, true);
    CHECK(rsxrasset::BassModels(kFrameLh, bass.resource, fewer).empty());
    dir.Put(L"rsxr_bass5_lh.nif");
    dir.Put(L"rsxr_bass6_lh.nif");

    // Only the mirrored kit fails.
    dir.Builds(kBuilt, true);
    g_head.hands[rsxrhead::kLeft].sbBass = kUntried;
    CHECK(rsxrasset::BassModels(kFrameLh, bass.resource, fewer) == dir.Path(L"rsxr_bass6_lh.nif"));
    CHECK(fewer == dir.Path(L"rsxr_bass5_lh.nif"));
    CHECK_EQ(long(g_head.hands[rsxrhead::kLeft].sbBass), kFailed);
}

TEST(bassmodels_builds_only_when_a_bass_frame_needs_it) {
    const ModelDir dir;
    Frame bass("string_size_7"), other("string_size_6");
    std::wstring fewer;

    dir.Builds(kUntried, true);
    CHECK(rsxrasset::BassModels(kFrame, other.resource, fewer).empty());
    CHECK(rsxrasset::BassModels("data/assets/gameplay/inlay/skull.nif", bass.resource, fewer).empty());
    CHECK_EQ(long(g_head.sbShared), kUntried);

    dir.Put(L"rsxr_bass5.nif");
    dir.Put(L"rsxr_bass6.nif");
    dir.Builds(kUntried, false);
    CHECK(rsxrasset::BassModels(kFrame, bass.resource, fewer) == dir.Path(L"rsxr_bass6.nif"));
    CHECK_EQ(long(g_head.sbShared), kUntried);  // current models need no build
}
