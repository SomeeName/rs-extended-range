#include "features/headstock/assetload_config.h"
#include "features/colours/colours.h"
#include "features/headstock/assetload.h"
#include "features/headstock/assetload_tex.h"
#include "features/headstock/headstock.h"
#include "features/headstock/hsbuild_io.h"
#include "features/headstock/state.h"
#include "platform/config.h"
#include "platform/log.h"
#include "platform/settings.h"
#include <windows.h>
#include <cwchar>
#include <filesystem>

extern "C" {
__declspec(dllexport) uintptr_t g_rsxr_asset_on = 0;
}

rsxrasset::ConfigState rsxrasset::g_config{};

using namespace rsxrasset;
using rsxrhead::g_head;
using rsxrhead::HandState;
using rsxrhead::kLeft;
using rsxrhead::kRight;

namespace {
constexpr ULONGLONG kRsmodsRecheckMs = 1000;  // RsxrAsset_RsmodsNow: RSMods.ini's write time, at most once a second

// [assets] headstock7_wood: a number in the settings row's range (0.05 .. 1), else the default.
float WoodFactor(const wchar_t* text) {
    float v = kDefaultWood;

    return RsxrSet_ParseTableFloat(kRsxrHeadstockSettings, "assets.headstock7_wood", text, &v) ? v : kDefaultWood;
}

// Explicit defaults in shipped/older INIs are still generated files. Other paths remain custom, even aliases.
bool IsGeneratedModel(const std::wstring& path, const wchar_t* defaultFile) {
    const auto generated = std::filesystem::path(RsxrAsset_ResolveFile(defaultFile, g_config.dir)).lexically_normal();
    const auto chosen = std::filesystem::path(path).lexically_normal();

    return !path.empty() && _wcsicmp(chosen.c_str(), generated.c_str()) == 0;
}

// The wood factor and the in-line right-hand frame settings, logged at startup.
void LogMainSettings(bool exists, bool fileKey, bool woodSet) {
    RsxrLog("config: [assets] headstock7_wood=%.2f%s (brightness of the extended range model's wood colour texture)",
            double(g_head.wood), woodSet ? "" : " (default)");
    RsxrLog("config: [assets] %ls=%ls%s dir=%ls suffix=%ls -> %s", ModelFilesFor(true).key,
            g_config.hands[kRight].fileMain.empty() ? L"(none)" : g_config.hands[kRight].fileMain.c_str(),
            g_config.hands[kRight].fileMain.empty() ? ""
            : exists                                ? (fileKey ? "" : " (default)")
                                                    : " (MISSING: the edited-file rule only)",
            g_config.dir.c_str(), g_config.suffix.c_str(),
            "extended range guitars get the extended range headstock model (AL1 + N5): the model file above for "
            "the in-line right-hand frame, else <dir>\\<base><suffix>.nif");
}

// Which models are self-built. headstock7_file[_lh]=none/off/0: the owner opted out, so checkDefault[Lh] is false.
// Left-handed in-line frame (epi_whilshire_cherry_lh.nif): same rules, own key, own self-built file. A default model
// built from an older package (an update shipped a new one) is rebuilt like a missing one; checkDefault/checkDefaultLh
// identify defaults to check. A custom headstock7_file is never replaced.
void PlanSelfBuild(bool sb, const std::wstring& dllDir, bool checkDefault, bool checkDefaultLh, bool exists,
                   bool existsLh) {
    const auto stale = [&](RsxrHsKit kit) {
        return sb && RsxrAsset_PackageChanged(dllDir.c_str(), g_config.dir.c_str(), kit, g_config.sbProtected);
    };
    const bool sharedStale = stale(RsxrHsKit::Guitar);
    const bool bassStale = stale(RsxrHsKit::Bass);

    HandState& right = g_head.hands[kRight];
    HandState& left = g_head.hands[kLeft];

    right.sbWanted = sb && checkDefault && (!exists || sharedStale);
    left.sbWanted = sb && checkDefaultLh && (!existsLh || sharedStale || stale(RsxrHsKit::GuitarLh));
    g_head.sbBass = sb;  // the bass models: built when the first bass frame finds none (assetload_load.cpp)
    right.sbBassStale = sharedStale || bassStale;
    left.sbBassStale = sharedStale || bassStale || stale(RsxrHsKit::BassLh);

    if (right.sbWanted || left.sbWanted || g_head.sbBass) {
        g_config.sbDllDir = dllDir;
    }
}

// Whether the model is self-built, logged at startup.
void LogSelfBuild(bool exists, bool sb) {
    if (g_head.hands[kRight].sbWanted) {
        RsxrLog("config: [assets] selfbuild=1 and no usable or an outdated model file -> the extended range model is "
                "built from the game's own assets at the first guitar load, into %ls",
                g_config.dir.c_str());
    } else if (sb) {
        RsxrLog("config: [assets] selfbuild=1 -> not needed (%s)",
                exists ? "the model file exists" : "the model file is set to none");
    }
}

// The left-handed in-line frame's model file, logged at startup.
void LogLhSettings(bool existsLh, bool fileKeyLh, const wchar_t* keyLh) {
    RsxrLog("config: [assets] %ls=%ls%s -> %s", keyLh,
            g_config.hands[kLeft].fileMain.empty() ? L"(none)" : g_config.hands[kLeft].fileMain.c_str(),
            g_config.hands[kLeft].fileMain.empty() ? ""
            : existsLh                             ? (fileKeyLh ? "" : " (default)")
                                                   : " (missing)",
            existsLh                       ? "left-handed in-line frame gets this model"
            : g_head.hands[kLeft].sbWanted ? "selfbuild at the first left-handed guitar load"
                                           : "left-handed frame stays stock");
}

// The removed switches: a player who turned the mod's headstock off learns why it is back.
void LogRemovedSwitches(const wchar_t* iniPath) {
    for (const wchar_t* key : {L"headstocks", L"headstock7", L"follow_rsmods_headstock"}) {
        wchar_t value[8] = {};

        if (GetPrivateProfileStringW(L"assets", key, L"", value, 8, iniPath) && value[0]) {
            RsxrLog("config: [assets] %ls is no longer used: extended instruments always show the mod's headstock, "
                    "and RSMods' Remove Headstock hides it as it hides the stock one",
                    key);
        }
    }
}
}  // namespace

