#include "features/extras/extras.h"
#include "features/headstock/assetload.h"
#include "features/headstock/assetload_config.h"
#include "features/headstock/assetload_scene.h"
#include "features/headstock/assetload_tex.h"
#include "features/headstock/headstockread.h"
#include "features/headstock/hsbuild_io.h"
#include "features/headstock/state.h"
#include "platform/log.h"
#include "platform/safecopy.h"
#include "platform/seh.h"
#include <windows.h>
#include <string>
#include <vector>

// Rsxr_NifHandler runs on the resource manager's loader threads, on a master scene graph nothing else has seen yet.
// RsxrAsset_HeadFrame runs on the game thread. With g_rsxr_asset_on = 0 AL1 replays the stock entry.

using namespace rsxrasset;
using rsxrhead::g_head;
using rsxrhead::HandState;
using rsxrhead::kLeft;
using rsxrhead::kRight;

namespace {
constexpr unsigned kBuildWaitMs = 30000;
constexpr long kBuildRunning = 1;  // RsxrAsset_RunOnce's state

bool AttachChild(uint8_t* parent, uint8_t* child) {  // NiNode vtbl+0xA0, thiscall(child, bFirstAvail)
    __try {
        void* const* vt = *reinterpret_cast<void* const* const*>(parent);
        using Fn = void(__fastcall*)(uint8_t*, void*, uint8_t*, uint32_t);

        reinterpret_cast<Fn>(vt[kNodeAttach / 4])(parent, nullptr, child, 0);
        return true;
    } __except (Rsxr_FaultFilter(GetExceptionCode())) {
        return false;
    }
}

void* CallStock(const char* name, const void* buf, uint32_t size, void* ctx) {
    __try {
        return Rsxr_NifHandlerStock(name, buf, size, ctx);
    } __except (Rsxr_FaultFilter(GetExceptionCode())) {
        return nullptr;
    }
}

// Loads the edited file with the stock handler and hangs its top object, renamed and culled, under the stock top
// object. The edited resource is never released, since the master lives as long as the game.
void Merge(const char* name, void* res, const std::wstring& path, const std::vector<uint8_t>& bytes,
           const char* altName = kAltName) {
    uint8_t* top = TopObject(res);

    if (!top || !rsxrscene::IsKindOf(top, "NiNode")) {
        if (RsxrLog_Upto(&g_head.logFail, 8)) {
            RsxrLog("assetload: %s: stock top object %p is not an NiNode - not merged", name, top);
        }
        return;
    }

    void* res2 = CallStock(name, bytes.data(), uint32_t(bytes.size()), nullptr);
    uint8_t* alt = res2 ? TopObject(res2) : nullptr;

    if (!alt || !rsxrscene::IsKindOf(alt, "NiNode") || Rsxr_SafeRead<uint8_t*>(alt, kParent)) {
        if (RsxrLog_Upto(&g_head.logFail, 8)) {
            RsxrLog("assetload: %s: %ls did not load as a scene (resource %p, top %p) - stock model only", name,
                    path.c_str(), res2, alt);
        }
        return;
    }

    char oldName[48] = {};

    rsxrscene::NameOfNode(alt, oldName, sizeof oldName);
    Rename(alt, altName);
    SetCulled(alt, true);  // every clone starts with the stock model shown
    const unsigned before = Rsxr_SafeRead<uint16_t>(top, kChildSlots);

    if (!AttachChild(top, alt)) {
        if (RsxrLog_Upto(&g_head.logFail, 8)) {
            RsxrLog("assetload: %s: AttachChild faulted - stock model only", name);
        }
        return;
    }

    RsxrAlloc_Inc(kAkAssetMerges);
    char topName[48] = {}, newName[48] = {};

    rsxrscene::NameOfNode(top, topName, sizeof topName);
    rsxrscene::NameOfNode(alt, newName, sizeof newName);

    if (RsxrLog_Upto(&g_head.logMerged, 16)) {
        RsxrLog("assetload: %s: merged %ls (%u bytes): its top \"%s\" %p -> \"%s\", culled, attached under the stock "
                "top \"%s\" %p (child slots %u -> %u, parent now %p)",
                name, path.c_str(), unsigned(bytes.size()), oldName, alt, newName, topName, top, before,
                unsigned(Rsxr_SafeRead<uint16_t>(top, kChildSlots)), Rsxr_SafeRead<void*>(alt, kParent));
    }
}
}  // namespace

