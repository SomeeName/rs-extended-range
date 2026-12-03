"""The .text section of a PE image, and of the user's unpacked game exe (rsxrlib/game_files.py) read once per process."""

from __future__ import annotations

import functools

import pefile

from rsxrlib import game_files

EXE = game_files.UNPACKED_EXE


def text_header(pe: pefile.PE):
    """The .text section header of `pe`. A missing section ends the tool with a message (a packed exe has none)."""
    sec = next((s for s in pe.sections if s.Name.rstrip(b"\0") == b".text"), None)
    if sec is None:
        raise SystemExit("no .text section in the image (packed exe? use the unpacked or analysis exe)")
    return sec


def text_section(pe: pefile.PE) -> tuple[bytes, int]:
    """The bytes of the .text section of `pe` and its virtual address."""
    sec = text_header(pe)
    return sec.get_data()[: sec.Misc_VirtualSize], pe.OPTIONAL_HEADER.ImageBase + sec.VirtualAddress


@functools.cache
def load_text():
    """The .text section of the unpacked exe and its address, read once per process (the bytes are immutable)."""
    return text_section(pefile.PE(str(EXE), fast_load=True))
