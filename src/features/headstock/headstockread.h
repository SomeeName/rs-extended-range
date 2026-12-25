#pragma once
#include <cstdint>
#include <vector>

// The largest model or texture file the headstock code reads into memory (64 MiB).
constexpr uint32_t kRsxrHeadstockMaxFile = 64u << 20;

// Reads the fixed headstock inputs into memory after the game's VFS is ready. Returns false with empty outputs on an
// unknown build, an unready VFS, a read fault or an oversized entry.
bool RsxrHeadstockRead_HeadstockTemplates(std::vector<uint8_t>& guitar, std::vector<uint8_t>& peg);
bool RsxrHeadstockRead_HeadstockTemplatesLh(std::vector<uint8_t>& guitar, std::vector<uint8_t>& peg);
// The in-line bass frame (bass_thunder[_lh].nif) and its peg (peg_2clove.nif) from the same archive.
bool RsxrHeadstockRead_BassTemplates(std::vector<uint8_t>& guitar, std::vector<uint8_t>& peg);
bool RsxrHeadstockRead_BassTemplatesLh(std::vector<uint8_t>& guitar, std::vector<uint8_t>& peg);
bool RsxrHeadstockRead_InlinePeg(std::vector<uint8_t>& peg, std::vector<uint8_t>& hardware);
