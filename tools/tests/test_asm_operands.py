"""Regression: an MSVC inline-asm operand named like a register is the register, not the C variable.
`push gs` in Rsxr_String7Pluck pushed the GS segment selector (0x2B) as the GuitarStrings argument and crashed
the native chord pluck (crash-59ad3c.md). Flag segment-register names used as asm operands."""

import pathlib
import re

SRC = pathlib.Path(__file__).resolve().parents[2] / "src"
SEG = re.compile(r"^\s*(?:__asm\s*)?(?:push|pop|mov|lea|cmp|test|add|sub|call)\b[^;/]*\b(gs|fs|es|ds|cs|ss)\b", re.I)


def test_no_segment_register_operands_in_inline_asm():
    bad = []
    for f in SRC.rglob("*.cpp"):
        in_asm = False
        for n, line in enumerate(f.read_text(encoding="utf-8", errors="replace").splitlines(), 1):
            code = line.split("//")[0]
            if "__asm" in code:
                in_asm = True
            if (
                in_asm
                and SEG.match(code)
                and "fs:" not in code.lower()
                and "ptr" not in code.lower().split(",")[0] + "x"
            ):
                bad.append(f"{f.name}:{n}: {line.strip()}")
            if in_asm and "}" in code and "__asm" not in code:
                in_asm = False
    assert not bad, bad


# An image address written into inline asm or a MASM file is never translated: on Learn & Play (ASLR, moved code) it
# calls or reads the September 2022 address (ModelReady's `mov edx, 411130h` faulted at 0x411130 there). Inline asm
# reads such an address from an RSXR_GAME_VAR instead.
HEX = re.compile(r"\b(?:0x([0-9A-Fa-f]+)|([0-9][0-9A-Fa-f]*)h)\b")
IMAGE = range(0x401000, 0x1A00000)


def _image_constants(code: str) -> list[int]:
    return [v for m in HEX.finditer(code) if (v := int(m.group(1) or m.group(2), 16)) in IMAGE]


def test_no_image_address_in_asm():
    bad = []
    for f in list(SRC.rglob("*.cpp")) + list(SRC.rglob("*.h")):
        in_asm = False
        for n, line in enumerate(f.read_text(encoding="utf-8", errors="replace").splitlines(), 1):
            code = line.split("//")[0]
            if "__asm" in code:
                in_asm = True
            if in_asm and _image_constants(code):
                bad.append(f"{f.name}:{n}: {line.strip()}")
            if in_asm and "}" in code and "__asm" not in code:
                in_asm = False
    for f in SRC.rglob("*.asm"):
        for n, line in enumerate(f.read_text(encoding="utf-8", errors="replace").splitlines(), 1):
            if _image_constants(line.split(";")[0]):
                bad.append(f"{f.name}:{n}: {line.strip()}")
    assert not bad, bad
