"""The code copies built at run time from the live stock function (tools/rsxrlib/codecopy.py, RsxrCode_Assemble).

The generated headers keep pieces and our own bytes, never the stock code itself."""

from __future__ import annotations

from pathlib import Path

import pytest

from game_requirements import requires_exe
from rsxrlib import codecopy as cc

REPO = Path(__file__).resolve().parents[2]
HEADERS = [
    ("src/features/tuner/tuner8s.generated.h", "kTu8"),
    ("src/features/publish/publish_pitch.generated.h", "kPitch"),
]


def test_split_keeps_stock_bytes_out_of_ours():
    stock = bytes(range(0x10, 0x30))
    # An unchanged instruction, an edited one (last byte differs), an inserted one, a longer rewrite (prefix kept).
    code = stock[0:3] + stock[3:5] + b"\x99" + b"\xaa\xbb" + stock[6:7] + b"\xcc\xdd"
    units = [cc.Unit(0, 3, 0, 3), cc.Unit(3, 3, 3, 3), cc.Unit(6, 2), cc.Unit(8, 3, 6, 2)]
    pieces, ours = cc.split(stock, code, units)
    assert ours == b"\x99\xaa\xbb\xcc\xdd"
    assert pieces == [(0, 5, 0), (0, 3, 1), (6, 1, 0), (3, 2, 1)]
    assert cc.build(stock, pieces, ours) == code


def test_render_and_parse_round_trip():
    pieces, ours = [(0, 5, 0), (0, 2, 1), (9, 300, 0)], b"\x01\x02"
    text = "\n".join(cc.render("kX", "AB", pieces, ours)) + "\n"
    assert cc.parse(text, "kX", "AB") == (pieces, ours)


@requires_exe
@pytest.mark.parametrize(("header", "prefix"), HEADERS)
def test_headers_hold_no_stock_code(header: str, prefix: str):
    """Our bytes hold no run of 8 or more bytes that is also in the stock function (a copied instruction sequence)."""
    from rsxrlib.pe import load_text

    image, base = load_text()
    text = (REPO / header).read_text(encoding="utf-8")
    built = cc.copies(text, prefix, lambda va, n: image[va - base : va - base + n])
    assert built
    for ident, (va, n, _) in built.items():
        stock = image[va - base : va - base + n]
        pieces, ours = cc.parse(text, prefix, ident)
        for off, size, own in pieces:
            if own:
                run = ours[off : off + size]
                found = [k for k in range(len(run) - 7) if run[k : k + 8] in stock]
                assert not found, f"{ident}: our bytes at {off + found[0]:#x} repeat the stock code"