std::wstring RsxrAsset_PublishedPath(const std::wstring& path, volatile long* state) {
    // A wait that expires doesn't finish the builder. Read its result only after it published completion, else fall
    // back to the edited file or stock.
    if (_InterlockedCompareExchange(state, 2, 2) != 2) {
        return {};
    }

    return path;
}

bool RsxrAsset_RunOnce(volatile long* state, bool (*build)(void*), void* context, unsigned waitMs) {
    if (_InterlockedCompareExchange(state, 1, 0) == 0) {
        bool ok = false;

        try {
            ok = build(context);
        } catch (...) {
            ok = false;
        }

        _InterlockedExchange(state, ok ? 2 : 3);
        return ok;
    }

    for (unsigned waited = 0; *state < 2 && waited < waitMs; waited += 50) {
        Sleep(50);
    }

    return _InterlockedCompareExchange(state, 2, 2) == 2;
}

namespace {
bool BuildSharedRh(void*) {
    return RsxrAsset_SelfBuild(g_config.sbDllDir.c_str(), g_config.dir.c_str(), RsxrHsKit::Guitar,
                               g_config.sbProtected);
}

bool BuildBass(void* hand) {
    const bool lh = hand == &g_head.hands[kLeft];

    return RsxrAsset_SelfBuild(g_config.sbDllDir.c_str(), g_config.dir.c_str(),
                               lh ? RsxrHsKit::BassLh : RsxrHsKit::Bass, g_config.sbProtected);
}

// First bass-frame nif load without current bass models, on a loader thread. Builds the guitar kit, the bass kit and,
// for a left-handed frame, the mirrored models. Once each, and a failed kit ends it. False while another thread still
// builds, when the files can change at any moment.
bool BassSelfBuild(bool lh) {
    volatile long* const shared = &g_head.sbShared;
    volatile long* const right = &g_head.hands[kRight].sbBass;
    volatile long* const left = &g_head.hands[kLeft].sbBass;
    const bool ok = RsxrAsset_RunOnce(shared, BuildSharedRh, nullptr, kBuildWaitMs) &&
                    RsxrAsset_RunOnce(right, BuildBass, &g_head.hands[kRight], kBuildWaitMs) &&
                    (!lh || RsxrAsset_RunOnce(left, BuildBass, &g_head.hands[kLeft], kBuildWaitMs));

    return ok || (*shared != kBuildRunning && *right != kBuildRunning && (!lh || *left != kBuildRunning));
}

// First guitar-frame nif load. Builds the model if it isn't there yet. Other loader threads wait so every thread sees
// the final fileMain. Without any model file the stock model stays.
bool BuildGuitar(void* hand) {
    const bool lh = hand == &g_head.hands[kLeft];
    std::wstring& published = g_config.hands[lh ? kLeft : kRight].fileMain;

    published.clear();
    const ModelFiles model = ModelFilesFor(true);
    const std::wstring file = RsxrAsset_ResolveFile(lh ? model.fileLh : model.file, g_config.dir);
    // The left-handed model references the shared rsxrhs_*.dds, so the right-handed build writes them first. Both jobs
    // go through one owner of that build instead of writing the same files concurrently.
    bool ok = RsxrAsset_RunOnce(&g_head.sbShared, BuildSharedRh, nullptr, kBuildWaitMs);

    if (ok && lh) {
        ok = RsxrAsset_SelfBuild(g_config.sbDllDir.c_str(), g_config.dir.c_str(), RsxrHsKit::GuitarLh,
                                 g_config.sbProtected);
    }

    // Without the 8-peg model the 7-peg one is used when it exists. A failed build keeps an earlier model file.
    published = file;

    if (ResolveModel(lh ? kLeft : kRight)) {
        RsxrLog("assetload: %s%s%u-peg model in use: %ls", ok ? "self-built " : "selfbuild failed, existing ",
                lh ? "left-handed " : "", unsigned(g_head.hands[lh ? kLeft : kRight].modelPegs), published.c_str());
        return true;
    }

    RsxrLog("assetload: %sselfbuild gave no model - the stock 6-peg headstock stays (see the hsbuild line above)",
            lh ? "left-handed " : "");

    return false;
}

void SelfBuildOnce(bool lh) {
    HandState& hand = g_head.hands[lh ? kLeft : kRight];

    RsxrAsset_RunOnce(&hand.sbState, BuildGuitar, &hand, kBuildWaitMs);
}

// Whether the stock model just loaded is a guitar headstock frame, with Locator_Peg_1 and string_size_6 and without
// string_size_7.
bool IsGuitarFrame(void* res) {
    uint8_t* top = TopObject(res);
    if (!top || !rsxrscene::IsKindOf(top, "NiNode")) {
        return false;
    }

    return FindByName(top, "Locator_Peg_1") && FindByName(top, "string_size_6") && !FindByName(top, "string_size_7");
}

// Whether it is a stock bass headstock frame, with Locator_Peg_1 and string_size_7..10.
bool IsBassFrame(void* res) {
    uint8_t* top = TopObject(res);

    return top && rsxrscene::IsKindOf(top, "NiNode") && FindByName(top, "Locator_Peg_1") &&
           FindByName(top, "string_size_7");
}
}  // namespace

