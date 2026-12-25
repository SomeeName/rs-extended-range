r"""sites.json + both unpacked images -> sites_lp.json, the site table of the Learn & Play build.

    uv run python tools/gen_lp_sites.py [--out sites_lp.json]

Each site keeps its id, kind, length, offset and branch-target fields. Only the bytes change:

  pattern  the Learn & Play bytes at the pattern start, as long as the 2022 pattern (longer when needed to be
           unique). Every 4-byte image address and every rel32 branch field is a wildcard, so the pattern matches
           wherever the game was loaded (Learn & Play has ASLR). The site bytes that the 2022 patterns of the
           plain-PSARC unit leave open are open here too: a CDLC enabler may have overwritten them already.
  expect   the Learn & Play bytes at the site. An image address in them is stored as the address at the preferred
           base 0x400000 and listed in `relocs`: the mod adds (load base - 0x400000) before it compares.
  write    a `bytes` site's replacement: the 2022 edit applied to the Learn & Play bytes. An image address it changes
           keeps its distance from the original value.

A site that cannot be placed is left out, and its feature stays off in Learn & Play (unit isolation).
"""

from __future__ import annotations

import json
import struct
import sys
from pathlib import Path

import lp_addrmap as am
import lp_sites
import pefile
import sitecheck
from rsxrlib import sitetable
from rsxrlib.pe import text_section
from rsxrlib.patterns import hexbytes

ROOT = Path(__file__).resolve().parents[1]
LP_CHECKSUM = 0x0176EC34
PREFERRED = 0x400000
# Sites whose function Learn & Play linked far away from its 2022 neighbours. Their own placement is kept when no
# neighbour's shift fits. ToneResume: CONFIRMED 0x7ECAB7 -> 0x46E707, the only caller of the tone timeline
# accessor with the same register choice (lea edx/push edx, lea eax/push eax) in both builds.
RELINKED = {"ToneResume"}


def fields(img: am.Image, va: int, n: int) -> list[tuple[int, bool]]:
    """(offset from va, is-absolute) of each 4-byte image-address or rel32 field that overlaps va..va+n."""
    out = []
    start = img.insn_start(va)
    for i in img.insns(start, n + (va - start)):
        if i.address >= va + n:
            break
        for k, v in img.abs_fields(i):
            out.append((i.address + k - va, v is not None))
    return out


def open_bytes(s: sitecheck.Site) -> list[int]:
    """The site bytes (offsets from the pattern start) to leave open, as the 2022 pattern does. Only the plain-PSARC
    unit needs it: it looks for its sites without comparing `expect`, because a CDLC enabler may be there first."""
    if s.group != "psarc":
        return []
    toks = s.pattern.split()
    return [i for i in range(max(s.offset, 0), min(s.offset + len(s.expect), len(toks))) if toks[i] == "??"]


def lp_pattern(lp: am.Image, start: int, n: int, wild: list[int]) -> tuple[str, int] | None:
    """A pattern unique in Learn & Play's .text that starts `pre` bytes before `start`: (pattern, pre). The bytes at
    the offsets `wild` from `start` stay open."""
    for pre in (0, 16, 32, 64, 128, 256, 512):
        for length in (n, n + 8, n + 16, n + 32, n + 64):
            p0, total = start - pre, pre + length
            data = lp.read(p0, total)
            mask = bytearray([255] * total)
            for off, _ in fields(lp, p0, total):
                for t in range(4):
                    if 0 <= off + t < total:
                        mask[off + t] = 0
            for off in wild:
                mask[pre + off] = 0
            if sum(1 for m in mask if m) < 8:
                continue
            hits = am.search(lp, data, bytes(mask), limit=2)
            if hits == [p0]:
                return " ".join(f"{b:02X}" if m else "??" for b, m in zip(data, mask)), pre
    return None


def place_twins(sept: am.Image, lp: am.Image, found_at: list) -> None:
    """A site the signature search could not tell apart (the same code twice in one function) gets the shift of the
    nearest placed site within 4000h bytes, if the site's bytes are there."""
    placed = sorted((va, lva - va) for _, va, lva in found_at if lva is not None)
    for k, (s, va, lva) in enumerate(found_at):
        if lva is None and va is not None:
            near = sorted((abs(pva - va), d) for pva, d in placed if abs(pva - va) < 0x4000)
            fix = [va + d for _, d in near[:2] if lp_sites.same_at(sept, lp, s, va, va + d)]
            found_at[k] = (s, va, fix[0] if fix else None)


LP_NAME = "sites_lp.json"


