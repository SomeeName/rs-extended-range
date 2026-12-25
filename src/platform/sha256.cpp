#include "platform/sha256.h"
#include <windows.h>
#include <bcrypt.h>
#include <cstring>
#include <vector>
#pragma comment(lib, "bcrypt.lib")

namespace {
constexpr DWORD kFileChunk = 1u << 20;  // bytes read per call while hashing a file

struct HashHandle {
    BCRYPT_HASH_HANDLE h = nullptr;

    ~HashHandle() {
        if (h) {
            BCryptDestroyHash(h);
        }
    }
};

struct FileHandle {
    HANDLE h = INVALID_HANDLE_VALUE;

    ~FileHandle() {
        if (h != INVALID_HANDLE_VALUE) {
            CloseHandle(h);
        }
    }
};
}  // namespace

bool Rsxr_Sha256(const uint8_t* p, size_t n, RsxrSha256& out) {
    return n <= MAXDWORD && BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, const_cast<PUCHAR>(p), ULONG(n), out.bytes,
                                       ULONG(kRsxrSha256Size)) >= 0;
}

bool Rsxr_Sha256File(const wchar_t* path, RsxrSha256& out) {
    FileHandle file;

    file.h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                         OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (file.h == INVALID_HANDLE_VALUE) {
        return false;
    }

    HashHandle hash;
    if (BCryptCreateHash(BCRYPT_SHA256_ALG_HANDLE, &hash.h, nullptr, 0, nullptr, 0, 0) < 0) {
        return false;
    }

    std::vector<uint8_t> buf(kFileChunk);

    for (;;) {
        DWORD got = 0;
        if (!ReadFile(file.h, buf.data(), kFileChunk, &got, nullptr)) {
            return false;
        }

        if (got == 0) {
            break;
        }

        if (BCryptHashData(hash.h, buf.data(), got, 0) < 0) {
            return false;
        }
    }

    return BCryptFinishHash(hash.h, out.bytes, ULONG(kRsxrSha256Size), 0) >= 0;
}

bool Rsxr_Sha256Equal(const RsxrSha256& a, const RsxrSha256& b) {
    return std::memcmp(a.bytes, b.bytes, kRsxrSha256Size) == 0;
}

void Rsxr_Sha256Hex(const RsxrSha256& h, char (&hex)[kRsxrSha256HexSize]) {
    static const char kDigits[] = "0123456789ABCDEF";

    for (size_t i = 0; i < kRsxrSha256Size; ++i) {
        hex[2 * i] = kDigits[h.bytes[i] >> 4];
        hex[2 * i + 1] = kDigits[h.bytes[i] & 0xF];
    }

    hex[kRsxrSha256HexSize - 1] = 0;
}
