#include "features/headstock/assetload.h"
#include <cstring>
#include <cwchar>
#include <iterator>
#include <string>

// The pure name and path rules of the headstock model.
using namespace rsxrasset;

namespace {
// A .nif resource name split up, lower case with '/' separators.
struct NifName {
    std::string low, base;
    size_t slash;
    bool lh;  // a left-handed model
};

bool ParseNifName(const char* name, NifName& out) {
    if (!name) {
        return false;
    }

    const size_t len = std::strlen(name);
    if (len < 5 || len > 240 || _stricmp(name + len - 4, ".nif") != 0) {
        return false;
    }

    out.low.assign(name, len);

    for (char& ch : out.low) {
        ch = char((ch >= 'A' && ch <= 'Z') ? ch + 32 : ch == '\\' ? '/' : ch);
    }

    out.slash = out.low.find_last_of('/');
    out.base = out.low.substr(out.slash + 1, out.low.size() - out.slash - 1 - 4);
    out.lh = out.base.size() >= 3 && out.base.compare(out.base.size() - 3, 3, "_lh") == 0;

    return !out.base.empty();
}

// "X:..." or a UNC path, kept as it is.
bool IsAbsoluteWin(const std::wstring& v) {
    return (v.size() > 1 && v[1] == L':') || (v.size() > 1 && v[0] == L'\\' && v[1] == L'\\');
}

std::wstring WithSeparator(const std::wstring& dir) {
    std::wstring out = dir;

    if (out.back() != L'\\' && out.back() != L'/') {
        out += L'\\';
    }

    return out;
}

std::wstring Trimmed(std::wstring v) {
    while (!v.empty() && (v.back() == L' ' || v.back() == L'\t')) {
        v.pop_back();
    }

    size_t k = 0;

    while (k < v.size() && (v[k] == L' ' || v[k] == L'\t')) {
        ++k;
    }

    v.erase(0, k);

    return v;
}
}  // namespace

