"""Native N-slot PegSet sites (PSC1, PSD, PSU, PSM, PSA2 byte sites, PSL, PSR1, PSN) against the stock PegSet."""

from __future__ import annotations

import struct

import pytest
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import (
    UC_X86_REG_EAX,
    UC_X86_REG_EBP,
    UC_X86_REG_EBX,
    UC_X86_REG_ECX,
    UC_X86_REG_EDI,
    UC_X86_REG_EIP,
    UC_X86_REG_ESI,
    UC_X86_REG_ESP,
)

from rsxrlib import sitetable
from emu_harness import (
    ALL_REGS,
    CODE,
    DATA,
    Emu,
    RET_MAGIC,
    EXT_EBP,
    EXT_ESP,
    EXT_MEM,
    EXT_REGS,
    SITES,
    run_ext_site,
    site_va,
    snapshot,
    stack,
)
from game_requirements import requires_emu

pytestmark = requires_emu


HEAD_MEM = DATA + 0x30000  # guitar / headstock / PegSet for the native PegSet tests
PEG_MAGIC = 0x50585352  # "RSXP" at PegSet +1D0h (features/headstock/pegset.h; diagnostic only)


def set_native(emu: Emu, on: int):
    """g_rsxr_native_pegset: 1 while the Pegs group is written (every PegSet is then native)."""
    emu.uc.mem_write(emu.exports["g_rsxr_native_pegset"], struct.pack("<I", on))


@pytest.fixture
def pegs(emus):
    """The native switch off in both emulators, before and after the test (module-scoped emulators). The PS* byte
    sites do not read it: the patched emulator always runs them with 8 slots."""
    for e in emus:
        set_native(e, 0)
    yield
    for e in emus:
        set_native(e, 0)


def own_for(emus, mode: str):
    set_native(emus[1], int(mode == "native"))


def set_head(emu: Emu, on: int):
    emu.uc.mem_write(emu.exports["g_rsxr_head_on"], struct.pack("<I", on))


@pytest.fixture(params=[1, 0], ids=["headstock_peg", "switch-off"])
def head_on(request, emus):
    _, patched = emus
    set_head(patched, request.param)
    yield request.param
    set_head(patched, 1)


# ---- the native N-slot PegSet (headstock.h, native_pegset=1) ----


def run_ctor(emu: Emu, ps: int) -> bytes:
    emu.uc.mem_write(ps, b"\xcd" * 0x1D4)
    emu.uc.mem_write(EXT_ESP, stack(RET_MAGIC))
    cm = emu.read(0x135F58C, 4)  # other tests point the colour manager at a fake: the ctor needs the real one
    emu.uc.mem_write(0x135F58C, snapshot().read(0x135F58C, 4))
    try:
        emu.run(0x59C190, RET_MAGIC, {UC_X86_REG_ESP: EXT_ESP, UC_X86_REG_EDI: ps, UC_X86_REG_EBP: EXT_EBP})
    finally:
        emu.uc.mem_write(0x135F58C, cm)
    assert emu.uc.reg_read(UC_X86_REG_EAX) == ps and emu.uc.reg_read(UC_X86_REG_EDI) == ps
    assert emu.fpu_top() == 0
    return emu.read(ps, 0x1D4)


def test_psc1_ctor_is_stock_for_the_six_and_extends_to_eight(emus, pegs):
    """Rnd_PegSet_Ctor with PSC1: header and slots 0-5 exactly as stock, slots 6/7 = slot 0's fresh
    defaults, pegColor[0..5] moved from +0FCh to +14Ch ([6]/[7] = [0]), the rsxr tail and magic."""
    stock, patched = (run_ctor(e, HEAD_MEM) for e in emus)
    assert patched[:0xFC] == stock[:0xFC]

    def slot(m, s):
        return m[0x0C + s * 0x28 : 0x0C + (s + 1) * 0x28]

    for s in (6, 7):
        assert slot(patched, s) == slot(stock, 0)
    for i in range(8):
        src = 0xFC + (i if i < 6 else 0) * 0x10
        assert patched[0x14C + i * 0x10 : 0x15C + i * 0x10] == stock[src : src + 0x10]
    assert patched[0x1CC:0x1D0] == bytes([8, 0, 0, 0])
    assert struct.unpack_from("<I", patched, 0x1D0)[0] == PEG_MAGIC
    assert stock[0x15C:0x1D4] == b"\xcd" * 0x78  # stock writes nothing past its 0x15C bytes


