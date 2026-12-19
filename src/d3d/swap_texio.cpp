#include "d3d/swap_texio.h"
#include "platform/seh.h"
#include <windows.h>
#include <cstdio>
#include <cstring>

namespace rsxrswap {
namespace {
struct Locked {
    IDirect3DTexture9* tex;
    UINT level;
} g_locked;  // the level a read or write holds locked (the fault handler unlocks it)

// LockRect/UnlockRect with the level remembered, so the fault handler can unlock it.
bool LockLevel(IDirect3DTexture9* t, UINT k, D3DLOCKED_RECT* lr, DWORD flags) {
    if (FAILED(t->LockRect(k, lr, nullptr, flags))) {
        return false;
    }

    g_locked = {t, k};

    return true;
}

void UnlockLevel(IDirect3DTexture9* t, UINT k) {
    g_locked = {};
    t->UnlockRect(k);
}

}  // namespace

bool ReadLevels(IDirect3DTexture9* t, std::vector<RsxrImage>& out, char* why, size_t whyLen) {
    for (UINT k = 0; k < out.size(); ++k) {
        D3DSURFACE_DESC d{};
        D3DLOCKED_RECT lr{};

        if (FAILED(t->GetLevelDesc(k, &d))) {
            std::snprintf(why, whyLen, "GetLevelDesc level %u failed", k);
            return false;
        }

        if (d.Format != D3DFMT_A8R8G8B8 && d.Format != D3DFMT_X8R8G8B8) {  // rows below are read as 32-bit pixels
            std::snprintf(why, whyLen, "level %u: format %u is not 32-bit RGB", k, unsigned(d.Format));
            return false;
        }

        RsxrImage& im = out[k];

        im.w = d.Width;
        im.h = d.Height;
        im.px.assign(size_t(im.w) * im.h, 0);

        if (!LockLevel(t, k, &lr, D3DLOCK_READONLY)) {
            std::snprintf(why, whyLen, "LockRect level %u failed", k);
            return false;
        }

        const auto* src = static_cast<const uint8_t*>(lr.pBits);

        if (!src) {  // never after a successful LockRect; keeps the copy below provably non-null
            UnlockLevel(t, k);
            std::snprintf(why, whyLen, "LockRect level %u returned no bits", k);
            return false;
        }

        for (unsigned y = 0; y < im.h; ++y) {
            std::memcpy(&im.px[size_t(y) * im.w], src + size_t(y) * lr.Pitch, size_t(im.w) * 4);
        }

        UnlockLevel(t, k);
    }

    return true;
}

bool Inspect(IDirect3DTexture9* t, Inspection& out, char* why, size_t whyLen) {
    if (FAILED(t->GetLevelDesc(0, &out.d))) {
        std::snprintf(why, whyLen, "GetLevelDesc(0) failed");
        return false;
    }

    const D3DSURFACE_DESC& d = out.d;

    out.levels = t->GetLevelCount();
    const RsxrRampPlan plan =
        RsxrRamp_Plan({uint32_t(d.Format), d.Width, d.Height, out.levels, uint32_t(d.Pool), d.Usage});

    if (plan.verdict == RsxrRampVerdict::Refuse) {
        std::snprintf(why, whyLen, "%s", plan.why);
        return false;
    }

    out.lv.assign(out.levels, RsxrImage{});
    if (!ReadLevels(t, out.lv, why, whyLen)) {
        return false;
    }

    out.read = true;
    out.row7 = RsxrRamp_RowSpread(out.lv[0], kRsxrRow6[0]);
    out.row15 = RsxrRamp_RowSpread(out.lv[0], kRsxrRow6[1]);
    out.kind = RsxrRamp_Kind(out.lv[0]);

    return true;
}

namespace {
int DescribeRow(char* out, size_t n, unsigned row, unsigned h, const RsxrRowSpread& s) {
    const unsigned y0 = row * h / kRsxrRampRows, y1 = (row + 1) * h / kRsxrRampRows - 1;

    return std::snprintf(out, n, "row %u (lines %u-%u): R %u-%u G %u-%u B %u-%u spread %u/%u/%u", row, y0, y1,
                         unsigned(s.lo[0]), unsigned(s.hi[0]), unsigned(s.lo[1]), unsigned(s.hi[1]), unsigned(s.lo[2]),
                         unsigned(s.hi[2]), unsigned(s.spread[0]), unsigned(s.spread[1]), unsigned(s.spread[2]));
}
}  // namespace

void Describe(const Inspection& in, char* out, size_t n) {
    int k = std::snprintf(out, n, "fmt=%u pool=%u levels=%u %ux%u usage=%08lX", unsigned(in.d.Format),
                          unsigned(in.d.Pool), in.levels, in.d.Width, in.d.Height, in.d.Usage);

    if (!in.read || k < 0 || size_t(k) >= n) {
        return;
    }

    k += std::snprintf(out + k, n - k, "; ");
    if (size_t(k) < n) {
        k += DescribeRow(out + k, n - k, kRsxrRow6[0], in.lv[0].h, in.row7);
    }
    if (size_t(k) < n) {
        k += std::snprintf(out + k, n - k, "; ");
    }
    if (size_t(k) < n) {
        DescribeRow(out + k, n - k, kRsxrRow6[1], in.lv[0].h, in.row15);
    }
}

namespace {
bool LineDiffers(const RsxrImage& a, const RsxrImage& b, unsigned y) {
    return std::memcmp(&a.px[size_t(y) * a.w], &b.px[size_t(y) * a.w], size_t(a.w) * 4) != 0;
}

// Writes the lines of `src` that differ between `a` and `b` into level k of t. False: why.
bool WriteLines(IDirect3DTexture9* t, UINT k, const RsxrImage& a, const RsxrImage& b, const RsxrImage& src,
                unsigned* lines, char* why, size_t whyLen) {
    D3DLOCKED_RECT lr{};

    if (!LockLevel(t, k, &lr, 0)) {
        std::snprintf(why, whyLen, "LockRect (write) level %u failed", k);
        return false;
    }

    auto* dst = static_cast<uint8_t*>(lr.pBits);

    if (!dst) {  // never after a successful LockRect; keeps the copy below provably non-null
        UnlockLevel(t, k);
        std::snprintf(why, whyLen, "LockRect (write) level %u returned no bits", k);
        return false;
    }

    for (unsigned y = 0; y < src.h; ++y) {
        if (LineDiffers(a, b, y)) {
            std::memcpy(dst + size_t(y) * lr.Pitch, &src.px[size_t(y) * src.w], size_t(src.w) * 4);
            ++*lines;
        }
    }

    UnlockLevel(t, k);

    return true;
}

// Reads level k back and compares every line with `want`. False: why.
bool ReadBack(IDirect3DTexture9* t, UINT k, const RsxrImage& want, char* why, size_t whyLen) {
    D3DLOCKED_RECT lr{};

    if (!LockLevel(t, k, &lr, D3DLOCK_READONLY)) {
        std::snprintf(why, whyLen, "LockRect (read back) level %u failed", k);
        return false;
    }

    const auto* src = static_cast<const uint8_t*>(lr.pBits);
    bool same = src != nullptr;

    for (unsigned y = 0; y < want.h && same; ++y) {
        same = std::memcmp(src + size_t(y) * lr.Pitch, &want.px[size_t(y) * want.w], size_t(want.w) * 4) == 0;
    }

    UnlockLevel(t, k);
    if (!same) {
        std::snprintf(why, whyLen, "read-back of level %u differs", k);
    }

    return same;
}
}  // namespace

bool PaintInPlace(IDirect3DTexture9* t, const Inspection& in, const uint32_t rgb[2], PaintReport& rep, char* why,
                  size_t whyLen) {
    // The eighth string's band (V7) is painted with every ramp: unused lines on 6/7-string guitars.
    const uint32_t rgb8[2] = {rsxrcolour::Colour8(0), rsxrcolour::Colour8(1)};
    const RsxrRampBuild b = RsxrRamp_Build(in.lv, rgb, rgb8);
    const RsxrRampCheck chk = RsxrRamp_Verify(in.lv, b, rgb, rgb8);

    if (!chk.exact || !chk.v6Pure) {
        std::snprintf(why, whyLen, "self-check failed: exact=%d v6-pure=%d %s", int(chk.exact), int(chk.v6Pure),
                      chk.why.c_str());
        return false;
    }

    rep = {b.customLevels, 0};
    UINT k = 0;
    bool ok = true;

    for (; k < b.customLevels && ok; ++k) {
        ok = WriteLines(t, k, in.lv[k], b.levels[k], b.levels[k], &rep.lines, why, whyLen);
    }

    for (UINT r = 0; r < b.customLevels && ok; ++r) {
        ok = ReadBack(t, r, b.levels[r], why, whyLen);
    }

    if (ok) {
        return true;
    }

    // Put the old lines back on every level written so far (best effort; a lock that failed above fails here too).
    const size_t used = std::strlen(why);
    unsigned restored = 0;
    char ignored[64] = {};
    bool back = true;

    for (UINT r = 0; r < k; ++r) {
        back = WriteLines(t, r, in.lv[r], b.levels[r], in.lv[r], &restored, ignored, sizeof ignored) && back;
    }

    std::snprintf(why + used, whyLen - used,
                  back ? " (old lines written back)" : " (writing the old lines back failed)");

    return false;
}

void UnlockAfterFault() {
    if (g_locked.tex) {
        __try {
            g_locked.tex->UnlockRect(g_locked.level);
        } __except (Rsxr_FaultFilter(GetExceptionCode())) {
        }

        g_locked = {};
    }
}

void ForgetLocked() {
    g_locked = {};
}
}  // namespace rsxrswap
