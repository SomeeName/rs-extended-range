"""AP1-AP3: the anchor post-processing 0x55DDC0 (issue #596), and FN1: the fret-number pass of PostProcessNotes
(issue #601). Without an extension block (a stock chart) every hook replays the bytes it covers. The extended-column
checks themselves are unit tests (tests/nslot/test_anchor.cpp).
AP3 re-enters the loop body's x87 compare once (top + 16h); these tests also run that path on the real game code.
With a block: a fake one is put into the DLL's block store (g_store of hooks_extblock.cpp, found through the code of
Rsxr_Mid_AP1), so the callbacks run their real lookup and checks. The Learn & Play exe has no emulator snapshot;
its AP1-AP3 bytes are checked by test_lp_tables.py."""

from __future__ import annotations

import re
import struct
from contextlib import contextmanager

import pytest
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import (
    UC_X86_REG_EAX,
    UC_X86_REG_EBP,
    UC_X86_REG_EBX,
    UC_X86_REG_ECX,
    UC_X86_REG_EDX,
    UC_X86_REG_EIP,
    UC_X86_REG_ESI,
)

from emu_harness import ALL_REGS, CODE, CS, DATA, EXT_REGS, emu_sites, run_ext_site, site_va
from game_requirements import requires_emu

pytestmark = requires_emu

FRAME = DATA + 0xA000  # EBP of 0x55DDC0
SONG = DATA + 0xB000
NOTE = DATA + 0xB800
SONG_SLOT, SLIDE_ENDS, CAPO, NOTE_CURSOR = 0x10C, 0xE1, 0xE2, 0x134
PRELUDE = CODE + 0x40000
LOOP_TOP_TO_COMPARE = 0x16


def frame_mem(slide_ends: int, capo: int) -> dict[int, bytes]:
    frame = bytearray(0x200)
    struct.pack_into("<I", frame, 0x200 - SONG_SLOT, SONG)
    struct.pack_into("<I", frame, 0x200 - NOTE_CURSOR, NOTE + 0x14)
    frame[0x200 - SLIDE_ENDS] = slide_ends
    frame[0x200 - CAPO] = capo
    return {FRAME - 0x200: bytes(frame), NOTE: bytes(0x14) + struct.pack("<I", 3)}


def site(sid: str):
    return next(s for s in emu_sites() if s.id == sid)


@pytest.mark.parametrize("sid", ["AP1", "AP2"])
@pytest.mark.parametrize("slide_ends", [0, 1])
def test_ap1_ap2_replay_without_a_block(emus, sid, slide_ends):
    regs = {UC_X86_REG_EBP: FRAME, UC_X86_REG_EBX: 2, UC_X86_REG_EDX: 1, UC_X86_REG_ECX: 0x12345678}
    stock, patched = run_ext_site(emus, sid, regs, frame_mem(slide_ends, 0))
    assert patched == stock


def run_from(emu, start: int, until: int, regs: dict[int, int]):
    emu.run(start, until, {**EXT_REGS, **regs})
    return emu.regs(*ALL_REGS), emu.fpu_top()


@pytest.mark.parametrize("column", [0, 3, 5, 6])
def test_ap3_back_edge_without_a_block(emus, column):
    s = site("AP3")
    va = site_va("AP3")
    top = va + s.length + struct.unpack("<b", s.expect[4:5])[0]
    until = top if column < 6 else va + s.length
    regs = {UC_X86_REG_EBP: FRAME, UC_X86_REG_EBX: 2, UC_X86_REG_ECX: 0xABCD00 | column}
    out = []
    for emu in emus:
        for a, b in frame_mem(0, 0).items():
            emu.uc.mem_write(a, b)
        out.append(run_from(emu, va, until, regs))
    assert out[1] == out[0]