std::wstring rsxrasset::BassModels(const char* name, void* res, std::wstring& fewer) {
    bool lh = false;
    const std::wstring six = RsxrAsset_BassPath(name, g_config.dir, 6),
                       five = RsxrAsset_BassPath(name, g_config.dir, 5, &lh);

    // No bass model yet, or an outdated one after an update. The self-build writes the shipped ones, once. A failed
    // build keeps the earlier model files.
    const bool stale = g_head.hands[lh ? kLeft : kRight].sbBassStale;

    if (g_head.sbBass && !five.empty() && ((!FilePresent(five) || !FilePresent(six)) || stale) && IsBassFrame(res)) {
        if (!BassSelfBuild(lh)) {
            return {};
        }
    }

    fewer = FilePresent(six) && FilePresent(five) ? five : std::wstring();

    return FilePresent(six) ? six : FilePresent(five) ? five : std::wstring();
}

namespace {
// Merges our own model with its textures, or an edited one, into the frame. A bass frame also gets the 5-string model
// and a frame with the 8-peg model the 7-peg one, as rsxr_alt5.
void MergeModels(const char* name, void* res, const void* buf, uint32_t size, bool own, const std::wstring& path,
                 std::vector<uint8_t>& bytes, const std::wstring& second) {
    std::vector<std::string> registered;

    if (own) {
        const int n = RegisterTextures(name, path, bytes, buf, size, &registered);

        RsxrLog("assetload: %s: %d texture(s) of the own model registered in %s", name, n,
                RsxrAsset_FolderOf(name).c_str());
    }

    Merge(name, res, path, bytes);

    if (own && !second.empty() && ReadFileBytes(second, bytes)) {
        RegisterTextures(name, second, bytes, buf, size, &registered);
        Merge(name, res, second, bytes, kAltNameFewer);
    }
}

// With eight strings, the 7-peg model file next to the 8-peg one, else "".
std::wstring FewerFile(bool lh) {
    const HandFiles& files = g_config.hands[lh ? kLeft : kRight];
    const std::wstring& f = files.fileFewer;
    const bool primary = f == files.fileMain;  // the 7-peg fallback is the frame's model already

    return !primary && FilePresent(f) ? f : std::wstring();
}

// 3+3 peg. Merges the in-line peg and its wilshire_hardware.dds from the in-line package, which the 3+3 option doesn't
// load, as a culled rsxr_alt. Any failure keeps the stock peg and logs one line.
void MergeInlinePeg(const char* name, void* res, const void* stockBuf, uint32_t stockSize) {
    std::vector<uint8_t> peg, hw;

    if (!RsxrHeadstockRead_InlinePeg(peg, hw)) {
        RsxrLog("assetload: %s: the in-line peg (epi_whilshire_peg.nif + wilshire_hardware.dds) could not be read from "
                "dependency_guitarstandardinlinedrh.psarc - extended range guitars keep this option's pegs",
                name);
        return;
    }

    const std::vector<std::string> stock = StockDdsNames(stockBuf, stockSize);
    const std::string key = RsxrAsset_FolderOf(name) + "wilshire_hardware.dds";
    void* tex =
        INameIn("wilshire_hardware.dds", stock) ? nullptr : CallDdsHandler(key.c_str(), hw.data(), uint32_t(hw.size()));

    RsxrLog("assetload: %s: in-line peg read (%u bytes), wilshire_hardware.dds (%u bytes) registered as \"%s\": "
            "resource %p",
            name, unsigned(peg.size()), unsigned(hw.size()), key.c_str(), tex);
    Merge(name, res, L"<game> guitar_standard_inline/epi_whilshire_peg.nif", peg);
}
}  // namespace