DEC_FN = CODE + 0x9000  # stand-in for the InterlockedDecrement import: lock dec [arg]; ret 4
FAKE_FN = CODE + 0x9100  # 0x20 bytes per fake object: +0 delete (vtbl+4), +10h release (vtbl+8), both `ret`
FAKE_OBJ = DATA + 0x90000


def fake_pegset(emu: Emu, ps: int, slots: int, native: bool = True):
    """slots x (entity +4, locator +8, owning +0Ch) fake objects with their own vtables; refcount 1.
    native: the rsxr tail (capacity 8 at +1CCh, magic at +1D0h) as Rsxr_PegSetCtor writes it."""
    emu.uc.mem_write(DEC_FN, bytes.fromhex("8B 44 24 04 F0 FF 08 8B 00 C2 04 00"))
    emu.uc.mem_write(FAKE_FN, b"\xc3" * 0x20 * 0x20)
    img = bytearray(0x1D4)
    for s in range(slots):
        for k, off in enumerate((0x04, 0x08, 0x0C)):
            n = s * 3 + k
            obj, vt = FAKE_OBJ + n * 0x20, FAKE_OBJ + 0x1000 + n * 0x10
            emu.uc.mem_write(obj, stack(vt, 1))
            emu.uc.mem_write(vt, stack(0, FAKE_FN + n * 0x20, FAKE_FN + n * 0x20 + 0x10))
            struct.pack_into("<I", img, 0x0C + s * 0x28 + off, obj)
    if native:
        img[0x1CC] = 8
        struct.pack_into("<I", img, 0x1D0, PEG_MAGIC)
    emu.uc.mem_write(ps, bytes(img))


def run_dtor(emu: Emu, ps: int) -> list[int]:
    iat = struct.unpack("<I", emu.read(0x59C307, 4))[0]  # mov ebx,[InterlockedDecrement]
    old = emu.read(iat, 4)
    emu.uc.mem_write(iat, stack(DEC_FN))
    hits: list[int] = []
    h = emu.uc.hook_add(UC_HOOK_CODE, lambda uc, a, s, u: hits.append(a), begin=FAKE_FN, end=FAKE_FN + 0x400)
    try:
        emu.uc.mem_write(EXT_ESP, stack(RET_MAGIC))
        emu.run(0x59C300, RET_MAGIC, {UC_X86_REG_ESP: EXT_ESP, UC_X86_REG_EAX: ps, UC_X86_REG_EBP: EXT_EBP})
    finally:
        emu.uc.hook_del(h)
        emu.uc.mem_write(iat, old)
    return [a - FAKE_FN for a in hits]


def test_psd_dtor_releases_eight_slots_in_the_stock_order(emus, pegs):
    """Slot s: the owning +0Ch pointer deleted, the locator deleted, the entity released, s = 7..0
    with PSD1/PSD2; the stock dtor does the same for 5..0."""
    stock, patched = emus
    fake_pegset(stock, HEAD_MEM, 8)
    fake_pegset(patched, HEAD_MEM, 8)

    def want(top):
        return [x for s in range(top, -1, -1) for x in ((s * 3 + 2) * 0x20, (s * 3 + 1) * 0x20, s * 3 * 0x20 + 0x10)]

    assert run_dtor(stock, HEAD_MEM) == want(5)
    assert run_dtor(patched, HEAD_MEM) == want(7)


def peg_img(count: int, tail: bool) -> bytes:
    """tail: the rsxr tail bytes (capacity 8, magic), diagnostic only."""
    img = bytearray(0x1D4)
    struct.pack_into("<H", img, 4, count)
    if tail:
        img[0x1CC] = 8
        struct.pack_into("<I", img, 0x1D0, PEG_MAGIC)
    return bytes(img)


PEG_EXITS = {
    "PSU1": (0x59C3C8, 0x59C41A),
    "PSU2": (0x59C41A, 0x59C3D0),  # (fall-through, branch)
    "PSM1": (0x541BA3, 0x541D2B),
    "PSM2": (0x541D3D, 0x541B90),
}


