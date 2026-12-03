"""Copies of game functions that are built at run time from the live stock code and our own bytes.

The tuner session copies (tools/gen_tuner8s.py) and the publish pitch readers (tools/gen_publish_pitch.py) are the
stock functions re-assembled with edits and inserted instructions. The repository keeps no stock code for them:
a copy is a list of pieces, each one either a range of the stock function (copied from the running game, after its
bytes are checked against the stock hash) or a range of the bytes we author (`ours`). The DLL concatenates the
pieces (RsxrCode_Assemble, platform/fncopy.cpp); `build` here does the same for the tools and tests.
"""

from __future__ import annotations

import re
from dataclasses import dataclass


@dataclass(frozen=True)
class Unit:
    """One instruction of the generated code: `size` bytes at `out`, made from the stock instruction at `stock`
    (`stock_size` bytes, an offset into the stock function), or our own instruction when `stock` is None."""

    out: int
    size: int
    stock: int | None = None
    stock_size: int = 0


def split(stock: bytes, code: bytes, units: list[Unit]) -> tuple[list[tuple[int, int, int]], bytes]:
    """Pieces (offset, length, ours) and our bytes that rebuild `code` from `stock`.

    A byte of an instruction made from a stock instruction comes from the stock function when it equals the stock
    byte at the same place (same length) or lies in the common prefix (the length changed). Every other byte is ours.
    """
    src: list[int | None] = []
    pos = 0
    for u in units:
        assert u.out == pos, f"units leave a gap at {pos:#x}"
        out = code[u.out : u.out + u.size]
        if u.stock is None:
            src += [None] * u.size
        else:
            old = stock[u.stock : u.stock + u.stock_size]
            if u.size == u.stock_size:
                src += [u.stock + k if out[k] == old[k] else None for k in range(u.size)]
            else:
                n = 0
                while n < min(u.size, len(old)) and out[n] == old[n]:
                    n += 1
                src += [u.stock + k for k in range(n)] + [None] * (u.size - n)
        pos += u.size
    assert pos == len(code), f"units cover {pos:#x} of {len(code):#x} bytes"
    pieces: list[tuple[int, int, int]] = []
    ours = bytearray()
    for k, s in enumerate(src):
        if s is None:
            if pieces and pieces[-1][2] and pieces[-1][0] + pieces[-1][1] == len(ours):
                pieces[-1] = (pieces[-1][0], pieces[-1][1] + 1, 1)
            else:
                pieces.append((len(ours), 1, 1))
            ours.append(code[k])
        elif pieces and not pieces[-1][2] and pieces[-1][0] + pieces[-1][1] == s:
            pieces[-1] = (pieces[-1][0], pieces[-1][1] + 1, 0)
        else:
            pieces.append((s, 1, 0))
    assert build(stock, pieces, bytes(ours)) == code
    return pieces, bytes(ours)


def build(stock: bytes, pieces, ours: bytes) -> bytes:
    """The copy's code from the stock function's bytes (as RsxrCode_Assemble does)."""
    out = bytearray()
    for off, n, own in pieces:
        part = (ours if own else stock)[off : off + n]
        assert len(part) == n, f"piece {off:#x}+{n:#x} runs past its source"
        out += part
    return bytes(out)


def render(prefix: str, ident: str, pieces, ours: bytes) -> list[str]:
    """The C++ arrays of one copy: `<prefix>Piece_<id>` and `<prefix>Ours_<id>` (one 0 byte when empty)."""
    out = [f"static const RsxrCodePiece {prefix}Piece_{ident}[] = {{"]
    for k in range(0, len(pieces), 8):
        out.append("    " + " ".join(f"{{{o}, {n}, {w}}}," for o, n, w in pieces[k : k + 8]))
    out.append("};")
    out.append(f"static const unsigned char {prefix}Ours_{ident}[] = {{")
    blob = ours or b"\0"
    for k in range(0, len(blob), 24):
        out.append("    " + ",".join(f"0x{b:02x}" for b in blob[k : k + 24]) + ",")
    out.append("};")
    return out


def _array(text: str, name: str) -> str:
    m = re.search(r"static const [\w ]+ " + name + r"\[\] = \{(.*?)" + chr(10) + r"\};", text, re.S)
    assert m, f"{name} missing"
    return m.group(1)


def parse(text: str, prefix: str, ident: str) -> tuple[list[tuple[int, int, int]], bytes]:
    """The pieces and our bytes of copy `ident` in a generated header."""
    body = _array(text, f"{prefix}Piece_{ident}")
    pieces = [(int(o), int(n), int(w)) for o, n, w in re.findall(r"\{(\d+), (\d+), ([01])\}", body)]
    ours = bytes(int(t, 16) for t in re.findall(r"0x([0-9a-fA-F]{2})", _array(text, f"{prefix}Ours_{ident}")))
    return pieces, ours


def copies(text: str, prefix: str, read) -> dict[str, tuple[int, int, bytes]]:
    """Every copy of a generated header built as the DLL builds it: id -> (stock address, stock length, code).

    `read(va, n)` gives the stock function's bytes (the September 2022 image for the tools and tests)."""
    out = {}
    for m in re.finditer(r'\{"(\w+)",\s*0x([0-9a-fA-F]+),\s*(\d+),[^\n]*?' + prefix + r"Piece_\w+", text):
        ident, va, n = m.group(1), int(m.group(2), 16), int(m.group(3))
        pieces, ours = parse(text, prefix, ident)
        out[ident] = (va, n, build(read(va, n), pieces, ours))
    return out
