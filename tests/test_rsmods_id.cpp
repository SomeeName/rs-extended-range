#include "features/menuload/menuload.h"
#include "hook_rules.h"
#include "model/status.h"
#include "platform/rsmods_id.h"
#include "test.h"
#include "testutil.h"
#include <cwchar>
#include <vector>

namespace {
// A version block's string table as UTF-16 bytes: "key\0value\0" pairs.
std::vector<unsigned char> Block(const wchar_t* key, const wchar_t* value) {
    std::vector<unsigned char> out;

    for (const wchar_t* text : {key, value}) {
        const auto* p = reinterpret_cast<const unsigned char*>(text);

        out.insert(out.end(), p, p + (std::wcslen(text) + 1) * sizeof(wchar_t));
    }

    return out;
}

using O = RsxrSiteOwner;
}  // namespace

TEST(rsmods_version_block_needs_the_whole_value) {
    const std::vector<unsigned char> rsmods = Block(L"ProductName", L"RSMods");
    const std::vector<unsigned char> other = Block(L"ProductName", L"RSModsFake");
    const std::vector<unsigned char> prefixed = Block(L"ProductName", L"FakeRSMods");
    const std::vector<unsigned char> xinput = Block(L"ProductName", L"Microsoft DirectX for Windows");

    CHECK(Rsxr_VersionNamesRsmods(rsmods.data(), rsmods.size()));
    CHECK(!Rsxr_VersionNamesRsmods(other.data(), other.size()));
    CHECK(!Rsxr_VersionNamesRsmods(prefixed.data(), prefixed.size()));
    CHECK(!Rsxr_VersionNamesRsmods(xinput.data(), xinput.size()));
    CHECK(!Rsxr_VersionNamesRsmods(nullptr, 0));
}

TEST(rsmods_file_needs_name_and_version) {
    const std::vector<unsigned char> rsmods = Block(L"InternalName", L"RSMods");
    const std::vector<unsigned char> xinput = Block(L"InternalName", L"XInput1_3.dll");

    CHECK(Rsxr_IsRsmodsFile(L"xinput1_3.dll", rsmods.data(), rsmods.size()));
    CHECK(Rsxr_IsRsmodsFile(L"XINPUT1_3.DLL", rsmods.data(), rsmods.size()));
    CHECK(!Rsxr_IsRsmodsFile(L"xinput1_3.dll", xinput.data(), xinput.size()));  // the system DLL or another proxy
    CHECK(!Rsxr_IsRsmodsFile(L"RSMods.dll", rsmods.data(), rsmods.size()));     // not loaded as the game's proxy
    CHECK(!Rsxr_IsRsmodsFile(nullptr, rsmods.data(), rsmods.size()));
}

TEST(handled_by_rsmods_when_rsmods_holds_the_sites_we_could_not_write) {
    // RSMods' Fast Load holds the two menu functions, and RSXR's other two menu sites were rolled back to stock.
    const O fastLoad[] = {O::Rsmods, O::Stock, O::Stock, O::Rsmods};
    const O both[] = {O::Rsmods, O::Rsmods};

    CHECK(Rsxr_HandledByRsmods(fastLoad, 4));
    CHECK(Rsxr_HandledByRsmods(both, 2));
}

TEST(not_handled_by_rsmods_otherwise) {
    const O ours[] = {O::Ours, O::Ours, O::Ours, O::Ours};  // RSXR's retry is installed, so RSMods failed closed
    const O mixed[] = {O::Rsmods, O::Ours};                 // part ours, so not RSMods' job alone
    const O other[] = {O::Rsmods, O::Other};                // a third program is involved
    const O stock[] = {O::Stock, O::Stock};                 // the code was not found, a real failure
    const O otherOnly[] = {O::Other, O::Stock, O::Stock, O::Stock};

    CHECK(!Rsxr_HandledByRsmods(ours, 4));
    CHECK(!Rsxr_HandledByRsmods(mixed, 2));
    CHECK(!Rsxr_HandledByRsmods(other, 2));
    CHECK(!Rsxr_HandledByRsmods(stock, 2));
    CHECK(!Rsxr_HandledByRsmods(otherOnly, 4));
    CHECK(!Rsxr_HandledByRsmods(nullptr, 0));
}

TEST(feature_handled_elsewhere_is_off_but_not_reported) {
    rsxrtest::Restore restoreRetry(g_rsxr_menu_retry);

    Rsxr_ResetFeatureFailures();

    const char* names[kRsxrStatusMaxDisabledGroups];

    CHECK(Rsxr_SetFeatureHandledBy(RsxrFeature::MenuLoad, "RSMods' Fast Load"));
    CHECK(Rsxr_FeatureDisabled(RsxrFeature::MenuLoad));
    CHECK(Rsxr_FeatureHandledBy(RsxrFeature::MenuLoad) != nullptr);
    CHECK_EQ(RsxrStatus_DisabledGroups(names, kRsxrStatusMaxDisabledGroups), 0);
    CHECK(!Rsxr_SetFeatureHandledBy(RsxrFeature::Core, "RSMods"));
    Rsxr_ResetFeatureFailures();
    CHECK(Rsxr_FeatureHandledBy(RsxrFeature::MenuLoad) == nullptr);
}
