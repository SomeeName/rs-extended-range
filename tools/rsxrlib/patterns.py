"""Unique byte patterns in the game's .text: the checks the generators run before they write a site."""

from __future__ import annotations

WINDOW = (4, 6, 8, 10, 12, 16, 24)  # context sizes tried before and after an edit, shortest first


def hexbytes(data: bytes) -> str:
    """The bytes as upper-case hex pairs separated by spaces, the form sites.json uses for patterns and edits."""
    return data.hex(" ").upper()


def occurs_once(text: bytes, win: bytes) -> bool:
    """`win` occurs exactly once in `text`, overlapping matches included (bytes.count skips those; the
    runtime scanner, sitecheck.find_all, does not)."""
    first = text.find(win)
    return first >= 0 and text.find(win, first + 1) < 0


def unique_pattern(text: bytes, base: int, va: int, n: int, pres=WINDOW):
    """Return the shortest context window around [va, va+n) that occurs once in .text, with its start address.

    `pres` lists the numbers of bytes to try before the edit. The bytes after it always come from WINDOW.
    """
    for pre in pres:
        for post in WINDOW:
            a = va - base - pre
            b = va - base + n + post
            win = text[a:b]
            if occurs_once(text, win):
                return a + base, win
    raise SystemExit(f"{va:08X}: no unique pattern")
