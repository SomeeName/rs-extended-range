"""The hook table rows of src/features/*/registration.cpp, read from the C++ source, so that the emulator tests build
each hook the way the DLL does and need no list of their own.

Only what those files use is expanded: the function-like macros and generated rows around the tables.
test_hook_rows.py compares the result with the rows from the real preprocessor."""

from __future__ import annotations

import re
from dataclasses import dataclass
from functools import lru_cache
from pathlib import Path

SRC = Path(__file__).resolve().parents[2] / "src"
MODES = ("Full", "Light", "Sse")  # RsxrMid::Mode, by value
OPEN, CLOSE = "({", ")}"


@dataclass(frozen=True)
class HookRow:
    sid: str
    callback: str | None = None  # the after callback of a Wrap row
    before: str | None = None  # only a Wrap row has one
    mode: int = 0  # index into MODES
    after: bool = False  # After placement
    wrap: tuple[int, int, int] | None = None  # stack argument dwords, bytes the callee pops, scratch bytes
    ref: str | None = None  # the variable of a Rsxr_Ref row


def split_args(text: str) -> list[str]:
    """`text` split at its top-level commas; empty parts are dropped."""
    parts, depth, start = [], 0, 0
    for i, char in enumerate(text + ","):
        depth += (char in OPEN) - (char in CLOSE)
        if char == "," and not depth:
            parts.append(text[start:i].strip())
            start = i + 1
    return [part for part in parts if part]


def _define(line: str) -> tuple[str, tuple[list[str], str]] | None:
    match = re.match(r"\s*#\s*define\s+(\w+)\(([^)]*)\)(.*)", line)
    return (match[1], ([p.strip() for p in match[2].split(",")], match[3].strip())) if match else None


def _substitute(params: list[str], body: str, args: list[str]) -> str:
    values = dict(zip(params, args))
    names = "|".join(params)
    body = re.sub(rf"(?<!#)#\s*({names})\b", lambda m: f'"{values[m[1]]}"', body)
    body = re.sub(rf"\b({names})\b|(?<=##)({names})\b", lambda m: values[m[1] or m[2]], body)
    return re.sub(r"\s*##\s*", "", body)


def _expand(text: str, macros: dict) -> str:
    while macros:
        call = re.compile(rf"\b({'|'.join(macros)})\(([^()]*)\)")
        new = call.sub(lambda m: _substitute(*macros[m[1]], split_args(m[2])), text)
        if new == text:
            break
        text = new
    return text


def preprocess(path: Path, src: Path = SRC, macros: dict | None = None) -> str:
    """The file without comments, its function-like macros expanded and its generated includes inserted."""
    macros = {} if macros is None else macros
    source = re.sub(r"//[^\n]*|/\*.*?\*/", "", path.read_text(encoding="utf-8"), flags=re.S).replace("\\\n", " ")
    out, block = [], []
    for line in [*source.splitlines(), "#"]:
        if not line.lstrip().startswith("#"):
            block.append(line)
            continue
        out.append(_expand("\n".join(block), macros))
        block = []
        if define := _define(line):
            macros[define[0]] = define[1]
        elif undef := re.match(r"\s*#\s*undef\s+(\w+)", line):
            macros.pop(undef[1], None)
        elif include := re.match(r'\s*#\s*include\s+"([^"]+\.generated\.\w+)"', line):
            out.append(preprocess(src / include[1], src, macros))
    return "\n".join(out)


def table_rows(source: str) -> list[str]:
    """The rows of every RsxrHook array in preprocessed source."""
    arrays = re.findall(r"\bconst(?:expr)? RsxrHook \w+\[\]\s*=\s*\{(.*?)\};", source, re.S)
    return [row for array in arrays for row in split_args(array)]


@lru_cache(maxsize=1)
def _frames() -> dict[str, str]:
    """The named wrap frames of the features' hooks.h: name -> initializer."""
    frame = re.compile(r"inline constexpr RsxrMid::Wrap (\w+)(\{[^}]*\});")
    return {
        name: init
        for header in sorted((SRC / "features").glob("*/hooks.h"))
        for name, init in frame.findall(header.read_text(encoding="utf-8"))
    }


def _frame(token: str) -> tuple[int, int, int]:
    match = re.fullmatch(
        r"\{\s*(\d+)(?:,\s*RsxrMid::Conv::(Stdcall|Cdecl)(?:,\s*(\d+))?)?\s*\}", _frames().get(token, token)
    )
    assert match, f"unrecognised wrap frame: {token}"
    return int(match[1]), 0 if match[2] == "Cdecl" else 4 * int(match[1]), int(match[3] or 0)


def _name(args: list[str], index: int) -> str | None:
    """The function or variable argument `index` points at; None when it is left out or nullptr."""
    token = args[index] if index < len(args) else "nullptr"
    match = re.fullmatch(r"(?:reinterpret_cast<void\*>\()?&(\w+)\)?|nullptr", token)
    assert match, f"unrecognised argument: {token}"
    return match[1]


def parse_row(text: str) -> HookRow:
    head = re.match(r"(\w+)\(", text)
    assert head, f"unrecognised hook row: {text}"
    depth = 0
    for end, char in enumerate(text):
        depth += (char in OPEN) - (char in CLOSE)
        if char == ")" and not depth:
            break
    args, modifiers = split_args(text[head.end() : end]), re.findall(r"\.(\w+)\(([^)]*)\)", text[end + 1 :])
    kind = head[1]
    if kind == "Rsxr_WrapRow":
        inner = parse_row(args[0])
        callbacks = dict(before=_name(args, 2), callback=_name(args, 3), wrap=_frame(args[1]))
        sid, modes = inner.sid, args[4:]
    else:
        assert kind in ("Rsxr_Site", "Rsxr_Mid", "Rsxr_Stub", "Rsxr_Ref", "NgHook"), f"unrecognised hook row: {text}"
        sid = "".join(re.findall(r'"(\w+)"', args[0]))
        callbacks = {
            "Rsxr_Mid": lambda: dict(callback=_name(args, 1)),
            "NgHook": lambda: dict(callback=_name(args, 4)),
            "Rsxr_Ref": lambda: dict(ref=_name(args, 1)),
        }.get(kind, dict)()
        modes = args[5:] if kind == "NgHook" else []
    assert sid, f"hook row without a site id: {text}"
    modes += [arg or f"RsxrMid::Mode::{name}" for name, arg in modifiers if name in ("InMode", "Light", "Sse")]
    mode = MODES.index(modes[-1].removeprefix("RsxrMid::Mode::")) if modes else 0
    return HookRow(sid, mode=mode, after=("After", "") in modifiers, **callbacks)


def read_rows(src: Path = SRC) -> dict[str, HookRow]:
    """Site id -> its row, over every feature's registration.cpp."""
    rows = {}
    for path in sorted((src / "features").glob("*/registration.cpp")):
        for row in map(parse_row, table_rows(preprocess(path, src))):
            assert row.sid not in rows, f"{row.sid} is registered twice"
            rows[row.sid] = row
    assert rows, "no hook rows found"
    return rows
