r"""The Learn & Play overlay of the generated code copies (tuner session copies, publish pitch readers) -> code_lp.json.

    uv run python tools/gen_lp_code.py

These copies embed rewritten code (tools/gen_tuner8s.py, tools/gen_publish_pitch.py). Their headers hold no stock
code, only pieces (tools/rsxrlib/codecopy.py), so the code here is built from the September 2022 image the way the DLL
builds it from the live function. In Learn & Play the DLL builds it from the Learn & Play function, whose bytes match
the 2022 ones apart from the fields this overlay patches afterwards. For each copy: the stock
function's Learn & Play address, a check that its bytes are the 2022 bytes apart from image addresses and branch
fields, the offsets of the stock function's image-address fields (`stock_relocs`) and the FNV-1a hash of its bytes with
those fields at the preferred base 0x400000, every 4-byte image address inside the embedded code with its Learn & Play
value (`code_abs`), and the Learn & Play targets of the copy's relocations (`rels`, in order; synthetic targets stay
"0"). A copy that fails a check is left out and does not build in Learn & Play.
"""

from __future__ import annotations

import json
import re
import struct
import sys
from pathlib import Path

import gen_lp_fncopy as fl
import lp_addrmap as am
from gen_fncopy import fnv1a
from rsxrlib import codecopy as cc

ROOT = Path(__file__).resolve().parents[1]
FAMILIES = [
    # header, array prefix (<prefix>Piece_, <prefix>Ours_, <prefix>Rel_)
    ("src/features/tuner/tuner8s.generated.h", "kTu8"),
    ("src/features/publish/publish_pitch.generated.h", "kPitch"),
]
PREF = 0x400000


def array(text: str, name: str) -> str:
    m = re.search(r"static const [\w ]+ " + name + r"\[\] = \{(.*?)" + chr(10) + r"\};", text, re.S)
    return m.group(1) if m else ""


def code_abs(sept: am.Image, code: bytes) -> list[tuple[int, int]] | None:
    """(offset, 2022 value) of each 4-byte image address in the embedded code; None if it does not decode whole."""
    out, pos = [], 0
    md = sept.md
    while pos < len(code):
        ins = next(md.disasm(code[pos:], 0x10000000 + pos), None)
        if ins is None:
            if all(b == 0xCC for b in code[pos:]):
                break  # padding
            return None
        b = ins.bytes
        if b[0] in (0xE8, 0xE9) or (b[0] == 0x0F and 0x80 <= b[1] <= 0x8F):
            pos += ins.size  # a rel32 branch: the copy's relocations cover it
            continue
        for off, size in ((ins.disp_offset, ins.disp_size), (ins.imm_offset, ins.imm_size)):
            if size == 4 and off:
                v = struct.unpack_from("<I", ins.bytes, off)[0]
                if sept.in_image(v):
                    out.append((pos + off, v))
        pos += ins.size
    return out


def slots(path: Path) -> dict:
    """Import slots (the unpacked images keep the DLL pointers there): {slot VA: (dll, function)}."""
    out = {}
    for line in path.read_text(encoding="utf-8").splitlines():
        if line and not line.startswith("#"):
            va, dll, fn = line.split(chr(9))[:3]
            out[int(va, 16)] = (dll.lower(), fn)
    return out


def same_code(sept: am.Image, lp: am.Image, va: int, lva: int, n: int, sf, lf) -> bool:
    """The stock function's bytes are the same in both builds apart from image addresses and branch fields."""
    if sf != lf:
        return False
    sb, lb = bytearray(sept.read(va, n)), bytearray(lp.read(lva, n))
    for off in sf[0] + sf[1]:
        sb[off : off + 4] = lb[off : off + 4] = bytes(4)
    return sb == lb


