"""Relocate pitch readers, expanding stack arrays without changing their x87 code.

Run: uv run --with keystone-engine python tools/gen_publish_pitch.py
Only reads original/Rocksmith2014.unpacked.exe. The header keeps no stock code, only pieces (ranges of the stock
function or of our own bytes, tools/rsxrlib/codecopy.py); the DLL checks the live function against the stock hash and
builds each copy from it.
"""

from pathlib import Path
import re
import struct
import capstone
from keystone import Ks, KS_ARCH_X86, KS_MODE_32
import gen_fncopy as fc
from rsxrlib import codecopy as cc
from rsxrlib.capacity import CAPACITY
from rsxrlib.pe import load_text

REPO = Path(__file__).resolve().parents[1]
OUT = REPO / "src/features/publish/publish_pitch.generated.h"
FNS = [("PUBNL", 0x4E6E90, 0x4E7B2F, 9), ("PUBAN", 0x875430, 0x8755B6, 6), ("PUBAC", 0x8755C0, 0x8756F7, 6)]
# Targets of the synthetic calls SYN + i: the expected pitch over the tail (a light call entry hooks_pitch.cpp builds
# at run time, marked kTailPitchCall) and two call-in entries (hooks_callin.cpp, PitchRel::callin).
SYMS = [
    "kTailPitchCall",
    "0, &g_rsxr_callin_PubChordTail",
    "0, &g_rsxr_callin_ReverseTail",
]
SYN = 0x70000000

# The pitch detector tail (features/pitch/pitch.h rsxrp::kDet*, the same formulas): int16 tuning[capacity] and
# openMidi[capacity] after the stock 13B8h bytes, then the active string count. Stock: tuning[6] +1340h, openMidi[6]
# +134Ch.
STOCK_DET_TUNING, STOCK_DET_OPEN = 0x1340, 0x134C
DET_TUNING = 0x13B8
DET_OPEN = DET_TUNING + 2 * CAPACITY
DET_COUNT = DET_OPEN + 2 * CAPACITY
# The relocated stack frames below (the moved array displacements, the frame sizes) and the extra rows that score
# strings 7 and 8 are written for eight strings. Another capacity needs them laid out again.
assert CAPACITY == 8, "gen_publish_pitch: the PUBNL / PUBAN / PUBAC frames are laid out for capacity 8"


def swap(op, old, new):
    """Replace an operand text that must be there (a moved operand would otherwise stay stock silently)."""
    assert old in op, (op, old)
    return op.replace(old, new)


# The addresses each rewrite_* names: every one must be an instruction start of its function, or the rewrite
# would silently never apply.
REWRITE_VAS = {
    "PUBNL": {0x4E6E93, 0x4E6F20, 0x4E6F39, 0x4E6FE2, 0x4E75D5, 0x4E764D},
    "PUBAN": {0x8754A1, 0x875504, 0x8754AA, 0x875513, 0x875545, 0x87556B},
    "PUBAC": {0x8755C3, 0x875630, 0x875654, 0x8756BE, 0x8756C8, 0x8756D5},
}


def rewrite_pubnl(i, op, rows):
    """PUBNL: the string arrays move and gain two slots; extra rows (appended to `rows`) score strings 7 and 8."""
    a = i.address
    if a == 0x4E6E93:
        op = "esp, 0xb00"
    # Arrays alone move. The six-element -5Ch harmonics fallback is NOT a string array.
    if "[ebp" in op and i.disp_size:
        d = i.disp
        new = None
        if -0x44 <= d <= -0x30:
            new = d - 0xA5C
        if -0x2C <= d <= -0x18:
            new = d - 0xA94
        if -0xA70 <= d <= -0xA5C:
            new = d - 0x70
        if new is not None:
            op = replace_disp(op, d, new)
    if a == 0x4E6F20:
        op = swap(op, f"{STOCK_DET_OPEN:#x}", f"{DET_OPEN:#x}")
    if a == 0x4E6F39:
        op = f"eax, dword ptr [edi + {DET_COUNT:#x}]"
    if a == 0x4E6FE2:
        rows += [
            "mov dword ptr [ebp-0xac8], 0",
            "mov dword ptr [ebp-0xac4], 0",
            "mov dword ptr [ebp-0xaa8], -1",
            "mov dword ptr [ebp-0xaa4], -1",
        ]
    if a == 0x4E75D5:
        rows += [
            "cmp dword ptr [ebp-0xaa8], 0",
            "jle score7done",
            "add eax, edi",
            "score7done:",
            "cmp dword ptr [ebp-0xaa4], 0",
            "jle score8done",
            "add eax, edi",
            "score8done:",
        ]
    if a == 0x4E764D:
        rows += [
            "cmp dword ptr [ebp-0xaa8], edi",
            "jle result7done",
            "inc esi",
            "result7done:",
            "cmp dword ptr [ebp-0xaa4], edi",
            "jle result8done",
            "inc esi",
            "result8done:",
        ]
    return op


def rewrite_puban(i, op):
    a = i.address
    if a in (0x8754A1, 0x875504):
        op = swap(op, f"{STOCK_DET_TUNING:#x}", f"{DET_TUNING:#x}")
    if a == 0x8754AA:
        op = hex(SYN)
    if a == 0x875513:
        op = hex(SYN + 2)
    if a == 0x875545:
        op = swap(op, f"{STOCK_DET_OPEN:#x}", f"{DET_OPEN:#x}")
    if a == 0x87556B:
        op = f"edx, dword ptr [esi + {DET_COUNT:#x}]"
    return op


