"""Every site still resolves after RSMods (2.0 and its develop builds) has patched the game first.

RSMods installs its patches at start, often before RSXR resolves its sites. Two of them change bytes inside our
patterns (beta.9.1 player report: "CM518B1E: 0 matches", "X_VINTGROW: 0 matches", nothing patched):

- the index key table fix of RSMods' develop builds after 2.0 (BugPrevention::ExtendIndexKeyStringTable, always on)
  moves the table and rewrites every reference to it (0x012E8BB8 in 2022, rva 0xEE9BB8 in Learn & Play;
  CM518B1E's mov esi at 0x518B21);
- Non-Stop Play's extra song lists (ExtraSongLists::Install, always on) put a jmp over `inc ebx; cmp ebx, 8; jb`
  at 0x67A6B7 (rva 0x27B3F7), right after X_VINTGROW's call.

RSMods' Fast Load soft-lock retry (also always on) puts a jmp at the start of the menu load update and the menu
movie setup. Those are the menu load retry's own hook sites: that feature then isolates itself (docs/ARCHITECTURE.md,
"Menu load retry"), and RSMods' retry does the same job. They are the only sites allowed to fail here.

The test applies those RSMods writes to a copy of each unpacked image and resolves every site again.
"""

from __future__ import annotations

import json
import sys
from pathlib import Path

import pefile
import pytest

from rsxrlib import game_files
from rsxrlib.pe import text_section
from rsxrlib.sitetable import load, parse_pattern

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from sitecheck import find_all  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
MOVED_TABLE = 0x0A000000  # any address: RSMods allocates the new table at run time
ALLOWED = {"MenuLoadUpdate", "MenuMovieSetup"}
# (index key table rva, song-list jmp rva, menu load update rva, menu movie setup rva); RSMods Offsets.cpp
TABLE_RVA, SONGLIST_RVA, MENULOAD_RVA, MOVIE_RVA = 0xEE8BB8, 0x27A6B7, 0x19DB80, 0x8167A0
LP_RVAS = (0xEE9BB8, 0x27B3F7, 0x19EF80, 0x815EE0)


def rsmods_patched(exe: Path, rvas: tuple[int, int, int, int]) -> tuple[bytes, bytes, int]:
    pe = pefile.PE(str(exe), fast_load=True)
    text, va0 = text_section(pe)
    base = pe.OPTIONAL_HEADER.ImageBase
    table, songlist, menuload, movie = (base + r for r in rvas)
    patched = bytearray(text)
    refs = find_all(text, list(table.to_bytes(4, "little")))
    assert len(refs) == 82  # RSMods: "82 code refs in .text"
    for at in refs:
        patched[at : at + 4] = MOVED_TABLE.to_bytes(4, "little")
    for va, size in ((songlist, 6), (menuload, 6), (movie, 6)):
        at = va - va0
        patched[at : at + size] = b"\xe9\x00\x00\x00\x01\x90"[:size]
    return bytes(text), bytes(patched), va0


def unresolved(text: bytes, rows) -> set[str]:
    return {sid for sid, pattern in rows if len(find_all(text, parse_pattern(pattern))) != 1}


@pytest.mark.skipif(not game_files.UNPACKED_EXE.exists(), reason="needs the 2022 unpacked image")
def test_sites_2022_resolve_after_rsmods():
    pristine, patched, _ = rsmods_patched(game_files.UNPACKED_EXE, (TABLE_RVA, SONGLIST_RVA, MENULOAD_RVA, MOVIE_RVA))
    _, sites = load(ROOT / "sites.json")
    rows = [(s.id, s.pattern) for s in sites]
    assert unresolved(pristine, rows) == set()
    assert unresolved(patched, rows) == ALLOWED


@pytest.mark.skipif(not game_files.LP_UNPACKED_EXE.exists(), reason="needs the Learn & Play unpacked image")
def test_sites_lp_resolve_after_rsmods():
    pristine, patched, _ = rsmods_patched(game_files.LP_UNPACKED_EXE, LP_RVAS)
    rows = [(r["id"], r["pattern"]) for r in json.loads((ROOT / "sites_lp.json").read_text(encoding="utf-8"))["sites"]]
    assert unresolved(pristine, rows) == set()
    assert unresolved(patched, rows) == ALLOWED