def run_peg_branch(emu: Emu, sid: str, regs: dict[int, int], mem: dict[int, bytes]):
    """From the site to whichever exit it takes: (exit, registers)."""
    fall, branch = PEG_EXITS[sid]
    for a, b in mem.items():
        emu.uc.mem_write(a, b)
    h = emu.uc.hook_add(UC_HOOK_CODE, lambda uc, a, s, u: uc.emu_stop(), begin=branch, end=branch)
    try:
        for r, v in {**EXT_REGS, **regs}.items():
            emu.uc.reg_write(r, v)
        emu.uc.emu_start(site_va(sid), fall, count=2000)
    finally:
        emu.uc.hook_del(h)
    eip = emu.uc.reg_read(UC_X86_REG_EIP)
    assert eip in (fall, branch), f"{sid} stopped at {eip:#x}"
    return eip, emu.regs(*ALL_REGS)


def peg_regs(sid: str, ps: int, i: int) -> tuple[dict[int, int], dict[int, bytes]]:
    holder = HEAD_MEM + 0x400  # PSM2: [[ebp+8]+8] = PegSet
    return {
        "PSU1": ({UC_X86_REG_EDI: ps, UC_X86_REG_ECX: i}, {}),
        "PSU2": ({UC_X86_REG_EDI: ps, UC_X86_REG_EBX: i}, {}),
        "PSM1": ({UC_X86_REG_EAX: ps, UC_X86_REG_ECX: i}, {}),
        "PSM2": ({UC_X86_REG_EBX: i}, {EXT_EBP + 8: stack(holder), holder: stack(0, 0, ps)}),
    }[sid]


@pytest.mark.parametrize("sid", ["PSU1", "PSU2", "PSM1", "PSM2"])
@pytest.mark.parametrize("i", [0, 5, 6, 7, 8, 0xFFFF])
def test_peg_slot_bounds_are_eight(emus, pegs, sid, i):
    """Unload give-back loop (PSU1 entry / PSU2 latch) and the string renderer's peg mesh pass
    (PSM1 slot bound / PSM2 pass latch): bound 8 with the byte sites, the stock bound ([+4] = 6, or
    6 passes) without; the stock branch, the stock registers."""
    ps = HEAD_MEM
    regs, extra = peg_regs(sid, ps, i)
    out = [run_peg_branch(emu, sid, regs, {ps: peg_img(6, True), **extra}) for emu in emus]
    fall, branch = PEG_EXITS[sid]
    stock_in = (i & 0xFF if sid == "PSM2" else i) < 6
    patched_in = (i & 0xFF if sid == "PSM2" else i) < 8
    inside = {"PSU1": fall, "PSU2": branch, "PSM1": fall, "PSM2": branch}[sid]  # the exit "still a slot"
    outside = branch if inside == fall else fall
    assert out[0][0] == (inside if stock_in else outside)
    assert out[1][0] == (inside if patched_in else outside)
    assert out[1][1] == out[0][1]


def test_psu3_taken_flag_clear_count(emus, pegs):
    ps = HEAD_MEM
    stock, patched = run_ext_site(emus, "PSU3", {UC_X86_REG_EDI: ps, UC_X86_REG_EAX: ps + 0x0C}, {ps: peg_img(6, True)})
    assert stock[0][2] == 6 and patched[0][2] == 8
    assert patched[0][:2] == stock[0][:2] and patched[0][3:] == stock[0][3:]


def test_psa2_sized_free_matches_the_allocation(emus, pegs):
    """The headstock destructor frees the PegSet with 1D4h, PSA1's allocation (stock 15Ch)."""
    ps = HEAD_MEM
    stock, patched = run_ext_site(emus, "PSA2", {UC_X86_REG_ESI: ps}, {ps: peg_img(6, True)})
    assert stock[3][:4] == stack(0x15C) and patched[3][:4] == stack(0x1D4)
    assert patched[0] == stock[0]