bool rsxrasset::ResolveModel(int hand) {
    HandFiles& files = g_config.hands[hand];
    const uint32_t pegs =
        files.fileMain.empty() ? 0u : PickModelPegs(FilePresent(files.fileMain), FilePresent(files.fileFewer));

    if (pegs == 7) {
        RsxrLog("assetload: %sno 8-peg model (%ls) - the 7-peg model instead", hand == kLeft ? "left-handed: " : "",
                files.fileMain.c_str());
        files.fileMain = files.fileFewer;
    } else if (!pegs) {
        files.fileMain.clear();
    }

    if (pegs) {
        _InterlockedExchange(&g_head.hands[hand].modelPegs, long(pegs));
    }

    return pegs != 0;
}

RsmodsHead RsxrAsset_RsmodsHeadstock(const wchar_t* rsmodsIni) {
    if (!rsmodsIni || !*rsmodsIni) {
        return RsmodsHead::kShown;
    }

    wchar_t on[8] = {}, when[16] = {};

    GetPrivateProfileStringW(L"Toggle Switches", L"Headstock", L"", on, 8, rsmodsIni);
    // RSMods' default is song; manual and anything else keep the headstock (RemoveHeadstockMod::SyncState).
    GetPrivateProfileStringW(L"Toggle Switches", L"RemoveHeadstockWhen", L"song", when, 16, rsmodsIni);

    if (_wcsicmp(on, L"on") != 0) {
        return RsmodsHead::kShown;
    }

    return _wcsicmp(when, L"startup") == 0 ? RsmodsHead::kAlways
           : _wcsicmp(when, L"song") == 0  ? RsmodsHead::kInSong
                                           : RsmodsHead::kShown;
}

RsmodsHead RsxrAsset_RsmodsNow() {
    static RsmodsHead mode = RsmodsHead::kShown;
    static FILETIME written{};
    static ULONGLONG checked = 0;
    const ULONGLONG now = GetTickCount64();

    if (g_config.rsmodsIni.empty() || (checked && now - checked < kRsmodsRecheckMs)) {
        return mode;
    }

    checked = now;

    WIN32_FILE_ATTRIBUTE_DATA a{};

    if (!GetFileAttributesExW(g_config.rsmodsIni.c_str(), GetFileExInfoStandard, &a)) {
        mode = RsmodsHead::kShown;
        written = {};
        return mode;
    }

    if (CompareFileTime(&a.ftLastWriteTime, &written) != 0) {
        written = a.ftLastWriteTime;
        mode = RsxrAsset_RsmodsHeadstock(g_config.rsmodsIni.c_str());
        RsxrLog("config: RSMods' Remove Headstock: %s", mode == RsmodsHead::kAlways ? "always, the mod's headstock too"
                                                        : mode == RsmodsHead::kInSong
                                                            ? "in the song, the mod's headstock too"
                                                            : "off");
    }

    return mode;
}

