r"""Find every sites.json site in the Learn & Play build and compare the bytes there with the 2022 build.

    uv run python tools/lp_sites.py [--out lp_sites.json] [--show ID ...]

For each site: the 2022 address (the pattern match, as sitecheck.py finds it), the Learn & Play address (the pattern
start mapped with lp_addrmap.py, plus the site offset), and a status:

  same      the expected bytes are the same in Learn & Play, image addresses and branch fields masked
  differ    the site was found but its expected bytes differ (the code changed there)
  missing   the pattern start could not be mapped
"""

from __future__ import annotations

import json
import sys
from pathlib import Path

import lp_addrmap as am
import pefile
import sitecheck
from rsxrlib.pe import text_section

ROOT = Path(__file__).resolve().parents[1]


def masked(img: am.Image, va: int, n: int) -> tuple[bytes, bytes]:
    """Bytes at va..va+n with every image-address / branch field masked (decoded from the instruction start)."""
    data = img.read(va, n)
    mask = bytearray(b"\xff" * n)
    # Decode from up to 15 bytes before, so a site inside an instruction still sees its fields.
    for back in range(0, 16):
        ins = img.insns(va - back, n + back)
        if ins and ins[0].address == va - back:
            for i in ins:
                if i.address >= va + n:
                    break
                for k, _ in img.abs_fields(i):
                    for t in range(4):
                        p = i.address + k + t - va
                        if 0 <= p < n:
                            mask[p] = 0
            break
    return data, bytes(mask)


def place(sept: am.Image, lp: am.Image, s, va: int):
    """(Learn & Play VA or None, how, same bytes?, 2022 bytes, LP bytes) of the site found at `va` in 2022."""
    start = va - s.offset
    m = am.map_addr(sept, lp, start)
    how = m["how"]
    if m["rva"] is None:
        m2 = am.map_addr(sept, lp, va)  # the site itself, when the pattern start moved apart
        # A site inside an instruction (a `bytes` operand edit): map the instruction that holds it.
        back = 1
        while m2["rva"] is None and back < 16:
            ins = sept.insns(va - back, 16)
            if ins and ins[0].address == va - back and ins[0].size > back:
                m3 = am.map_addr(sept, lp, va - back)
                if m3["rva"] is not None:
                    m2 = {"rva": m3["rva"] + back, "how": f"insn -{back} {m3['how']}"}
            back += 1
        # Last: the site's own instructions only (the code before and after it changed).
        back = 0
        while m2["rva"] is None and back < 16:
            ins = sept.insns(va - back, 16)
            if ins and ins[0].address == va - back:  # any instruction start up to 16 bytes before the site
                m3 = am.map_short(sept, lp, va - back, max(len(s.expect), 1) + back)
                if m3["rva"] is not None:
                    m2 = {"rva": m3["rva"] + back, "how": f"insn -{back} {m3['how']}"}
            back += 1
        if m2["rva"] is None:
            return None, how, False, b"", b""
        lva = lp.base + m2["rva"]
        how = "site " + m2["how"]
    else:
        lva = lp.base + m["rva"] + s.offset
    n = max(len(s.expect), 1)
    if s.kind in ("ref", "callref", "rel32"):  # an operand: the value itself is the image address
        a, am_ = sept.read(va, n), bytes(n)
        b, bm = lp.read(lva, n), bytes(n)
        if s.kind == "callref":
            am_ = bm = bytes([255]) + bytes(n - 1)  # the E8 itself must be there
    else:
        a, am_ = masked(sept, va, n)
        b, bm = masked(lp, lva, n)
    same = all(x == y or not (ma and mb) for x, y, ma, mb in zip(a, b, am_, bm))
    # A function start found through the code before it can land in the int3 padding when that code changed length:
    # the function starts after the padding.
    if not same and sept.read(va - 1, 1) == bytes([0xCC]) and lp.read(lva, 1) == bytes([0xCC]):
        pad = lva
        while pad < lva + 16 and lp.read(pad, 1) == bytes([0xCC]):
            pad += 1
        b, bm = masked(lp, pad, n) if s.kind not in ("ref", "callref", "rel32") else (lp.read(pad, n), bm)
        if all(x == y or not (ma and mb) for x, y, ma, mb in zip(a, b, am_, bm)):
            return pad, how + f", after {pad - lva} bytes of padding", True, a, b
    return lva, how, same, a, b


def same_at(sept: am.Image, lp: am.Image, s, va: int, lva: int) -> bool:
    """True when the site's bytes at `lva` in Learn & Play are its 2022 bytes at `va` (image addresses aside)."""
    n = max(len(s.expect), 1)
    if s.kind in ("ref", "callref", "rel32"):
        return s.kind != "callref" or lp.read(lva, 1) == sept.read(va, 1)
    a, am_ = masked(sept, va, n)
    b, bm = masked(lp, lva, n)
    return all(x == y or not (ma and mb) for x, y, ma, mb in zip(a, b, am_, bm))


def outliers(placed: list[tuple[int, int]], near: int = 0x40000, apart: int = 0x2000) -> dict[int, list[int]]:
    """Sites whose shift (Learn & Play - 2022) is far from both neighbours' (code moves in blocks, so a lone shift is
    a wrong match elsewhere). `placed`: (2022 VA, LP VA). Returns {2022 VA: the neighbours' shifts}."""
    pts = sorted((va, lva - va) for va, lva in placed)
    out = {}
    for i, (va, d) in enumerate(pts):
        nb = [pts[j][1] for j in (i - 1, i + 1) if 0 <= j < len(pts) and abs(pts[j][0] - va) < near]
        if nb and all(abs(d - x) > apart for x in nb):
            out[va] = nb
    return out


def locate(sept: am.Image, lp: am.Image, s, va: int) -> int | None:
    """The Learn & Play VA of the site, or None when it is not found or its bytes differ."""
    lva, _, same, _, _ = place(sept, lp, s, va)
    return lva if lva is not None and same else None


def main(argv: list[str]) -> int:
    checksum, sites = sitecheck.load(ROOT / "sites.json")
    pe = pefile.PE(str(am.SEPT), fast_load=True)
    text, text_va = text_section(pe)
    sept, lp = am.Image(am.SEPT), am.Image(am.LP)
    out = {}
    counts: dict[str, int] = {}
    for s in sites:
        ok, msg, va, tgt = sitecheck.check_site(text, text_va, s)
        if not ok:
            out[s.id] = {"status": "sept-fail", "why": msg}
            continue
        lva, how, same, a, b = place(sept, lp, s, va)
        if lva is None:
            out[s.id] = {"status": "missing", "sept": f"{va:08X}", "why": how}
            counts["missing"] = counts.get("missing", 0) + 1
            continue
        st = "same" if same else "differ"
        counts[st] = counts.get(st, 0) + 1
        out[s.id] = {
            "status": st,
            "sept": f"{va:08X}",
            "lp_rva": f"{lva - lp.base:08X}",
            "how": how,
            "kind": s.kind,
            "sept_bytes": a.hex(" "),
            "lp_bytes": b.hex(" "),
        }
    if "--out" in argv:
        Path(argv[argv.index("--out") + 1]).write_text(json.dumps(out, indent=1) + "\n", encoding="utf-8")
    if "--show" in argv:
        for sid in argv[argv.index("--show") + 1 :]:
            print(sid, json.dumps(out.get(sid), indent=1))
    print(counts)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