@pytest.mark.parametrize("first_time", [-1.0, 2.5])
def test_ap3_reentry_reaches_the_stock_compare_and_leaves(emus, first_time):
    """The re-entry path: the body's compare with cl = 6, then either the stock exit for a match (ST0 == -1) or the
    back edge with cl = 7, which AP3 turns into the loop exit with cl = 6."""
    _, patched = emus
    s = site("AP3")
    va = site_va("AP3")
    top = va + s.length + struct.unpack("<b", s.expect[4:5])[0]
    compare = top + LOOP_TOP_TO_COMPARE
    found = compare + 0xF + 6 + struct.unpack("<i", bytes(patched.read(compare + 0xF + 2, 4)))[0]
    # fld dword [DATA]; fld dword [DATA+4]; jmp compare  (ST1 = the note time, ST0 = the first fretted time)
    code = b"\xd9\x05" + struct.pack("<I", DATA) + b"\xd9\x05" + struct.pack("<I", DATA + 4)
    code += b"\xe9" + struct.pack("<i", compare - (PRELUDE + len(code) + 5))
    patched.uc.mem_write(PRELUDE, code)
    patched.uc.mem_write(DATA, struct.pack("<ff", 7.0, first_time))
    until = found if first_time == -1.0 else va + s.length
    regs, _ = run_from(patched, PRELUDE, until, {UC_X86_REG_EBP: FRAME, UC_X86_REG_ECX: 0xABCD06})
    if until != found:
        assert regs[ALL_REGS.index(UC_X86_REG_ECX)] & 0xFF == 6


# ---- with an extension block ---------------------------------------------------------------------------------------

BLOCK_MEM = DATA + 0xC000
NO = -1  # no fret / no slide
TECH_SIZE = 0x14  # rsxrext::Tech: mask, slideTo, slideUnpitchTo, vibrato, bends (vector)


def store_slots(emu) -> int:
    """Address of g_store (begin, end, cap): the two adjacent globals RsxrExt_Find (AP1's first call) loads."""
    insns = list(CS.disasm(emu.read(emu.exports["Rsxr_Mid_AP1"], 0x80), emu.exports["Rsxr_Mid_AP1"]))
    find = int(next(i for i in insns if i.mnemonic == "call").op_str, 16)
    loads = [
        int(m.group(1), 16)
        for i in CS.disasm(emu.read(find, 0x40), find)
        if i.mnemonic == "mov" and (m := re.search(r"dword ptr \[(0x[0-9a-f]+)\]$", i.op_str))
    ]
    return next(a for a in loads if a + 4 in loads)


def vector(begin: int, data: bytes) -> bytes:
    return struct.pack("<3I", begin, begin + len(data), begin + len(data))


@contextmanager
def block(emu, strings: list[int], frets: dict[int, list[int]], techs: dict[int, list[tuple[int, int]]]):
    """A Block for SONG in the patched DLL's store: template frets per column (others -1), ChordNotes (slideTo,
    slideUnpitchTo) per column (others none). Fingers are 0. The control block's count never reaches zero."""
    cols = len(strings)
    fret = bytearray(b"\xff" * cols * 4)
    for t, row in frets.items():
        fret[t * cols : (t + 1) * cols] = bytes(f & 0xFF for f in row)
    tech = bytearray()
    for cn in range(4):
        for slide, unpitch in techs.get(cn, [(NO, NO)] * cols):
            tech += struct.pack("<IbbhIII", 0, slide, unpitch, 0, 0, 0, 0)
    elem, ctrl, blk = BLOCK_MEM, BLOCK_MEM + 0x20, BLOCK_MEM + 0x40
    a_str, a_fret, a_finger, a_tech = BLOCK_MEM + 0x100, BLOCK_MEM + 0x140, BLOCK_MEM + 0x180, BLOCK_MEM + 0x200
    str_bytes = struct.pack(f"<{cols}i", *strings)
    body = struct.pack("<ii", 0, 6 + cols) + vector(a_str, str_bytes) + bytes([1, 1, 0, 0])
    body += vector(a_fret, fret) + vector(a_finger, bytes(len(fret))) + vector(a_tech, tech) + struct.pack("<i", 0)
    for a, b in (
        (elem, struct.pack("<3I", SONG, blk, ctrl)),
        (ctrl, struct.pack("<3I", 0, 1000, 1000)),
        (blk, body),
        (a_str, str_bytes),
        (a_fret, bytes(fret)),
        (a_finger, bytes(len(fret))),
        (a_tech, bytes(tech)),
    ):
        emu.uc.mem_write(a, b)
    slots = store_slots(emu)
    saved = emu.read(slots, 12)
    emu.uc.mem_write(slots, struct.pack("<3I", elem, elem + 12, elem + 12))
    try:
        yield
    finally:
        emu.uc.mem_write(slots, saved)