@pytest.mark.parametrize(
    "count,mode,kind,want",
    [
        (6, "native", 1, 7),
        (4, "native", 2, 4),
        (6, "native", 2, 6),
        (6, "stock", 1, 6),
        (5, "native", 2, 5),
        (7, "native", 1, 7),
        (8, "native", 1, 7),
        (8, "stock", 1, 8),
    ],
)
def test_psl1_load_count(emus, pegs, head_on, count, mode, kind, want):
    """A 6-string guitar's native PegSet loads 7 (switch on); bass, the Pegs group off (g_rsxr_native_pegset 0,
    "stock") and the switch off load the instrument's count. An 8-string
    guitar's native PegSet loads 7 with the switch on or off (no model seats an 8th peg). ECX = 0."""
    info, ps = HEAD_MEM + 0x400, HEAD_MEM
    own_for(emus, mode)
    img = bytearray(peg_img(0, mode != "stock"))
    inf = bytearray(0x40)
    inf[0] = kind
    inf[0x0B] = count
    stock, patched = run_ext_site(
        emus, "PSL1", {UC_X86_REG_EDI: info, UC_X86_REG_EBX: ps}, {ps: bytes(img), info: bytes(inf)}
    )
    assert stock[0][0] == count and stock[0][2] == 0
    exp = want if head_on or (count > 7 and mode == "native") else count
    assert patched[0][0] == exp and patched[0][1:] == stock[0][1:] and patched[2:] == stock[2:]


def test_psr1_reset_bound_is_the_active_peg_count(emus):
    session, guitar, info, head, ps = (HEAD_MEM + o for o in (0x400, 0x500, 0x600, 0x700, 0))
    s = bytearray(0x40)
    struct.pack_into("<I", s, 0x2C, guitar)
    g = bytearray(0x40)
    struct.pack_into("<I", g, 0x18, head)
    struct.pack_into("<I", g, 0x24, info)
    i = bytearray(0x40)
    i[0x0B] = 6
    h = bytearray(0x40)
    struct.pack_into("<I", h, 0x0C, ps)
    p = bytearray(0x10)
    struct.pack_into("<H", p, 4, 7)
    mem = {session: bytes(s), guitar: bytes(g), info: bytes(i), head: bytes(h), ps: bytes(p)}
    stock, patched = run_ext_site(emus, "PSR1", {UC_X86_REG_ESI: session}, mem)
    assert stock[0][0] == 6 and patched[0][0] == 7
    assert patched[0][2] == stock[0][2] == guitar  # ECX = the guitar, as stock


@pytest.mark.parametrize("index", range(8))
def test_psn1_colour_name(emus, index):
    """Index < 6: the stock table entry; 6/7 (past the table): entry 0, a string-colour name."""
    stock, patched = run_ext_site(
        emus,
        "PSN1",
        {UC_X86_REG_EBX: index, UC_X86_REG_EAX: 0x1111, UC_X86_REG_ESI: EXT_MEM},
        {EXT_MEM: bytes(0x30)},
    )
    table = struct.unpack("<6I", emus[1].read(0x12ED0C0, 24))
    assert patched[0][2] == table[index if index < 6 else 0]
    if index < 6:
        assert patched[:3] == stock[:3]


@pytest.mark.parametrize("player", [0, 1, 2])
@pytest.mark.parametrize("native", [False, True])
def test_psn1_tracks_player_only_in_owned_pegset(emus, pegs, player, native):
    session, guitar, head, ps = (HEAD_MEM + off for off in (0, 0x100, 0x200, 0x300))
    s, g, h, p = bytearray(0x30), bytearray(0x20), bytearray(0x10), bytearray(0x1D4)
    struct.pack_into("<I", s, 8, player)
    struct.pack_into("<I", s, 0x2C, guitar)
    struct.pack_into("<I", g, 0x18, head)
    struct.pack_into("<I", h, 0x0C, ps)
    p[0x1CE] = 0xA5
    if native:
        own_for(emus, "native")
    stock, patched = run_ext_site(
        emus,
        "PSN1",
        {UC_X86_REG_EBX: 5, UC_X86_REG_ESI: session},
        {session: bytes(s), guitar: bytes(g), head: bytes(h), ps: bytes(p)},
    )
    expected = bytearray(p)
    if native and player < 2:
        expected[0x1CE] = player
    assert patched[:4] == stock[:4]  # register/FPU/stack behaviour remains stock; cold oracle checks flags
    assert patched[4][ps] == bytes(expected)
    for addr in (session, guitar, head):
        assert patched[4][addr] == stock[4][addr]


def test_psn2_null_slot_is_skipped(emus):
    """A NULL slot (an index the PegSet does not hold) returns as `ret 4` would, nothing called (the Wrap entry's before
    callback)."""
    _, patched = emus
    patched.uc.mem_write(EXT_ESP, stack(RET_MAGIC, 0))
    patched.run(patched.mid_entries["PSN2"], RET_MAGIC, {**EXT_REGS, UC_X86_REG_ESP: EXT_ESP, UC_X86_REG_EBX: 6})
    assert patched.uc.reg_read(UC_X86_REG_ESP) == EXT_ESP + 8


