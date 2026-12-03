r"""Map September 2022 game addresses to the Learn & Play build (December 2024, PE checksum 0x0176EC34).

    uv run python tools/lp_addrmap.py ADDR [ADDR ...]          # print the mapping of a few addresses
    uv run python tools/lp_addrmap.py --file addrs.txt --out lp_addrmap.json

Both inputs are unpacked images, the game as it is in memory (tools/rsxrlib/game_files.py): original/Rocksmith2014.unpacked.exe
(base 0x400000) and lp/Rocksmith2014_lp.unpacked.exe (the base it loaded at). Learn & Play has ASLR, so a result is an RVA:
the address at run time is the module base plus the RVA.

Code addresses: the instructions from the address on become a signature. Relative branch fields and every 4-byte
operand that points into the image are wildcards. The signature grows until it matches once in Learn & Play's
.text. Data addresses (no instruction starts there): an instruction of the 2022 code that uses the address as an
operand is mapped, and its operand is read in Learn & Play. A result is a candidate. It says the same bytes occur
once, not that the code does the same thing.
"""

from __future__ import annotations

import json
import struct
import sys
from pathlib import Path

import capstone
import numpy as np
import pefile

from rsxrlib import game_files, sitetable
from rsxrlib.pe import text_header, text_section

# The unpacked images, as the game has them in memory. The analysis images rewrite the VMProtect import calls to a
# synthetic import table (.idata2), so their bytes differ from the running game wherever code calls an import.
SEPT = game_files.UNPACKED_EXE
LP = game_files.LP_UNPACKED_EXE
SIZES = (16, 24, 32, 48, 64, 96, 128, 192, 256)


class Image:
    def __init__(self, path: Path):
        pe = pefile.PE(str(path), fast_load=True)
        self.base = pe.OPTIONAL_HEADER.ImageBase
        self.size = pe.OPTIONAL_HEADER.SizeOfImage
        self.mem = bytearray(self.size)
        for s in pe.sections:
            data = s.get_data()[: s.Misc_VirtualSize]
            self.mem[s.VirtualAddress : s.VirtualAddress + len(data)] = data
        text = text_header(pe)
        self.text0 = text.VirtualAddress
        self.text1 = text.VirtualAddress + text.Misc_VirtualSize
        self.md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
        self.md.detail = True

    def in_image(self, va: int) -> bool:
        return self.base <= va < self.base + self.size

    def in_text(self, va: int) -> bool:
        return self.text0 <= va - self.base < self.text1

    def read(self, va: int, n: int) -> bytes:
        r = va - self.base
        return bytes(self.mem[r : r + n])

    def insns(self, va: int, n: int):
        return list(self.md.disasm(self.read(va, n + 16), va))

    def insn_start(self, va: int) -> int:
        """Start of the instruction that holds `va`: decode from 16 different points before it and take the
        boundary most of them agree on (x86 decoding falls into step after a few instructions)."""
        votes: dict[int, int] = {}
        for s0 in range(va - 64, va - 48):
            last, reached = None, False
            for i in self.md.disasm(self.read(s0, va - s0 + 16), s0):
                if i.address > va:
                    break
                last = i.address
                reached = i.address + i.size > va
            if reached:  # a decode that stopped early (bytes capstone rejects) does not vote
                votes[last] = votes.get(last, 0) + 1
        return max(votes, key=votes.get) if votes else va

    def abs_fields(self, insn) -> list[tuple[int, int]]:
        """(offset in insn, value) of each 4-byte field that holds an image address or a relative branch."""
        out = []
        b = insn.bytes
        if insn.group(capstone.CS_GRP_JUMP) or insn.group(capstone.CS_GRP_CALL):
            if b[0] in (0xE8, 0xE9) and len(b) == 5:
                out.append((1, None))
            elif b[0] == 0x0F and len(b) == 6 and 0x80 <= b[1] <= 0x8F:
                out.append((2, None))
        # Exact operand fields (capstone's encoding offsets): a 4-byte displacement or immediate that holds an
        # image address.
        for off, size in ((insn.disp_offset, insn.disp_size), (insn.imm_offset, insn.imm_size)):
            if size == 4 and off and not any(off == o for o, _ in out):
                v = struct.unpack_from("<I", b, off)[0]
                if self.in_image(v):
                    out.append((off, v))
        return out


