r"""The Learn & Play overlay of the generated function copies (RsxrFnSpec, platform/fncopy.h) -> fncopy_lp.json.

    uv run python tools/gen_lp_fncopy.py

For every RsxrFnSpec row in the generated spec headers: the function's Learn & Play address (lp_addrmap.py), a check
that its bytes are the 2022 bytes apart from image addresses and branch fields, a check that every edit's expected
bytes sit at the same offset, the offsets of the image-address fields (`relocs`), and the FNV-1a hash of the bytes
with those fields at the preferred base 0x400000. At run time (Learn & Play) RsxrFn_Build compares the live bytes
with that hash after taking the load offset off the `relocs` fields. A copy that fails a check is left out: it does
not build in Learn & Play, and its feature stays off.
"""

from __future__ import annotations

import json
import re
import struct
import sys
from pathlib import Path

import lp_addrmap as am
from rsxrlib.patterns import hexbytes

ROOT = Path(__file__).resolve().parents[1]
HEADERS = [
    "src/features/strings/fncopy_specs.generated.h",
    "src/features/publish/publish_specs.generated.h",
    "src/features/tuner/tuner8_specs.generated.h",
]
SPEC = re.compile(r'\{"(\w+)", 0x([0-9A-F]+)u, 0x([0-9A-F]+)u, 0x([0-9A-F]+)u, (\d+), (\w+), (\d+), (\w+), (\d+)\}')
EDIT = re.compile(r'\{0x([0-9A-F]+), (\d+), "([0-9A-F ]*)"')
PREF = 0x400000


def fnv(data: bytes) -> int:
    h = 0x811C9DC5
    for b in data:
        h = ((h ^ b) * 0x01000193) & 0xFFFFFFFF
    return h


def fields(img: am.Image, va: int, n: int) -> tuple[list[int], list[int]]:
    """(image-address field offsets, rel32 field offsets) of the function at va..va+n, decoded from va."""
    absf, relf = [], []
    for i in img.insns(va, n):
        if i.address >= va + n:
            break
        for k, v in img.abs_fields(i):
            (absf if v is not None else relf).append(i.address + k - va)
    return absf, relf


def edits_of(text: str, name: str) -> list[tuple[int, int, bytes]]:
    m = re.search(r"static const RsxrFnEdit " + name + r"\[\] = \{(.*?)\n\};", text, re.S)
    if not m:
        return []
    return [(int(o, 16), int(n), bytes.fromhex(e)) for o, n, e in EDIT.findall(m.group(1))]


def main(argv: list[str]) -> int:
    sept, lp = am.Image(am.SEPT), am.Image(am.LP)
    rows, dropped = [], []
    for h in HEADERS:
        text = (ROOT / h).read_text(encoding="utf-8")
        for sid, va, ln, _fnv, entry, ename, _ne, _rname, _nr in SPEC.findall(text):
            va, ln = int(va, 16), int(ln, 16)
            m = am.map_addr(sept, lp, va)
            if m["rva"] is None:
                dropped.append(f"{sid} (not found)")
                continue
            lva = lp.base + m["rva"]
            sa, sr = fields(sept, va, ln)
            la, lr = fields(lp, lva, ln)
            if sa != la or sr != lr:
                dropped.append(f"{sid} (instructions differ)")
                continue
            sb, lb = bytearray(sept.read(va, ln)), bytearray(lp.read(lva, ln))
            for off in sa + sr:
                sb[off : off + 4] = lb[off : off + 4] = b"\0\0\0\0"
            if sb != lb:
                dropped.append(f"{sid} (bytes differ)")
                continue
            # A value the same in both builds is a constant (a bit mask in the image's range), not an address.
            la = [o for o in la if sept.read(va + o, 4) != lp.read(lva + o, 4)]
            norm = bytearray(lp.read(lva, ln))
            for off in la:
                v = struct.unpack_from("<I", norm, off)[0]
                struct.pack_into("<I", norm, off, v - lp.base + PREF)
            # An edit whose bytes hold an address or a branch: its Learn & Play bytes (at the preferred base).
            edits, bad = [], []
            for o, n, e in edits_of(text, ename):
                lpe = bytes(norm[o : o + n])
                if lpe == e:
                    continue
                if not any(o <= f < o + n or f < o < f + 4 for f in la + lr):
                    bad.append(o)  # differs without an address in it: the code changed
                edits.append({"off": o, "expect": hexbytes(lpe)})
            if bad:
                dropped.append(f"{sid} (edit bytes at {', '.join(hex(o) for o in bad)})")
                continue
            # The rel32 branches out of the function, in the order of the 2022 rels: their Learn & Play targets.
            rm = re.search(r"static const RsxrFnRel " + _rname + r"\[\] = \{(.*?)" + chr(10) + r"\};", text, re.S)
            rels = []
            for o in re.findall(r"\{0x([0-9A-F]+), 0x", rm.group(1)) if rm else []:
                o = int(o, 16)
                rel = struct.unpack_from("<i", lp.read(lva + o, 4))[0]
                rels.append(f"{lva + o + 4 + rel - lp.base + PREF:08X}")
            rows.append(
                {
                    "id": sid,
                    "va": f"{lva - lp.base + PREF:08X}",
                    "fnv": f"{fnv(norm):08X}",
                    "relocs": la,
                    "edits": edits,
                    "rels": rels,
                }
            )
    doc = {
        "note": "Generated by tools/gen_lp_fncopy.py from the generated spec headers and both unpacked images - "
        "do not edit.",
        "specs": rows,
        "dropped": dropped,
    }
    out = Path(argv[argv.index("--out") + 1]) if "--out" in argv else ROOT / "fncopy_lp.json"
    out.write_text(json.dumps(doc, indent=1) + chr(10), encoding="utf-8", newline=chr(10))
    print(f"fncopy_lp.json: {len(rows)} copies, {len(dropped)} dropped: {', '.join(dropped)}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