@pytest.mark.parametrize("index", [0, 5])
def test_psn2_stock_index_reaches_the_dispatch_unchanged(emus, index):
    _, patched = emus
    patched.uc.mem_write(EXT_ESP, stack(RET_MAGIC, HEAD_MEM + 0x0C))
    patched.run(
        patched.mid_entries["PSN2"],
        0x59BF80,
        {**EXT_REGS, UC_X86_REG_ESP: EXT_ESP, UC_X86_REG_EBX: index, UC_X86_REG_EAX: 0x1234},
    )
    # the Wrap entry calls the dispatch on a copy of the slot, below its frame (user, EAX, ECX, EDX)
    esp = patched.uc.reg_read(UC_X86_REG_ESP)
    assert esp == EXT_ESP - 24
    assert patched.regs(UC_X86_REG_EAX, UC_X86_REG_EBX) == (0x1234, index)
    assert patched.read(esp + 4, 4) == stack(HEAD_MEM + 0x0C)
    assert patched.read(EXT_ESP, 8) == stack(RET_MAGIC, HEAD_MEM + 0x0C)


def run_psl2(emus, img: bytes):
    """Both emulators from the PSL2 call 0x59C60C (ESP -> the pushed PegSet) through the stock
    `mov byte [ebx+8],1; mov eax,[ebp+8]` to 0x59C618, the callee 0x59CBC0 reduced to `ret 4`.
    Returns (stock, patched): EAX, ESP, the PegSet bytes."""
    ps = HEAD_MEM
    out = []
    for emu in emus:
        saved = emu.read(0x59CBC0, 3)
        emu.uc.mem_write(0x59CBC0, bytes.fromhex("C20400"))
        emu.uc.mem_write(ps, img)
        emu.uc.mem_write(EXT_EBP + 8, stack(2))
        emu.uc.mem_write(EXT_ESP, stack(ps, 0x55AA55AA))
        try:
            emu.run(site_va("PSL2"), 0x59C618, {**EXT_REGS, UC_X86_REG_ESP: EXT_ESP, UC_X86_REG_EBX: ps})
        finally:
            emu.uc.mem_write(0x59CBC0, saved)
        out.append(
            (
                emu.regs(UC_X86_REG_EAX, UC_X86_REG_ESP, UC_X86_REG_EBX, UC_X86_REG_ESI, UC_X86_REG_EDI),
                emu.read(ps, len(img)),
            )
        )
    return out


def test_psl2_is_a_call_site_not_a_jmp_over_0x59c611():
    """0x59C587 `jne 0x59C615` enters 0x59C611's second instruction: PSL2 must leave 0x59C611..0x59C617
    alone (the boot crash) and redirect only the call at 0x59C60C."""
    site = next(s for s in sitetable.load(SITES)[1] if s.id == "PSL2")
    assert site.kind == "call" and site_va("PSL2") == 0x59C60C


def test_psl2_completes_the_load_like_stock(emus, pegs):
    """A stock-layout PegSet (no magic): Rsxr_PegSetLoaded leaves it alone; the call returns with its
    argument popped, +8 = 1, EAX = [ebp+8]."""
    img = bytearray(0x1D4)
    struct.pack_into("<H", img, 4, 6)
    stock, patched = run_psl2(emus, bytes(img))
    assert patched == stock
    assert stock[0][0] == 2 and stock[0][1] == EXT_ESP + 4 and stock[1][8] == 1


def test_psl2_native_pegset_starts_with_six_active(emus, pegs):
    """A native PegSet that loaded 7: active count 6, loaded 7 in the tail (slot 6's entity is culled
    through 0x7AE370; NULL here: nothing to cull)."""
    own_for(emus, "native")
    img = bytearray(0x1D4)
    struct.pack_into("<H", img, 4, 7)
    img[0x1CC] = 8
    struct.pack_into("<I", img, 0x1D0, PEG_MAGIC)
    stock, patched = run_psl2(emus, bytes(img))
    assert patched[0] == stock[0]
    m = patched[1]
    assert struct.unpack_from("<H", m, 4)[0] == 6 and m[0x1CD] == 7 and m[8] == 1