def signature(img: Image, va: int, n: int) -> tuple[bytes, bytes]:
    data, mask = bytearray(), bytearray()
    for i in img.insns(va, n):
        if len(data) >= n:
            break
        m = bytearray(b"\xff" * len(i.bytes))
        for k, _ in img.abs_fields(i):
            m[k : k + 4] = b"\0\0\0\0"
        data += i.bytes
        mask += m
    return bytes(data[:n]), bytes(mask[:n])


def search(img: Image, data: bytes, mask: bytes, limit: int = 3) -> list[int]:
    # Anchor on the longest run of fixed bytes.
    best, run, start = (0, 0), 0, 0
    for k, m in enumerate(mask + b"\0"):
        if m == 0xFF:
            if run == 0:
                start = k
            run += 1
        else:
            if run > best[1]:
                best = (start, run)
            run = 0
    a0, alen = best
    if alen < 4:
        return []
    anchor = data[a0 : a0 + alen]
    hits = []
    mem = img.mem
    pos = img.text0
    while True:
        j = mem.find(anchor, pos, img.text1)
        if j < 0:
            break
        s = j - a0
        if s >= img.text0 and all(not m or mem[s + k] == data[k] for k, m in enumerate(mask)):
            hits.append(img.base + s)
            if len(hits) >= limit:
                break
        pos = j + 1
    return hits


def map_code(sept: Image, lp: Image, va: int) -> dict | None:
    r = map_forward(sept, lp, va)
    if r and r["rva"] is not None:
        return r
    b = map_backward(sept, lp, va)
    return b if b["rva"] is not None else r


def map_short(sept: Image, lp: Image, va: int, n: int) -> dict:
    """Just the `n` bytes (whole instructions, at least 8) at `va`, when the code around them changed: unique in .text."""
    end = va
    for i in sept.insns(va, n + 16):
        if end - va >= max(n, 8):
            break
        end = i.address + i.size
    data, mask = signature(sept, va, end - va)
    if sum(1 for m in mask if m) < 8:
        return {"rva": None, "how": "short: too few fixed bytes"}
    hits = search(lp, data, mask)
    if len(hits) == 1:
        return {"rva": hits[0] - lp.base, "how": f"short sig {end - va}"}
    return {"rva": None, "how": f"short: {len(hits)} matches at {end - va} bytes"}


def map_backward(sept: Image, lp: Image, va: int) -> dict:
    """The bytes that end at `va` (a resume point after changed code): unique there, the address follows them."""
    for k in (16, 24, 32, 48, 64, 96):
        for start in range(va - k, va - k - 8, -1):  # a start that decodes onto `va` exactly
            pos, ok = start, False
            for i in sept.insns(start, k + 8):
                if i.address == va:
                    ok = True
                    break
                if i.address > va:
                    break
            if not ok:
                continue
            data, mask = signature(sept, start, va - start)
            hits = search(lp, data, mask)
            if len(hits) == 1:
                return {"rva": hits[0] + (va - start) - lp.base, "how": f"code ending here, {va - start} bytes"}
            if not hits:
                return {"rva": None, "how": f"backward: no match at {va - start} bytes"}
            break
    return {"rva": None, "how": "backward: several matches"}


def map_forward(sept: Image, lp: Image, va: int) -> dict | None:
    for n in SIZES:
        data, mask = signature(sept, va, n)
        if len(data) < n:
            return None
        hits = search(lp, data, mask)
        if len(hits) == 1:
            return {"rva": hits[0] - lp.base, "how": f"code sig {n}"}
        if not hits:
            return {"rva": None, "how": f"no match at {n} bytes"}
    return {"rva": None, "how": "several matches at 256 bytes"}


