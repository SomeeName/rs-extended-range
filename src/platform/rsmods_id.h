#pragma once
#include <cstddef>
#include <cstdint>

// Recognizes RSMods, which loads as the game's XInput proxy, and decides when one of its patches already does the job
// of an RSXR feature.

// Whether a version resource names RSMods. Its Version.rc sets InternalName and ProductName to "RSMods".
bool Rsxr_VersionNamesRsmods(const unsigned char* block, size_t size);
// Whether an image is RSMods. Both the proxy name xinput1_3.dll and the version resource must match.
bool Rsxr_IsRsmodsFile(const wchar_t* fileName, const unsigned char* version, size_t versionSize);

// The version resource check of a module loaded by name.
bool Rsxr_ModuleVersionNamesRsmods(const void* module);
// Rsxr_IsRsmodsFile for the image at `base`. Takes no loader lock.
bool Rsxr_ImageIsRsmods(const void* base);

// Who holds the code at one of a feature's sites after the startup patching.
enum class RsxrSiteOwner : uint8_t {
    Ours,    // RSXR wrote it
    Stock,   // not written by anyone we can tell, or not found
    Rsmods,  // it starts with a jump into RSMods
    Other,   // it starts with a jump into another module
};

// True when RSXR wrote none of a feature's sites, one jumps into RSMods and none into another module.
bool Rsxr_HandledByRsmods(const RsxrSiteOwner* owners, size_t count);
