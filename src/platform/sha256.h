#pragma once
#include <cstddef>
#include <cstdint>

// SHA-256 through Windows CNG, to check a file or buffer against a known hash.

constexpr size_t kRsxrSha256Size = 32;
constexpr size_t kRsxrSha256HexSize = 2 * kRsxrSha256Size + 1;

struct RsxrSha256 {
    uint8_t bytes[kRsxrSha256Size];
};

bool Rsxr_Sha256(const uint8_t* p, size_t n, RsxrSha256& out);
// The hash of the whole file at `path`. False when it cannot be read or CNG fails.
bool Rsxr_Sha256File(const wchar_t* path, RsxrSha256& out);
bool Rsxr_Sha256Equal(const RsxrSha256& a, const RsxrSha256& b);
// Upper-case hex, as Get-FileHash prints it.
void Rsxr_Sha256Hex(const RsxrSha256& h, char (&hex)[kRsxrSha256HexSize]);