def main(argv: list[str]) -> int:
    out_path = Path(argv[argv.index("--out") + 1]) if "--out" in argv else ROOT / LP_NAME
    _, sites = sitecheck.load(ROOT / "sites.json")
    pe = pefile.PE(str(am.SEPT), fast_load=True)
    text, text_va = text_section(pe)
    sept, lp = am.Image(am.SEPT), am.Image(am.LP)
    delta_lp = lp.base - PREFERRED
    rows, missing = [], []
    found_at = []
    for s in sites:
        ok, msg, va, tgt = sitecheck.check_site(text, text_va, s)
        found_at.append((s, va, lp_sites.locate(sept, lp, s, va) if ok else None))
    # A site whose shift disagrees with both neighbours matched somewhere else: retry at a neighbour's shift.
    odd = lp_sites.outliers([(va, lva) for _, va, lva in found_at if lva is not None])
    for k, (s, va, lva) in enumerate(found_at):
        if lva is not None and va in odd:
            fix = [va + d for d in odd[va] if lp_sites.same_at(sept, lp, s, va, va + d)]
            found_at[k] = (s, va, fix[0] if fix else (lva if s.id in RELINKED else None))
    place_twins(sept, lp, found_at)
    for s, va, lva in found_at:
        if lva is None:
            missing.append(f"{s.id} (not found)")
            continue
        n = len(s.expect)
        exp = bytearray(lp.read(lva, n))
        relocs = []
        if s.kind in ("ref", "callref", "rel32"):
            abs_fields = [(0, True)] if s.kind == "ref" else []
        else:
            abs_fields = [(o, a) for o, a in fields(lp, lva, n) if a]
        # A value that is the same in both builds is a constant in the image's range (a bit mask such as 0x400000),
        # not an address: an address moves with the image base.
        abs_fields = [
            (o, a) for o, a in abs_fields if not (0 <= o and o + 4 <= n and exp[o : o + 4] == s.expect[o : o + 4])
        ]
        bad = False
        for off, _ in abs_fields:
            if off < 0 or off + 4 > n:
                bad = True  # an address field cut by the site's edges
                break
            v = struct.unpack_from("<I", exp, off)[0]
            struct.pack_into("<I", exp, off, v - delta_lp)
            relocs.append(off)
        if bad:
            missing.append(f"{s.id} (address field cut)")
            continue
        write = b""
        if s.kind == "bytes" and any(not sept.in_image(struct.unpack_from("<I", s.write, o)[0]) for o in relocs):
            missing.append(f"{s.id} (the edit moves an address field)")  # the write holds no address there
            continue
        if s.kind == "bytes":
            sexp, swr = s.expect, s.write
            w = bytearray(exp)
            for k in range(n):
                if swr[k] != sexp[k]:
                    w[k] = swr[k]
            for off in relocs:  # an address the 2022 edit changed: same distance from the original
                se = struct.unpack_from("<I", sexp, off)[0]
                sw = struct.unpack_from("<I", swr, off)[0]
                le = struct.unpack_from("<I", exp, off)[0]
                struct.pack_into("<I", w, off, le + (sw - se))
            write = bytes(w)
        found = lp_pattern(lp, lva - s.offset, len(s.pattern.split()), open_bytes(s))
        if found is None:
            missing.append(f"{s.id} (no unique pattern)")
            continue
        pat, pre = found
        rows.append(
            {
                "id": s.id,
                "pattern": pat,
                "offset": s.offset + pre,
                "expect": hexbytes(exp),
                "write": hexbytes(write),
                "relocs": relocs,
            }
        )
    doc = {
        "pe_checksum": f"0x{LP_CHECKSUM:08X}",
        "preferred_base": f"0x{PREFERRED:08X}",
        "note": "Generated by tools/gen_lp_sites.py from sites.json and the Learn & Play image - do not edit.",
        "missing": missing,
        "sites": rows,
    }
    # A feature's own sites (private extras) get their own table next to their sites.json: the public tree has neither.
    for extra in sitetable.feature_files(ROOT / "sites.json"):
        own = {s["id"] for s in json.loads(extra.read_text(encoding="utf-8"))["sites"]}
        part = {"note": doc["note"], "sites": [r for r in rows if r["id"] in own]}
        doc["sites"] = [r for r in doc["sites"] if r["id"] not in own]
        p = out_path.with_name(f"{extra.parent.name}_{out_path.name}") if "--out" in argv else extra.with_name(LP_NAME)
        p.write_text(sitetable.dump(part), encoding="utf-8", newline="\n")
    out_path.write_text(sitetable.dump(doc), encoding="utf-8", newline="\n")
    print(f"{out_path.name}: {len(rows)} sites, {len(missing)} missing: {', '.join(missing)}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