def map_data(sept: Image, lp: Image, va: int, tries: int = 8) -> dict:
    needle = struct.pack("<I", va)
    seen = 0
    pos = sept.text0
    while seen < tries:
        j = sept.mem.find(needle, pos, sept.text1)
        if j < 0:
            break
        pos = j + 1
        for back in range(1, 8):
            ia = sept.base + j - back
            ins = sept.insns(ia, 1)
            if not ins or ins[0].address != ia or ins[0].size <= back:
                continue
            fields = [k for k, v in sept.abs_fields(ins[0]) if v == va and k == back]
            if not fields:
                continue
            seen += 1
            m = map_code(sept, lp, ia)
            if m and m["rva"] is not None:
                li = lp.insns(lp.base + m["rva"], 1)
                if li and li[0].size == ins[0].size:
                    v = struct.unpack_from("<I", li[0].bytes, back)[0]
                    if lp.in_image(v):
                        return {"rva": v - lp.base, "how": f"data via {ia:08X}"}
            break
    return {"rva": None, "how": f"data: no mapped user ({seen} tried)"}


_CALLS: dict[int, list[int]] | None = None


def callers(sept: Image, va: int) -> list[int]:
    """Every E8/E9 rel32 in the 2022 .text that targets `va` (start of the branch instruction)."""
    global _CALLS
    if _CALLS is None:
        a = np.frombuffer(bytes(sept.mem[sept.text0 : sept.text1]), dtype=np.uint8)
        idx = np.nonzero((a[:-4] == 0xE8) | (a[:-4] == 0xE9))[0]
        rel = (
            a[idx + 1].astype(np.int64)
            | a[idx + 2].astype(np.int64) << 8
            | a[idx + 3].astype(np.int64) << 16
            | a[idx + 4].astype(np.int64) << 24
        )
        rel = np.where(rel >= 1 << 31, rel - (1 << 32), rel)
        src = idx + sept.text0 + sept.base
        tgt = src + 5 + rel
        _CALLS = {}
        for s_, t_ in zip(src.tolist(), tgt.tolist()):
            _CALLS.setdefault(t_, []).append(s_)
    return _CALLS.get(va, [])


def map_via_callers(sept: Image, lp: Image, va: int, tries: int = 12) -> dict:
    votes: dict[int, int] = {}
    tried = 0
    for src in callers(sept, va)[:40]:
        ins = sept.insns(src, 1)
        if not ins or ins[0].address != src or ins[0].size != 5:
            continue
        tried += 1
        m = map_code(sept, lp, src)
        if m and m["rva"] is not None:
            lb = lp.read(lp.base + m["rva"], 5)
            if lb[0] in (0xE8, 0xE9):
                t = lp.base + m["rva"] + 5 + struct.unpack_from("<i", lb, 1)[0]
                votes[t - lp.base] = votes.get(t - lp.base, 0) + 1
        if tried >= tries:
            break
    if not votes:
        return {"rva": None, "how": f"callers: none mapped ({tried} tried)"}
    best = max(votes, key=votes.get)
    agree = votes[best] == sum(votes.values())
    return {
        "rva": best if agree else None,
        "how": f"via {votes[best]}/{sum(votes.values())} callers" + ("" if agree else f" DISAGREE {votes}"),
    }


def is_code(sept: Image, va: int) -> bool:
    return sept.in_text(va)


def map_addr(sept: Image, lp: Image, va: int) -> dict:
    if is_code(sept, va):
        r = map_code(sept, lp, va)
        if r and r["rva"] is not None:
            return r
        c = map_via_callers(sept, lp, va)
        if c["rva"] is not None:
            return c
        d = map_data(sept, lp, va)  # a function only reached by pointer, or a jump table
        if d["rva"] is not None:
            return d
        return {"rva": None, "how": f"{r['how'] if r else 'no code'}; {c['how']}; {d['how']}"}
    return map_data(sept, lp, va)


def scan_src(root: Path) -> list[int]:
    """September 2022 image addresses used as code in src/ (comments and strings left out)."""
    import re

    bs = chr(92)
    pat = re.compile(r"(?<![0-9A-Za-z_])0x0*([4-9A-Fa-f][0-9A-Fa-f]{5}|1[0-9A-Fa-f]{6})u?(?![0-9A-Za-z_])")
    strpat = re.compile('"(' + bs + bs + '.|[^"' + bs + bs + '])*"')
    found = set()
    for p in sorted(root.joinpath("src").rglob("*")):
        if p.suffix not in (".cpp", ".h") or "generated" in p.parts:
            continue
        txt = re.sub(r"/\*.*?\*/", "", p.read_text(encoding="utf-8", errors="replace"), flags=re.S)
        for ln in txt.splitlines():
            for m in pat.finditer(strpat.sub('""', ln.split("//")[0])):
                v = int(m.group(1), 16)
                if 0x401000 <= v < 0x1F7A000:
                    found.add(v)
    return sorted(found)