FNINIT = CODE + 0x80


@pytest.fixture(autouse=True)
def clean_fpu(emus):
    """An empty x87 stack in both emulators before each test (a run that stops inside the loop leaves values on it)."""
    for emu in emus:
        emu.uc.mem_write(FNINIT, b"\xdb\xe3")  # fninit
        emu.uc.emu_start(FNINIT, FNINIT + 2)


SEVEN, EIGHT = [6], [6, 7]
# (strings, template frets, ChordNotes techs, EDX = ChordNotes index, [ebp-E1h] expected after AP1)
AP1_CASES = {
    "unpitched slide on string 6": (SEVEN, {2: [3]}, {1: [(NO, 5)]}, 1, 1),
    "unpitched slide on string 6 only (8)": (EIGHT, {2: [3, 2]}, {1: [(NO, 5), (NO, NO)]}, 1, 1),
    "unpitched slide on string 7 (8)": (EIGHT, {2: [NO, 2]}, {1: [(NO, NO), (NO, 5)]}, 1, 1),
    "pitched slide too": (SEVEN, {2: [3]}, {1: [(4, 5)]}, 1, 0),
    "string 6 not played": (EIGHT, {2: [NO, 2]}, {1: [(NO, 5), (NO, NO)]}, 1, 0),
    "another ChordNotes entry": (SEVEN, {2: [3]}, {1: [(NO, 5)]}, 0, 0),
    "no ChordNotes": (SEVEN, {2: [3]}, {1: [(NO, 5)]}, 0xFFFFFFFF, 0),
}


@pytest.mark.parametrize("case", AP1_CASES)
@pytest.mark.parametrize("before", [0, 1])
def test_ap1_with_a_block(emus, case, before):
    """Registers as in the stock replay; an unpitched slide without a pitched one on an extended column sets the
    flag, which is never cleared here."""
    strings, frets, techs, chord_notes, flag = AP1_CASES[case]
    regs = {UC_X86_REG_EBP: FRAME, UC_X86_REG_EBX: 2, UC_X86_REG_EDX: chord_notes, UC_X86_REG_ECX: 0x12345678}
    with block(emus[1], strings, frets, techs):
        stock, patched = run_ext_site(emus, "AP1", regs, frame_mem(before, 0))
    assert patched[:4] == stock[:4]
    assert patched[4][FRAME - 0x200][0x200 - SLIDE_ENDS] == (before | flag)


# (strings, frets of template 3 (the chord id at the note cursor), capo, [ebp-E1h] cleared)
AP2_CASES = {
    "string 6 fretted": (SEVEN, [3], 0, True),
    "only string 6 fretted (8)": (EIGHT, [3, NO], 0, True),
    "only string 6 fretted, capo 2 (8)": (EIGHT, [5, NO], 2, True),
    "string 6 at the capo": (SEVEN, [2], 2, False),
    "string 6 open": (SEVEN, [0], 0, False),
    "string 6 not played": (SEVEN, [NO], 0, False),
    "string 7 fretted, 6 at the capo (8)": (EIGHT, [2, 4], 2, True),
}


@pytest.mark.parametrize("case", AP2_CASES)
def test_ap2_with_a_block(emus, case):
    strings, row, capo, cleared = AP2_CASES[case]
    regs = {UC_X86_REG_EBP: FRAME, UC_X86_REG_EBX: 2, UC_X86_REG_EAX: 0x12345678}
    with block(emus[1], strings, {3: row}, {}):
        stock, patched = run_ext_site(emus, "AP2", regs, frame_mem(1, capo))
    assert patched[:4] == stock[:4]
    assert patched[4][FRAME - 0x200][0x200 - SLIDE_ENDS] == (0 if cleared else 1)


