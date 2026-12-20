#include "platform/resolve.h"
#include "platform/build.h"
#include "platform/pattern.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <utility>

namespace {
constexpr size_t kRsxrUnpackingFailShare = 20;  // more than 1 in this many sites failing looks like unpacking

std::string Err(const RsxrSite& s, const char* what) {
    return std::string(s.id) + ": " + what;
}

int32_t ReadRel(const uint8_t* p, int size) {
    if (size == 1) {
        return static_cast<int8_t>(p[0]);
    }

    int32_t v;

    std::memcpy(&v, p, 4);

    return v;
}
}  // namespace

bool Rsxr_LocateSite(const RsxrSite& s, const uint8_t* text, size_t size, const size_t* hist, size_t* off,
                     std::vector<uint8_t>* expect, std::string* why) {
    RsxrPattern pat, exp;

    if (!Rsxr_ParsePattern(s.pattern, pat) || !Rsxr_ParsePattern(s.expect, exp)) {
        *why = "bad pattern";
        return false;
    }

    // `expect` doubles as the rollback bytes: a wildcard there would restore 0x00
    if (std::find(exp.wild.begin(), exp.wild.end(), true) != exp.wild.end()) {
        *why = "expect has a wildcard";
        return false;
    }

    if (!Rsxr_ApplyRelocs(s, exp.bytes)) {
        *why = "bad relocs";
        return false;
    }

    const auto hits = Rsxr_FindAll(text, size, pat, 2, hist);

    if (hits.size() != 1) {
        char msg[64];

        std::snprintf(msg, sizeof msg, "%zu matches (need 1)", hits.size());
        *why = msg;
        return false;
    }

    // signed: a negative offset before the start of .text must fail, not wrap
    const int64_t soff = static_cast<int64_t>(hits[0]) + s.offset;

    if (soff < 0 || static_cast<uint64_t>(soff) + exp.bytes.size() > size) {
        *why = "site runs outside .text";
        return false;
    }

    *off = static_cast<size_t>(soff);
    *expect = std::move(exp.bytes);

    return true;
}

RsxrResolveResult Rsxr_ResolveAll(const RsxrSite* sites, int count, const uint8_t* text, size_t size,
                                  uintptr_t textVa) {
    RsxrResolveResult r{true, {}, {}, {}, {}};
    size_t hist[256];  // one pass over .text: each pattern scans for its rarest fixed byte

    Rsxr_ByteHistogram(text, size, hist);

    for (int i = 0; i < count; ++i) {
        const RsxrSite& s = sites[i];
        size_t off = 0;
        std::vector<uint8_t> expect;
        std::string why;

        if (!Rsxr_LocateSite(s, text, size, hist, &off, &expect, &why)) {
            r.errors.push_back(Err(s, why.c_str()));
            r.failed.push_back(&s);
            continue;
        }

        if (std::memcmp(text + off, expect.data(), expect.size()) != 0) {
            r.errors.push_back(Err(s, "bytes at the site differ from expect (other build or already patched)"));
            r.failed.push_back(&s);
            continue;
        }

        RsxrResolved res{&s, textVa + off, 0, expect};

        if (s.targetRelAt >= 0) {
            const size_t relSize = s.targetRelSize == 1 ? 1u : 4u;  // ReadRel reads 4 bytes for anything but 1

            if (off + static_cast<size_t>(s.targetRelAt) + relSize > size) {
                r.errors.push_back(Err(s, "branch target field runs past .text"));
                r.failed.push_back(&s);
                continue;
            }

            res.target = textVa + off + s.targetInsnEnd + ReadRel(text + off + s.targetRelAt, s.targetRelSize);
        }

        if (s.kind == RsxrKind::Ref) {  // data reference: the "target" is the dword at the site
            if (off + 4 > size) {
                r.errors.push_back(Err(s, "ref site runs past .text"));
                r.failed.push_back(&s);
                continue;
            }

            uint32_t v;

            std::memcpy(&v, text + off, 4);
            res.target = v;
        }

        r.sites.push_back(res);
    }

    r.ok = r.errors.empty();
    r.resolved = r.sites;
    if (!r.ok) {
        r.sites.clear();
    }

    return r;
}

bool Rsxr_ResolveSettled(const RsxrResolveResult& res, RsxrResolveWatch& watch, int count) {
    if (res.ok) {
        return true;
    }

    size_t failures = 0;

    for (const RsxrSite* f : res.failed) {
        if (std::find(watch.everResolved.begin(), watch.everResolved.end(), f) == watch.everResolved.end()) {
            ++failures;
        }
    }

    for (const auto& r : res.resolved) {
        if (std::find(watch.everResolved.begin(), watch.everResolved.end(), r.site) == watch.everResolved.end()) {
            watch.everResolved.push_back(r.site);
        }
    }

    const bool few = failures * kRsxrUnpackingFailShare <= size_t(count);
    const bool shrank = failures < watch.lastFailures;

    watch.lastFailures = failures;

    return few && !shrank;
}