def site_ends(root: Path, lp: Image) -> dict[int, int]:
    """{2022 address just past a site's bytes: the same in Learn & Play at the preferred base}. A hook's resume address
    is often exactly that, and the code after a site can change while the site's bytes stay the same."""
    import sitecheck  # noqa: PLC0415 (tools/ is on the path when run from tools/)

    lp_doc = sitetable.load_lp(root / "sites.json")
    if lp_doc is None:
        return {}
    pe = pefile.PE(str(SEPT), fast_load=True)
    text, text_va = text_section(pe)
    _, sites = sitecheck.load(root / "sites.json")
    rows = {r["id"]: r for r in lp_doc["sites"]}
    out = {}
    for s in sites:
        r = rows.get(s.id)
        ok, _msg, va, _tgt = sitecheck.check_site(text, text_va, s)
        if not ok or not r or not r["pattern"]:
            continue
        toks = r["pattern"].split()
        data = bytes(0 if t == "??" else int(t, 16) for t in toks)
        hits = search(lp, data, bytes(0 if t == "??" else 255 for t in toks), limit=2)
        if len(hits) == 1:
            n = len(s.expect)
            out[va + n] = hits[0] + int(r["offset"]) + n - lp.base + 0x400000
    return out


def emit(root: Path, sept: Image, lp: Image, out: Path | None = None) -> int:
    """addrmap_lp.json (or `out`): every address scan_src finds, plus the `manual` entries kept from the last run."""
    path = root / "addrmap_lp.json"
    old = json.loads(path.read_text(encoding="utf-8")) if path.exists() else {}
    manual = old.get("manual", {})
    skip = set(old.get("not_addresses", []))
    pref = 0x400000
    mapped, missing = {}, []
    ends = site_ends(root, lp)
    for va in scan_src(root):
        key = f"{va:08X}"
        if key in manual or key in skip:
            continue
        r = map_addr(sept, lp, va)
        if r["rva"] is None and va in ends:
            r = {"rva": ends[va] - pref}
        if r["rva"] is None:
            missing.append(key)
        else:
            mapped[key] = f"{pref + r['rva']:08X}"
    doc = {
        "note": "tools/lp_addrmap.py --emit: September 2022 address -> Learn & Play address at the preferred base "
        "0x400000. `manual` entries are kept as they are; `not_addresses` are constants that only look like "
        "addresses.",
        "map": dict(sorted(mapped.items())),
        "manual": dict(sorted(manual.items())),
        "not_addresses": sorted(skip),
        "missing": missing,
    }
    (out or path).write_text(json.dumps(doc, indent=1) + chr(10), encoding="utf-8", newline=chr(10))
    print(f"addrmap_lp.json: {len(mapped)} mapped, {len(manual)} manual, {len(missing)} missing: {' '.join(missing)}")
    return 0


def main(argv: list[str]) -> int:
    if "--emit" in argv:
        out = Path(argv[argv.index("--out") + 1]) if "--out" in argv else None
        return emit(Path(__file__).resolve().parents[1], Image(SEPT), Image(LP), out)
    out = Path(argv[argv.index("--out") + 1]) if "--out" in argv else None
    if "--file" in argv:
        addrs = [int(t, 16) for t in Path(argv[argv.index("--file") + 1]).read_text().split()]
    else:
        addrs = [int(a, 16) for a in argv if not a.startswith("--")]
    sept, lp = Image(SEPT), Image(LP)
    result = {}
    for va in addrs:
        r = map_addr(sept, lp, va)
        result[f"{va:08X}"] = r
        rva = f"{r['rva']:08X}" if r["rva"] is not None else "--------"
        print(f"{va:08X} -> {rva}  {r['how']}")
    if out:
        out.write_text(json.dumps(result, indent=1) + "\n", encoding="utf-8")
    ok = sum(r["rva"] is not None for r in result.values())
    print(f"{ok}/{len(result)} mapped")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