def run_watched(emu, start: int, stops: tuple[int, ...], watch: tuple[int, ...], regs: dict[int, int]):
    """Runs until one of `stops`; returns (stop address, [(address, FPU top)] of each pass over `watch` + `stops`)."""
    seen: list[tuple[int, int]] = []

    def hit(uc, address, size, user):
        seen.append((address, emu.fpu_top()))
        if address in stops:
            uc.emu_stop()

    hooks = []
    for a in (*watch, *stops):
        hooks.append(emu.uc.hook_add(UC_HOOK_CODE, hit, begin=a, end=a))
        emu.uc.ctl_remove_cache(a, a + 1)
    try:
        for r, v in {**EXT_REGS, **regs}.items():
            emu.uc.reg_write(r, v)
        emu.uc.emu_start(start, 0xFFFFFFF0, count=50000)
    finally:
        for h in hooks:
            emu.uc.hook_del(h)
    return emu.uc.reg_read(UC_X86_REG_EIP), seen


# (strings, frets of template 2 (EBX), capo, the callback re-enters the compare)
AP3_CASES = {
    "string 6 fretted": (SEVEN, [3], 0, True),
    "only string 6 fretted (8)": (EIGHT, [3, NO], 0, True),
    "string 6 at the capo": (SEVEN, [2], 2, False),
    "string 6 not played": (SEVEN, [NO], 0, False),
    "string 7 fretted (8)": (EIGHT, [NO, 7], 0, True),
}


@pytest.mark.parametrize("case", AP3_CASES)
@pytest.mark.parametrize("first_time", [-1.0, 2.5])
def test_ap3_end_to_end_with_a_block(emus, case, first_time):
    """From the back edge with cl = 6 (the stock strings done): an extended string fretted other than the capo makes
    the callback jump to loop top + 16h, the body's compare. ST0 == -1 then takes the stock match exit (0x55EFC2);
    otherwise `inc cl` returns to AP3 with cl = 7, which leaves the loop with cl = 6. Not fretted: AP3 leaves at once.
    Either way the x87 stack is as it was on arrival."""
    _, patched = emus
    strings, row, capo, reenters = AP3_CASES[case]
    s = site("AP3")
    va = site_va("AP3")
    top = va + s.length + struct.unpack("<b", s.expect[4:5])[0]
    compare = top + LOOP_TOP_TO_COMPARE
    found = compare + 0xF + 6 + struct.unpack("<i", bytes(patched.read(compare + 0xF + 2, 4)))[0]
    exit_ = va + s.length
    code = b"\xd9\x05" + struct.pack("<I", DATA) + b"\xd9\x05" + struct.pack("<I", DATA + 4)
    code += b"\xe9" + struct.pack("<i", va - (PRELUDE + len(code) + 5))
    patched.uc.mem_write(PRELUDE, code)
    patched.uc.mem_write(DATA, struct.pack("<ff", 7.0, first_time))
    for a, b in frame_mem(0, capo).items():
        patched.uc.mem_write(a, b)
    regs = {UC_X86_REG_EBP: FRAME, UC_X86_REG_EBX: 2, UC_X86_REG_ECX: 0xABCD06}
    with block(patched, strings, {2: row}, {}):
        stop, seen = run_watched(patched, PRELUDE, (found, exit_), (va, top, compare), regs)

    expected = found if reenters and first_time == -1.0 else exit_
    assert stop == expected
    assert [a for a, _ in seen if a == compare] == ([compare] if reenters else [])
    assert top not in [a for a, _ in seen]  # only the compare is re-entered, never the loop top
    assert [a for a, _ in seen if a == va] == ([va, va] if reenters and stop == exit_ else [va])
    assert seen[-1][1] == seen[0][1]  # the x87 stack on arrival at AP3 is kept
    if stop == exit_:
        assert patched.regs(UC_X86_REG_ECX)[0] == 0xABCD06


# ---- FN1: the fret-number pass of SNG_Song_PostProcessNotes (issue #601) -------------------------------------------