void RsxrAsset_Configure(const wchar_t* iniPath) {
    g_config.sbProtected.clear();
    // The built-in defaults are relative to the DLL's folder, which is the folder of rsxr.ini
    // (startup.cpp IniPath). That is the game folder, where RSMods keeps its proxy and RSMods.ini too.
    const std::wstring dllDir = RsxrAsset_FolderOfPath(iniPath ? iniPath : L"");

    g_config.rsmodsIni = rsxrrsmods::IniIn(dllDir);  // RSMods' Remove Headstock is followed
    if (iniPath) {
        LogRemovedSwitches(iniPath);
    }
    const wchar_t* truncated = nullptr;
    auto readSetting = [&](const wchar_t* key, const wchar_t* fallback, wchar_t* out, DWORD capacity) {
        if (GetPrivateProfileStringW(L"assets", key, fallback, out, capacity, iniPath) >= capacity - 1) {
            truncated = key;  // exact-fit is indistinguishable from truncation: fail closed
        }
    };
    wchar_t buf[MAX_PATH] = {};

    readSetting(L"dir", kDefaultDir, buf, MAX_PATH);
    g_config.dir = RsxrAsset_ResolveDir(buf, dllDir);

    wchar_t suf[64] = {};

    readSetting(L"suffix", kDefaultSuffix, suf, 64);
    g_config.suffix = suf;

    for (wchar_t ch : g_config.suffix) {
        if (ch == L'\\' || ch == L'/' || ch == L':' || ch == L'.') {
            g_config.suffix = kDefaultSuffix;
        }
    }

    // headstock7_file / headstock7_file_lh: the resolved path (the default file when the key is absent).
    auto readModelFile = [&](const wchar_t* key, const wchar_t* defaultFile, bool& keySet) {
        wchar_t value[MAX_PATH] = {};

        readSetting(key, L"?", value, MAX_PATH);
        keySet = !(value[0] == L'?' && value[1] == 0);
        const auto path = RsxrAsset_ResolveFile(keySet ? std::wstring(value) : std::wstring(defaultFile), g_config.dir);

        keySet = keySet && !IsGeneratedModel(path, defaultFile);
        if (keySet && !path.empty()) {
            g_config.sbProtected.push_back(path);
        }

        return path;
    };
    bool fileKey = false, fileKeyLh = false;

    // Eight strings are always on: the 8-peg model under its own keys, the 7-peg one next to it.
    const ModelFiles model = ModelFilesFor(true);

    g_config.hands[kRight].fileMain = readModelFile(model.key, model.file, fileKey);
    g_config.hands[kLeft].fileMain = readModelFile(model.keyLh, model.fileLh, fileKeyLh);
    g_head.hands[kRight].modelPegs = g_head.hands[kLeft].modelPegs = long(model.pegs);

    const ModelFiles seven = ModelFilesFor(false);  // the 7-peg model as the frame's second model
    bool unused = false;

    g_config.hands[kRight].fileFewer = readModelFile(seven.key, seven.file, unused);
    g_config.hands[kLeft].fileFewer = readModelFile(seven.keyLh, seven.fileLh, unused);

    wchar_t wood[32] = {};

    readSetting(L"headstock7_wood", L"", wood, 32);

    if (truncated) {
        g_rsxr_asset_on = 0;
        g_head.hands[kRight].sbWanted = g_head.hands[kLeft].sbWanted = false;
        g_config.hands[kRight].fileMain.clear();
        g_config.hands[kLeft].fileMain.clear();
        g_config.hands[kRight].fileFewer.clear();
        g_config.hands[kLeft].fileFewer.clear();
        RsxrLog("config: [assets] %ls truncated: headstocks disabled; shorten the value", truncated);
        return;
    }

    g_head.wood = WoodFactor(wood);

    g_rsxr_asset_on = 1;
    const bool exists = FilePresent(g_config.hands[kRight].fileMain);
    const bool existsLh = FilePresent(g_config.hands[kLeft].fileMain);

    LogMainSettings(exists, fileKey, wood[0] != 0);
    // Issue #28: no usable model file -> build one at the first guitar frame load (the game's VFS is up then).
    const bool sb = RsxrConfig_ReadInt(L"assets", L"selfbuild", 1, iniPath) != 0;

    PlanSelfBuild(sb, dllDir, !fileKey, !fileKeyLh, exists, existsLh);

    LogSelfBuild(exists, sb);

    ResolveModel(kRight);

    LogLhSettings(existsLh, fileKeyLh, model.keyLh);

    ResolveModel(kLeft);
}
