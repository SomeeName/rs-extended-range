#include "platform/rsmods_id.h"
#include <windows.h>
#include <cstring>
#include <cwchar>
#include <psapi.h>

namespace {
constexpr wchar_t kRsmodsMarker[] = L"RSMods";  // with its terminating zero, so a whole value
constexpr wchar_t kRsmodsFile[] = L"xinput1_3.dll";
constexpr DWORD kPathCapacity = 1024;

const unsigned char* VersionBlock(const void* module, size_t* size) {
    const HMODULE m = static_cast<HMODULE>(const_cast<void*>(module));
    const HRSRC resource = m ? FindResourceW(m, MAKEINTRESOURCEW(VS_VERSION_INFO), RT_VERSION) : nullptr;
    const HGLOBAL data = resource ? LoadResource(m, resource) : nullptr;

    *size = resource ? SizeofResource(m, resource) : 0;

    return data ? static_cast<const unsigned char*>(LockResource(data)) : nullptr;
}
}  // namespace

bool Rsxr_VersionNamesRsmods(const unsigned char* block, size_t size) {
    if (!block) {
        return false;
    }

    for (size_t i = 0; i + sizeof kRsmodsMarker <= size; i += sizeof(wchar_t)) {
        // The value starts after the zero that ends its key.
        const bool starts = i == 0 || (!block[i - 2] && !block[i - 1]);

        if (starts && !std::memcmp(block + i, kRsmodsMarker, sizeof kRsmodsMarker)) {
            return true;
        }
    }

    return false;
}

bool Rsxr_IsRsmodsFile(const wchar_t* fileName, const unsigned char* version, size_t versionSize) {
    return fileName && !_wcsicmp(fileName, kRsmodsFile) && Rsxr_VersionNamesRsmods(version, versionSize);
}

bool Rsxr_ModuleVersionNamesRsmods(const void* module) {
    size_t size = 0;
    const unsigned char* block = VersionBlock(module, &size);

    return Rsxr_VersionNamesRsmods(block, size);
}

bool Rsxr_ImageIsRsmods(const void* base) {
    wchar_t path[kPathCapacity] = {};
    const DWORD len = K32GetMappedFileNameW(GetCurrentProcess(), const_cast<void*>(base), path, kPathCapacity);

    if (!len || len >= kPathCapacity) {
        return false;
    }

    const wchar_t* slash = std::wcsrchr(path, L'\\');
    size_t size = 0;
    const unsigned char* block = VersionBlock(base, &size);

    return Rsxr_IsRsmodsFile(slash ? slash + 1 : path, block, size);
}

bool Rsxr_HandledByRsmods(const RsxrSiteOwner* owners, size_t count) {
    bool rsmods = false;

    for (size_t i = 0; i < count; ++i) {
        if (owners[i] == RsxrSiteOwner::Ours || owners[i] == RsxrSiteOwner::Other) {
            return false;
        }

        rsmods = rsmods || owners[i] == RsxrSiteOwner::Rsmods;
    }

    return rsmods;
}