FN_SONG, FN_FRET, SONG_CAPO, NOTE_CHORD = 0x2C, 0x09, 0x11C, 0x14
RESUME_TO_MARK = 0x20  # resume (`xor al,al`) -> the marking block `fld [esi+0Ch]`
NO_STOCK = 0xFF  # CL after the max-fret loop when no stock string is played


def fn1_stops() -> tuple[int, int, int]:
    """(resume, skip, mark): FN1's three exits. The skip target is the covered `jz` (rel8 at site + 3)."""
    s = site("FN1")
    va = site_va("FN1")
    resume = va + s.length
    skip = va + 4 + struct.unpack("<b", s.expect[3:4])[0]
    return resume, skip, resume + RESUME_TO_MARK


def fn1_run(emu, highest: int, fret: int, capo: int, chord: int = 2):
    """Runs FN1 from the site with CL = the highest stock fret; returns (stop address, CL)."""
    emu.uc.mem_write(FRAME - FN_FRET, bytes([fret]))
    emu.uc.mem_write(FRAME - FN_SONG, struct.pack("<I", SONG))
    emu.uc.mem_write(SONG + SONG_CAPO, bytes([capo]))
    emu.uc.mem_write(NOTE + NOTE_CHORD, struct.pack("<I", chord))
    regs = {UC_X86_REG_EBP: FRAME, UC_X86_REG_ESI: NOTE, UC_X86_REG_ECX: 0xABCD00 | highest}
    stop, _ = run_watched(emu, site_va("FN1"), fn1_stops(), (), regs)
    return stop, emu.regs(UC_X86_REG_ECX)[0]


def test_fn1_bytes_are_the_stock_pass():
    """The pattern pins the marking block at resume + 20h and the skip target the stock code uses."""
    resume, skip, mark = fn1_stops()
    assert skip - mark == 0x16  # 0x55C5BF - 0x55C5A9 in the September 2022 exe
    assert site("FN1").expect == bytes.fromhex("84C974398A4DF7")


@pytest.mark.parametrize("highest", [0, 3, NO_STOCK])
@pytest.mark.parametrize("fret", [0, 3])
def test_fn1_replay_without_a_block(emus, highest, fret):
    """A stock chart: the stock skip for a highest fret of 0, otherwise CL = the fret and on to the stock loop."""
    stock, patched = (fn1_run(emu, highest, fret, 0) for emu in emus)
    assert patched == stock
    resume, skip, _ = fn1_stops()
    assert stock[0] == (skip if highest == 0 else resume)


# (strings, frets of template 2, highest stock fret (CL), fret f, capo, exit: resume / skip / mark)
FN1_CASES = {
    "only string 6 fretted at f, stock open": (SEVEN, [5], 0, 5, 0, "mark"),
    "only string 6 fretted at f, no stock string": (SEVEN, [5], NO_STOCK, 5, 0, "mark"),
    "only string 7 fretted at f (8)": (EIGHT, [NO, 4], 0, 4, 0, "mark"),
    "string 6 at another fret, stock open": (SEVEN, [5], 0, 3, 0, "resume"),
    "string 6 open, stock open": (SEVEN, [0], 0, 0, 0, "skip"),
    "string 6 at the capo, stock at the capo": (SEVEN, [2], 0, 2, 2, "skip"),
    "string 6 at the capo, stock fretted": (SEVEN, [2], 4, 0, 2, "mark"),
    "string 6 not played, stock open": (SEVEN, [NO], 0, 5, 0, "skip"),
    "stock fretted, string 6 elsewhere": (EIGHT, [7, NO], 3, 3, 0, "resume"),
}


@pytest.mark.parametrize("case", FN1_CASES)
def test_fn1_with_a_block(emus, case):
    """A chord fretted only on string 6 or 7 now passes the highest-fret test, and a column at f marks the note."""
    strings, row, highest, fret, capo, exit_ = FN1_CASES[case]
    resume, skip, mark = fn1_stops()
    with block(emus[1], strings, {2: row}, {}):
        stop, ecx = fn1_run(emus[1], highest, fret, capo)
    assert stop == {"resume": resume, "skip": skip, "mark": mark}[exit_]
    assert ecx >> 8 == 0xABCD
    if exit_ != "skip":
        assert ecx & 0xFF == fret
