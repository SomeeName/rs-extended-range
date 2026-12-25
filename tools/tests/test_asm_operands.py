"""Regression: an MSVC inline-asm operand named like a register is the register, not the C variable.
`push gs` in Rsxr_String7Pluck pushed the GS segment selector (0x2B) as the GuitarStrings argument and crashed
the native chord pluck. Flag segment-register names used as asm operands."""

import pathlib
import re

import pytest

SRC = pathlib.Path(__file__).resolve().parents[2] / "src"
SEG = re.compile(r"^\s*(?:push|pop|mov|lea|cmp|test|add|sub|call)\b[^;/]*\b(gs|fs|es|ds|cs|ss)\b", re.I)


def _asm_code(text: str):
    """(line number, instruction) of the inline asm in a C++ file. A macro's lines count as one line."""
    joined = text.replace("\\\n", "\0")
    in_block, n = False, 1
    for line in joined.split("\n"):
        first, *rest = line.replace("\0", " ").split("//")[0].split("__asm")
        if in_block:
            yield n, first
            in_block = "}" not in first
        for code in rest:
            yield n, code.strip().removeprefix("{")
            in_block = "}" not in code and (code.lstrip().startswith("{") or not code.strip())
        n += 1 + line.count("\0")


def _segment_operands(text: str) -> list[str]:
    return [
        f"{n}: {code.strip()}"
        for n, code in _asm_code(text)
        if SEG.match(code) and "fs:" not in code.lower() and "ptr" not in code.lower().split(",")[0]
    ]


def _sources():
    for pattern in ("*.cpp", "*.h"):
        for path in SRC.rglob(pattern):
            yield path, path.read_text(encoding="utf-8", errors="replace")


def test_no_segment_register_operands_in_inline_asm():
    bad = [f"{path.name}:{row}" for path, text in _sources() for row in _segment_operands(text)]
    assert not bad, bad


@pytest.mark.parametrize(
    "text",
    [
        "__asm {\n    push gs\n}",
        "__asm push gs",
        "__asm { push gs",
        "if (x) __asm { mov eax, es }",
        "__asm\n{\npush gs\n}",
        "__asm push eax __asm mov ecx, \\\n    es __asm nop",
    ],
)
def test_segment_register_operand_is_found_in_every_asm_form(text):
    assert len(_segment_operands(text)) == 1


def test_code_outside_asm_and_fs_accesses_are_allowed():
    assert not _segment_operands("push(gs);\n__asm {\n    mov eax, fs:[0]\n}\nadd(gs);\n__asm { nop }\nadd(gs);")


# An image address written into inline asm or a MASM file is never translated: on Learn & Play (ASLR, moved code) it
# calls or reads the September 2022 address (ModelReady's `mov edx, 411130h` faulted at 0x411130 there). Inline asm
# reads such an address from an RSXR_GAME_VAR instead.
HEX = re.compile(r"\b(?:0x([0-9A-Fa-f]+)|([0-9][0-9A-Fa-f]*)h)\b")
IMAGE = range(0x401000, 0x1A00000)


def _image_constants(code: str) -> list[int]:
    return [v for m in HEX.finditer(code) if (v := int(m.group(1) or m.group(2), 16)) in IMAGE]


def test_no_image_address_in_asm():
    bad = [
        f"{path.name}:{n}: {code.strip()}"
        for path, text in _sources()
        for n, code in _asm_code(text)
        if _image_constants(code)
    ]
    for f in SRC.rglob("*.asm"):
        for n, line in enumerate(f.read_text(encoding="utf-8", errors="replace").splitlines(), 1):
            if _image_constants(line.split(";")[0]):
                bad.append(f"{f.name}:{n}: {line.strip()}")
    assert not bad, bad
