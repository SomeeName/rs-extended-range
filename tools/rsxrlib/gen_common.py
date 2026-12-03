"""Helpers shared by the in-place layout generators gen_fretgrid.py and gen_nextgrid.py.

Each generator keeps its own edits, site ids, notes and header text. This module finds the unique byte pattern
around an edit, turns a list of edits into "bytes" rows for sites.json, and runs the common --list / --write
command line.
"""

from __future__ import annotations

import argparse
from collections.abc import Callable
from pathlib import Path

from rsxrlib.patterns import WINDOW, hexbytes, unique_pattern
from rsxrlib.sitetable import append_missing


def bytes_sites(edits, text: bytes, base: int, prefix: str, what: str, key: str) -> list[dict]:
    """Turn (va, expect, write, function, role) edits into "bytes" rows for sites.json.

    The id is `prefix` followed by the address, the note names `what` the edit belongs to, and `key` is the feature
    field that tells the loader when the row is written.
    """
    sites = []
    for va, exp, wr, fn, role in edits:
        start, win = unique_pattern(text, base, va, len(exp))
        sites.append(
            {
                "id": f"{prefix}{va:06X}",
                "kind": "bytes",
                "pattern": hexbytes(win),
                "offset": f"0x{va - start:X}",
                "expect": hexbytes(exp),
                "write": wr.hex().upper(),
                "note": f"0x{va:06X} in {fn}: {what}, {role}",
                key: "native",
            }
        )
    return sites


def run(
    argv,
    doc: str,
    sites: list[dict],
    extra: list[dict],
    sites_path: Path,
    inc: Path,
    render_inc: Callable[[list[dict]], str],
    widths: tuple[int, int],
) -> int:
    """Handle --list (print every bytes site) and --write (append missing rows, write the include file).

    `widths` sets the column widths of the expected and written bytes in the --list output.
    """
    ap = argparse.ArgumentParser(description=doc, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--list", action="store_true", help="print every bytes site")
    ap.add_argument(
        "--write", action="store_true", help="append the missing rows to sites.json, write the include file"
    )
    args = ap.parse_args(argv)
    if args.list:
        for s in sites:
            print(f"{s['id']} {s['expect']:{widths[0]}} -> {s['write']:{widths[1]}} {s['note']}")
        print(len(sites), "bytes sites +", len(extra), "stub sites")
        return 0
    if args.write:
        added = append_missing(sites_path, sites + extra)
        inc.write_text(render_inc(sites), encoding="utf-8", newline="\n")
        print(f"{added} sites appended ({len(sites)} + {len(extra)} total), {inc}")
        return 0
    print(doc)
    return 0
