#pragma once
#include <cstdint>
#include <string>
#include <vector>

// Textures of the model, registered on the loader thread through the game's own dds handler.
namespace rsxrasset {
// A non-empty regular file.
bool FilePresent(const std::wstring& path);
// The whole file, 1 byte to under 64 MiB. False when unreadable.
bool ReadFileBytes(const std::wstring& path, std::vector<uint8_t>& out);
// X_DDSH 0x4A81D0 over an in-memory IFile, guarded. The resource registered under `key`, nullptr on a fault.
void* CallDdsHandler(const char* key, const uint8_t* bytes, uint32_t size);
bool INameIn(const std::string& n, const std::vector<std::string>& list);
// The texture names the stock nif names. buf may be null.
std::vector<std::string> StockDdsNames(const void* stockBuf, uint32_t stockSize);
// Registers every texture of `model` the stock nif doesn't name that lies next to `path`. Returns how many the game
// accepted. `done` holds names already registered for this frame, so a second model shares env and normal maps.
int RegisterTextures(const char* name, const std::wstring& path, const std::vector<uint8_t>& model,
                     const void* stockBuf, uint32_t stockSize, std::vector<std::string>* done = nullptr);
}  // namespace rsxrasset