std::wstring RsxrAsset_EditedPath(const char* name, const std::wstring& dir, const std::wstring& suffix) {
    if (!name || dir.empty()) {
        return {};
    }

    NifName n;

    if (!ParseNifName(name, n) || n.low.find("/gameplay/guitar") == std::string::npos) {
        return {};
    }

    const std::string& base = n.base;

    for (char ch : base) {
        if (!((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '_' || ch == '-' || ch == '.')) {
            return {};
        }
    }

    if (base.find("..") != std::string::npos) {
        return {};
    }

    std::wstring out = WithSeparator(dir);

    out.append(base.begin(), base.end());
    out += suffix;
    out += L".nif";

    return out;
}

// The bass frame folders, the 2x2 one and the in-line one.
const char* const kBassFolders[] = {"/gameplay/guitar_bass/", "/gameplay/guitar_bass_inline/"};

// Extended bass. The bass headstock frames of both folders get our in-line model rsxr_bass<n>[_lh].nif, n = 6 for a
// six-string bass, else 5. There is no 2+2 model. Bass pegs sit on frame locators, so the model must carry
// Locator_Peg_k and string_size_<k+6> for each string. "" for anything else.
std::wstring RsxrAsset_BassPath(const char* name, const std::wstring& dir, unsigned strings, bool* leftHanded) {
    NifName n;

    if (dir.empty() || !ParseNifName(name, n) || n.base.compare(0, 5, "bass_") != 0) {
        return {};
    }

    const std::string folder = n.low.substr(0, n.slash + 1);
    const bool lh = n.lh;
    const auto in = [&](const char* f) {
        return folder.size() >= std::strlen(f) &&
               folder.compare(folder.size() - std::strlen(f), std::strlen(f), f) == 0;
    };
    bool known = false;

    for (const char* f : kBassFolders) {
        known = known || in(f);
    }

    if (!known) {
        return {};
    }

    if (leftHanded) {
        *leftHanded = lh;
    }

    return WithSeparator(dir) + (strings == 6 ? L"rsxr_bass6" : L"rsxr_bass5") + (lh ? L"_lh" : L"") + L".nif";
}

// The layouts the in-line model replaces, one row per value of the game's headstock option. The game loads one frame
// per hand from the row's folder. CONFIRMED by an asset dump and run logs:
//   in-line: guitar_standard_inline/epi_wilshire_cherry.nif and _lh, stock part Wilshire_RH / Wilshire_LH
//   3+3:     guitar_standard/gib_lespaul.nif and _lh, stock part LP_RH / LP_LH, pegs guitar_standard/peg_bakelite.nif
// No row needs an attach transform. Both models hang under an identity "Scene Root", and the nut and string spans match
// between Wilshire_RH and LP_RH, so the in-line model sits on a 3+3 neck exactly as on an in-line one. Show() culls the
// stock parts as siblings of rsxr_alt, not by name, so stockRh/stockLh are only logged.
// On 3+3, the tuner letters of pegs >= count/2 are turned round (CONFIRMED 0x5B1B53..0x5B1B7D), so LT1 reports such a
// guitar as in-line. The game picks the peg model by the profile option (0x5965A0), so peg_bakelite.nif gets the
// in-line peg merged in, swapped in per peg, with the bakelite letter and arrow locators renamed.
const HeadLayout kLayouts[] = {
    {"6 in Reihe", "/gameplay/guitar_standard_inline/", "Wilshire_RH", "Wilshire_LH", nullptr},
    {"3+3", "/gameplay/guitar_standard/", "LP_RH", "LP_LH", "peg_bakelite"},
};

static_assert(std::size(kLayouts) == kLayoutCount, "kLayoutCount");

namespace {
// The layout row whose folder directly holds the parsed name `n`, or nullptr.
const HeadLayout* LayoutOfParsed(const NifName& n) {
    for (const HeadLayout& l : kLayouts) {
        const size_t flen = std::strlen(l.folder);
        const size_t at = n.low.find(l.folder);
        if (at == std::string::npos || n.slash != at + flen - 1) {
            continue;  // directly in that folder
        }

        return &l;
    }

    return nullptr;
}
}  // namespace

const HeadLayout* RsxrAsset_LayoutOf(const char* name, bool* leftHanded) {
    NifName n;

    if (!ParseNifName(name, n)) {
        return nullptr;
    }

    const HeadLayout* l = LayoutOfParsed(n);

    if (l && leftHanded) {
        *leftHanded = n.lh;
    }

    return l;
}

bool RsxrAsset_IsLayoutPeg(const char* name) {
    NifName n;

    if (!ParseNifName(name, n)) {
        return false;
    }

    const HeadLayout* l = LayoutOfParsed(n);

    return l && l->peg && n.base == l->peg;
}

std::wstring RsxrAsset_ResolveFile(const std::wstring& value, const std::wstring& dir) {
    const std::wstring v = Trimmed(value);

    if (v.empty() || _wcsicmp(v.c_str(), L"none") == 0 || _wcsicmp(v.c_str(), L"off") == 0 || v == L"0") {
        return {};
    }
    if (IsAbsoluteWin(v) || dir.empty()) {
        return v;
    }

    return WithSeparator(dir) + v;
}

std::wstring RsxrAsset_ResolveDir(const std::wstring& value, const std::wstring& dllDir) {
    std::wstring v = Trimmed(value);

    if (v.empty()) {
        v = kDefaultDir;
    }
    if (IsAbsoluteWin(v) || dllDir.empty()) {
        return v;
    }

    return WithSeparator(dllDir) + v;
}

std::string RsxrAsset_FolderOf(const char* name) {
    if (!name) {
        return {};
    }

    std::string s(name);
    const size_t k = s.find_last_of("/\\");

    return k == std::string::npos ? std::string() : s.substr(0, k + 1);
}

std::wstring RsxrAsset_FolderOfPath(const std::wstring& path) {
    const size_t k = path.find_last_of(L"\\/");

    return k == std::wstring::npos ? std::wstring() : path.substr(0, k + 1);
}
