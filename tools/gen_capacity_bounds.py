#!/usr/bin/env python3
"""Writes the values that follow the string capacity into the hand-written byte patches of sites.json.

A "bytes" site with "layout": {"<offset>": "<name>"} writes such values: the string capacity as a loop end, guard or
count that the stock game has as 6, or an offset in the enlarged chord records T8 and C8 (src/features/nslot/nslot.h).
Each value is an instruction's immediate or displacement that starts at <offset> in "write", or a one-byte data write.
A name is one of rsxrlib.layout.values() and may add a constant ("C8.mask+24"). This tool computes each value for
kStringCapacity (src/model/slots.h), so the patches never hold a hand-written 8 or 0x948.

    uv run python tools/gen_capacity_bounds.py           # check: exit 1 and list the sites that differ
    uv run python tools/gen_capacity_bounds.py --write   # rewrite "write" in sites.json (then tools/gen_lp_sites.py)
"""

from __future__ import annotations

import json
import re
import sys
from pathlib import Path

import capstone

from rsxrlib.capacity import CAPACITY
from rsxrlib.layout import values

ROOT = Path(__file__).resolve().parents[1]
MD = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
MD.detail = True


def site_files() -> list[Path]:
    return [ROOT / "sites.json", *sorted((ROOT / "src" / "features").glob("*/sites.json"))]


def immediate(write: bytes, at: int) -> tuple[int, int]:
    """(offset, size) of the value that starts at `at` in `write`: a one-byte write is a data byte, otherwise an
    instruction's immediate or displacement must start there (SystemExit if none does)."""
    if len(write) == 1 and at == 0:
        return 0, 1
    for insn in MD.disasm(write, 0):
        for off, size in ((insn.imm_offset, insn.imm_size), (insn.disp_offset, insn.disp_size)):
            if size and insn.address + off == at:
                return at, size
    raise SystemExit(f"no immediate or displacement starts at byte {at} of {write.hex(' ').upper()}")


def value_of(name: str, table: dict[str, int]) -> int:
    base, _, extra = name.partition("+")
    if base not in table:
        raise SystemExit(f"unknown layout name {base!r} (rsxrlib.layout.values)")
    return table[base] + (int(extra, 0) if extra else 0)


def with_layout(write: bytes, layout: dict[str, str], capacity: int = CAPACITY) -> bytes:
    """`write` with every value of `layout` computed for `capacity`."""
    table = values(capacity)
    out = bytearray(write)
    for at, name in layout.items():
        off, size = immediate(write, int(at))
        v = value_of(name, table)
        if not -(1 << (8 * size - 1)) <= v < 1 << (8 * size - 1):
            raise SystemExit(f"{name} = {v:#x} does not fit a signed {size}-byte field")
        out[off : off + size] = v.to_bytes(size, "little", signed=True)
    return bytes(out)


def layout_sites(path: Path) -> list[dict]:
    return [s for s in json.loads(path.read_text(encoding="utf-8"))["sites"] if "layout" in s]


def stale(path: Path) -> list[tuple[str, str, str]]:
    """(id, write now, write for the capacity) of every site with a "layout" in `path` that differs."""
    out = []
    for s in layout_sites(path):
        now = bytes.fromhex(s["write"])
        want = with_layout(now, s["layout"])
        if want != now:
            out.append((s["id"], s["write"], want.hex().upper()))
    return out


def rewrite(path: Path, changes: list[tuple[str, str, str]]) -> None:
    """Replaces only the "write" value of each changed site, so the file keeps its layout."""
    text = path.read_text(encoding="utf-8")
    for sid, old, new in changes:
        block = re.compile(rf'("id": "{re.escape(sid)}",.*?"write": "){re.escape(old)}(")', re.S)
        text, n = block.subn(rf"\g<1>{new}\g<2>", text, count=1)
        if n != 1:
            raise SystemExit(f"{path.name}: could not rewrite {sid}")
    path.write_text(text, encoding="utf-8", newline="\n")


def main(argv: list[str]) -> int:
    write = "--write" in argv
    total = 0
    for path in site_files():
        changes = stale(path)
        total += len(changes)
        for sid, old, new in changes:
            print(f"{path.relative_to(ROOT)}\t{sid}\t{old} -> {new}")
        if write and changes:
            rewrite(path, changes)
    if total and not write:
        print(f"{total} site(s) not written for capacity {CAPACITY}: run with --write, then tools/gen_lp_sites.py")
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