def main(argv: list[str]) -> int:
    sept, lp = am.Image(am.SEPT), am.Image(am.LP)
    rows, dropped = [], []
    cache: dict[int, int | None] = {}

    sslots = slots(am.game_files.IMPORTS_TSV)
    lslots = {k: v for v, k in slots(am.game_files.LP_IMPORTS_TSV).items()}

    def lp_of(v: int) -> int | None:
        if v in sslots:
            t = lslots.get(sslots[v])
            return None if t is None else t - lp.base + PREF
        if v not in cache:
            r = am.map_addr(sept, lp, v)
            cache[v] = None if r["rva"] is None else PREF + r["rva"]
        return cache[v]

    for header, prefix in FAMILIES:
        text = (ROOT / header).read_text(encoding="utf-8")
        rpre = prefix + "Rel_"
        for sid, (va, stock_len, code) in cc.copies(text, prefix, sept.read).items():
            mm = am.map_addr(sept, lp, va)
            if mm["rva"] is None:
                dropped.append(f"{sid} (not found)")
                continue
            lva = lp.base + mm["rva"]
            sa, sr = fl.fields(sept, va, stock_len)
            la, lr = fl.fields(lp, lva, stock_len)
            if not same_code(sept, lp, va, lva, stock_len, (sa, sr), (la, lr)):
                dropped.append(f"{sid} (stock function differs)")
                continue
            # A value the same in both builds is a constant (a bit mask in the image's range), not an address.
            consts = {
                struct.unpack_from("<I", sept.read(va + o, 4))[0]
                for o in sa
                if sept.read(va + o, 4) == lp.read(lva + o, 4)
            }
            la = [o for o in la if lp.read(lva + o, 4) != sept.read(va + o, 4)]
            norm = bytearray(lp.read(lva, stock_len))
            for off in la:
                v = struct.unpack_from("<I", norm, off)[0]
                struct.pack_into("<I", norm, off, v - lp.base + PREF)
            # Values the stock function itself holds: the same field in Learn & Play gives the translation.
            pairs: dict[int, int] = {}
            for off in sa:
                pairs[struct.unpack_from("<I", sept.read(va + off, 4))[0]] = (
                    struct.unpack_from("<I", lp.read(lva + off, 4))[0] - lp.base + PREF
                )
            for off in sr:
                st = va + off + 4 + struct.unpack_from("<i", sept.read(va + off, 4))[0]
                lt = lva + off + 4 + struct.unpack_from("<i", lp.read(lva + off, 4))[0]
                pairs[st] = lt - lp.base + PREF

            def tr(v: int) -> int | None:
                if v in pairs:
                    return pairs[v]
                if va <= v < va + stock_len + 16:  # back into the stock function
                    return lva + (v - va) - lp.base + PREF
                return lp_of(v)

            fields = code_abs(sept, code)
            if fields is None:
                dropped.append(f"{sid} (embedded code does not decode)")
                continue
            abs_rows, bad = [], []
            for off, v in fields:
                if v in consts:
                    continue  # a constant the stock function holds too
                t = tr(v)
                (bad.append(f"{v:08X}") if t is None else abs_rows.append([off, f"{t:08X}"]))
            rels, rel_bad = [], []
            # Every row's target expression: an address, 0, kTailPitchCall or a synthetic `kTu8Sym + N`. The count
            # must stay the header's (RsxrCode_Stock refuses an overlay whose count differs).
            targets = [t.strip() for t in re.findall(r"^\s*\{\d+,\s*([^,}]+)", array(text, rpre + sid), re.M)]
            for t in targets:
                if not t.startswith("0x") or int(t, 16) >= 0x70000000 or int(t, 16) < 0x400000:
                    rels.append("0")  # a synthetic target, a call-in or the run-time tail entry
                    continue
                lt = tr(int(t, 16))
                (rel_bad.append(t) if lt is None else rels.append(f"{lt:08X}"))
            if bad or rel_bad:
                dropped.append(f"{sid} (unmapped {' '.join(bad + rel_bad)})")
                continue
            rows.append(
                {
                    "id": sid,
                    "va": f"{lva - lp.base + PREF:08X}",
                    "hash": f"{fnv1a(norm):08X}",
                    "stock_relocs": la,
                    "code_abs": abs_rows,
                    "rels": rels,
                }
            )
    doc = {"note": "Generated by tools/gen_lp_code.py - do not edit.", "copies": rows, "dropped": dropped}
    out = Path(argv[argv.index("--out") + 1]) if "--out" in argv else ROOT / "code_lp.json"
    out.write_text(json.dumps(doc, indent=1) + chr(10), encoding="utf-8", newline=chr(10))
    print(f"code_lp.json: {len(rows)} copies, {len(dropped)} dropped: {', '.join(dropped)}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