extern "C" void* __cdecl Rsxr_NifHandler(const char* name, const void* buf, uint32_t size, void* ctx) {
    void* res = Rsxr_NifHandlerStock(name, buf, size, ctx);  // exactly the stock call, faults included
    if (!res || !g_rsxr_asset_on) {
        return res;
    }

    try {
        if (RsxrAsset_IsLayoutPeg(name)) {
            MergeInlinePeg(name, res, buf, size);
            return res;
        }

        // The name is parsed once and the frame tree walked at most once, on first use.
        bool isLh = false;
        const HeadLayout* lay = RsxrAsset_LayoutOf(name, &isLh);
        const bool rh = lay && !isLh, lh = lay && isLh;
        int guitarFrame = -1;
        const auto isGuitarFrame = [&] {
            if (guitarFrame < 0) {
                guitarFrame = IsGuitarFrame(res) ? 1 : 0;
            }

            return guitarFrame == 1;
        };

        HandState& hand = g_head.hands[lh ? kLeft : kRight];

        if ((rh || lh) && hand.sbWanted && hand.sbState < 2 && isGuitarFrame()) {
            SelfBuildOnce(lh);
        }
        const std::wstring& mainFile = g_config.hands[lh ? kLeft : kRight].fileMain;
        const std::wstring ownMain = hand.sbWanted ? RsxrAsset_PublishedPath(mainFile, &hand.sbState) : mainFile;
        std::wstring path;
        bool own = false;

        std::wstring bass5;
        const std::wstring bass = BassModels(name, res, bass5);

        if ((rh || lh) && !ownMain.empty() && isGuitarFrame()) {
            path = ownMain;
            own = true;
        } else if (!bass.empty() && IsBassFrame(res)) {
            path = bass;
            own = true;
        } else {
            path = RsxrAsset_EditedPath(name, g_config.dir, g_config.suffix);
            if (path.empty()) {
                return res;
            }

            if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) {
                if (RsxrLog_Upto(&g_head.logMissing, 12)) {
                    RsxrLog("assetload: %s: no edited model (%ls) - stock", name, path.c_str());
                }
                return res;
            }
        }

        if (RsxrLog_Upto(&g_head.logSeen, 16)) {
            RsxrLog("assetload: %s (%u bytes) loaded by the nif handler; %s %ls", name, unsigned(size),
                    !own           ? "edited model"
                    : bass.empty() ? "extended range guitar model"
                                   : "extended-bass model",
                    path.c_str());
        }

        if (own) {
            if (lay && RsxrLog_Upto(&g_head.logLayout, 4)) {
                RsxrLog("assetload: headstock layout \"%s\" (%s frame, stock part %s)", lay->option,
                        isLh ? "left-handed" : "right-handed", isLh ? lay->stockLh : lay->stockRh);
            }
        }

        std::vector<uint8_t> bytes;

        if (!ReadFileBytes(path, bytes)) {
            if (RsxrLog_Upto(&g_head.logFail, 8)) {
                RsxrLog("assetload: %s: could not read %ls - stock model only", name, path.c_str());
            }
            return res;
        }

        MergeModels(name, res, buf, size, own, path, bytes,
                    path == bass      ? bass5
                    : path == ownMain ? FewerFile(lh)
                                      : L"");
    } catch (...) {
        // For example std::length_error from RsxrAsset_DdsNames on a broken model. The limiter keeps it off the log.
        if (RsxrLog_Upto(&g_head.logFail, 8)) {
            RsxrLog("assetload: %s: exception while merging the model - the merge stopped there", name);
        }
    }

    return res;
}