def rewrite_pubac(i, op, rows):
    a = i.address
    if a == 0x8755C3:
        op = "esp, 0xb4"
    if "[ebp" in op and i.disp_size:
        d = i.disp
        if d == -0x34:
            op = replace_disp(op, d, -0x94)
        if d == -0x1C:
            op = replace_disp(op, d, -0x74)
    if a == 0x875630:
        rows += ["call " + hex(SYN + 1)]  # fills input slots6/7, preserves all registers
    if a == 0x875654:
        op = f"eax, {4 * CAPACITY:#x}"  # loop end over int32[capacity] (stock 18h)
    if a in (0x8756BE, 0x8756C8):
        op = swap(op, f"{STOCK_DET_OPEN:#x}", f"{DET_OPEN:#x}")
    if a == 0x8756D5:
        op = f"eax, dword ptr [esi + {DET_COUNT:#x}]"
    return op


def external_rels(md, code):
    """(offset, target) of every rel32 branch out of the assembled code (synthetic or game targets)."""
    rels = []
    for i in md.disasm(code, 0):
        if (i.group(capstone.CS_GRP_JUMP) or i.group(capstone.CS_GRP_CALL)) and i.operands[
            0
        ].type == capstone.x86.X86_OP_IMM:
            target = i.operands[0].imm & 0xFFFFFFFF
            if target >= len(code):
                assert i.imm_size == 4
                rels.append((i.address + i.imm_offset, target))
    return rels


def assemble(fn):
    ident, start, end, entry = fn
    text, base = load_text()
    stock = text[start - base : end - base]
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
    md.detail = True
    insns = list(md.disasm(stock, start))
    assert sum(i.size for i in insns) == len(stock)
    missing = REWRITE_VAS[ident] - {i.address for i in insns}
    assert not missing, f"{ident}: rewrite addresses not instruction starts: {sorted(map(hex, missing))}"
    rows, src = [], {}  # src: row index -> the stock instruction it is made from
    for i in insns:
        op = i.op_str
        rows.append(f"L{i.address:x}:")
        if ident == "PUBNL":
            op = rewrite_pubnl(i, op, rows)
        elif ident == "PUBAN":
            op = rewrite_puban(i, op)
        else:
            op = rewrite_pubac(i, op, rows)
        if i.group(capstone.CS_GRP_JUMP) or i.group(capstone.CS_GRP_CALL):
            if i.operands and i.operands[0].type == capstone.x86.X86_OP_IMM:
                target = int(op, 16) if op.startswith("0x") else i.operands[0].imm
                if start <= target < end:
                    op = f"L{target:x}"
        src[len(rows)] = i
        rows.append(i.mnemonic + " " + op)
    code, _ = Ks(KS_ARCH_X86, KS_MODE_32).asm(";\n".join(rows), addr=0)
    code = bytes(code)
    return stock, code, external_rels(md, code), units(md, rows, src, code, start)


def units(md, rows, src, code, start):
    """One cc.Unit per assembled row: keystone emits one instruction per row that is not a label."""
    out, pos = [], 0
    for k, row in enumerate(rows):
        if row.endswith(":"):
            continue
        i = next(md.disasm(code[pos : pos + 16], pos))
        s = src.get(k)
        out.append(cc.Unit(pos, i.size, s.address - start if s else None, s.size if s else 0))
        pos += i.size
    assert pos == len(code)
    return out


def replace_disp(op, old, new):
    # Capstone prints signed small stack offsets as '- 0x..'.
    needle = f"- 0x{-old:x}" if old < 0 else f"+ 0x{old:x}"
    assert needle in op, (op, old)
    return op.replace(needle, f"- 0x{-new:x}")


def render():
    out = [
        "// Generated by tools/gen_publish_pitch.py; do not edit.",
        "// No stock code: each copy is built at run time from the live stock function and these pieces",
        "// (tools/rsxrlib/codecopy.py).",
        "#pragma once",
    ]
    for ident, start, end, entry in FNS:
        stock, code, rels, us = assemble((ident, start, end, entry))
        pieces, ours = cc.split(stock, code, us)
        out += cc.render("kPitch", ident, pieces, ours)
        out += [f"static const PitchRel kPitchRel_{ident}[] = {{"]
        for off, target in rels:
            sym = SYMS[target - SYN] if SYN <= target < SYN + len(SYMS) else f"0x{target:x}"
            out.append(f"{{{off}, {sym}}},")
        out += ["};"]
    out += ["static const PitchSpec kPitchSpecs[] = {"]
    for f in FNS:
        ident, start, end, entry = f
        stock, code, rels, us = assemble(f)
        pieces, ours = cc.split(stock, code, us)
        out.append(
            f'{{"{ident}",0x{start:x},{len(stock)},0x{fc.fnv1a(stock):x},{entry},kPitchPiece_{ident},std::size(kPitchPiece_{ident}),kPitchOurs_{ident},{len(ours)},{len(code)},kPitchRel_{ident},std::size(kPitchRel_{ident})}},'
        )
    out += ["};"]
    return "\n".join(out) + "\n"


if __name__ == "__main__":
    OUT.write_text(render(), encoding="utf-8", newline="\n")
    print(OUT)
