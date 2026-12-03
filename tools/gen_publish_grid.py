#!/usr/bin/env python3
"""Print the publication grid sites (PUBG*, PUBFA, PUBBC, PUBEDGE) and their registry lines as JSON. The registry
lines still have the form of the naked stubs these sites first used; the DLL now registers them as mid-hooks.

    uv run python tools/gen_publish_grid.py

The script writes no file. The rows are taken from the unpacked September 2022 exe and are already in sites.json;
tools/tests/test_publish_grid_sites.py checks that they still match. Each pattern masks the relative branch
operands and absolute addresses, so it does not depend on the operands that the native layout patches change.
PUBGB hooks the same exit (0x58FA25) as the FretGrid site FGRB, so FGRB is not written while the publication sites
are on.
"""

import json
from rsxrlib.pe import load_text
from rsxrlib.patterns import hexbytes

SPECS = [
    ("PUBGS", 0x5903BD, 8, 0x59044E),
    ("PUBGE1", 0x7E3488, 9, 0x7E36E8),
    ("PUBGE2", 0x7E367D, 9, 0x7E36E8),
    ("PUBGC", 0x58F8AF, 6, None),
    ("PUBGO", 0x58FCF6, 6, None),
    ("PUBGB", 0x58FA25, 5, None),
    ("PUBGA", 0x594530, 6, None),
    ("PUBGF", 0x58CF90, 5, None),
    ("PUBFA", 0x58CDC0, 6, None),
    ("PUBBC", 0x58C7DC, 6, None),
    ("PUBEDGE", 0x7E72D0, 13, None),
]


def guard_target(md, raw: bytes, va: int, target: int) -> dict:
    """The site's `target` field: the displaced JAE (rel8 or rel32, not necessarily the last instruction: PUBGE2's
    `jae rel8` is followed by a displaced `cmp byte [esi+8],0`). Asserts it branches to the expected target."""
    import capstone

    for i in md.disasm(raw, va):
        if i.mnemonic == "jae":
            off = i.address - va
            assert i.operands[0].type == capstone.x86.X86_OP_IMM and i.operands[0].imm == target, (hex(va), i.op_str)
            return {"rel_at": off + i.imm_offset, "rel_size": i.imm_size, "insn_end": off + i.size}
    raise AssertionError(f"no jae in the displaced bytes at {va:#x}")


def manifest():
    text, base = load_text()
    sites = []
    registry = []
    for name, va, length, target in SPECS:
        raw = text[va - base : va - base + length]
        # Include24+ context bytes; mask any instruction-relative operands and absolute pointers.
        pattern = bytearray(text[va - base : va - base + 32])
        tokens = [f"{v:02X}" for v in pattern]
        import capstone

        md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
        md.detail = True
        for i in md.disasm(bytes(pattern), va):
            if i.group(capstone.CS_GRP_JUMP) or i.group(capstone.CS_GRP_CALL):
                for k in range(i.address - va + i.imm_offset, i.address - va + i.imm_offset + i.imm_size):
                    tokens[k] = "??"
            for op in i.operands:
                if op.type == capstone.x86.X86_OP_MEM and op.mem.base == 0 and i.disp_size == 4:
                    for k in range(i.address - va + i.disp_offset, i.address - va + i.disp_offset + 4):
                        tokens[k] = "??"
        site = {
            "id": name,
            "kind": "jmp",
            "length": length,
            "pattern": " ".join(tokens),
            "offset": "0x0",
            "expect": hexbytes(raw),
            "publish": "native",
            "note": f"0x{va:X} publication grid exact port",
        }
        if target:
            site["target"] = guard_target(md, raw, va, target)
        sites.append(site)
        registry.append(
            f'{{ "{name}", Rsxr_Stub_{name}, &g_rsxr_resume_{name}, '
            + (f"&g_rsxr_target_{name}" if target else "nullptr")
            + ", kRsxrPublish },"
        )
    return {
        "sites": sites,
        "registry": registry,
        "replace_registry": "FGRB is disabled while publication ports on; PUBGB shares58FA25",
    }


if __name__ == "__main__":
    print(json.dumps(manifest(), indent=2))
