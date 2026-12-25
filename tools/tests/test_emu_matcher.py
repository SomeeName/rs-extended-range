"""Native N-slot chord matcher: RsxrNs_MatchPort against the stock 0x4E7B30, MD1, EV1-EV5, CS1, BT1, and the
capacity-sized frames of the detection request (RQF, RQT1, RQT2, RQP) and the Lua binding (LUF, LUT)."""

from __future__ import annotations

import struct
from contextlib import contextmanager

import pytest
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import (
    UC_X86_REG_EAX,
    UC_X86_REG_EBP,
    UC_X86_REG_EBX,
    UC_X86_REG_ECX,
    UC_X86_REG_EDI,
    UC_X86_REG_EDX,
    UC_X86_REG_EIP,
    UC_X86_REG_ESI,
    UC_X86_REG_ESP,
)

from emu_harness import (
    ALL_REGS,
    DATA,
    Emu,
    NS_BEGIN,
    RET_MAGIC,
    EXT_EBP,
    EXT_MEM,
    STACK,
    ns_set,
    run_ext_site,
    site_va,
    site_target,
    stack,
)
from game_requirements import requires_emu
from rsxrlib import capacity

pytestmark = requires_emu


# ---- native N-slot chord matcher: the port (RsxrNs_MatchPort) against the stock 0x4E7B30 ---------

MATCH_FN = 0x4E7B30
MT = DATA + 0x30000  # matcher, input, history, detector, frame, targets


def matcher_setup(
    emu: Emu, peaks: list[tuple[int, float]], level: float = -20.0, bass: bool = False, octave_flag: int = 0
):
    m, inp, hist, det, frames = MT, MT + 0x100, MT + 0x200, MT + 0x2000, MT + 0x4000
    emu.uc.mem_write(m, struct.pack("<II", inp, det) + b"\0" * 0x60)
    emu.uc.mem_write(m + 0x54, bytes([octave_flag]))
    emu.uc.mem_write(inp, struct.pack("<II", 0, hist))
    blob = bytearray(0x1000)
    struct.pack_into("<IIIII", blob, 0xDB8, frames, 1, 2, 0, 2)  # base, index 1, capacity 2, -, available 2
    emu.uc.mem_write(hist, bytes(blob))
    d = bytearray(0x1400)
    struct.pack_into("<I", d, 0x11EC, 2 if bass else 0)
    emu.uc.mem_write(det, bytes(d))
    fr = bytearray(4000)
    for f in (0, 1):  # frame 1 = current (history 0), frame 0 = one back
        base = f * 2000
        struct.pack_into("<f", fr, base + 0x700, level)
        struct.pack_into("<I", fr, base + 0xBC, len(peaks))
        for k, (b, s) in enumerate(peaks):
            struct.pack_into("<If", fr, base + 0x1C + 8 * k, b, s)
    emu.uc.mem_write(frames, bytes(fr))


MATCH_ALLOC = 0x8FB9C0  # the game allocator the stock matcher's vector uses
MATCH_FREES = (0x4E7FB9, 0x4E83B5, 0x4E8574)  # its `call eax` frees (memory manager vfunc +8, 3 args)


@contextmanager
def match_heap(emu: Emu):
    """The stock matcher's heap calls without the game's memory manager (TLS, locks): the allocator
    returns a bump buffer, the frees are skipped."""
    nxt = [MT + 0x10000]

    def alloc(uc, addr, size, user):
        n = uc.reg_read(UC_X86_REG_EAX)
        uc.reg_write(UC_X86_REG_EAX, nxt[0])
        nxt[0] += (n + 15) & ~15
        esp = uc.reg_read(UC_X86_REG_ESP)
        uc.reg_write(UC_X86_REG_EIP, struct.unpack("<I", uc.mem_read(esp, 4))[0])
        uc.reg_write(UC_X86_REG_ESP, esp + 4)

    def free(uc, addr, size, user):
        uc.reg_write(UC_X86_REG_ESP, uc.reg_read(UC_X86_REG_ESP) + 12)
        uc.reg_write(UC_X86_REG_EIP, addr + 2)

    hooks = [emu.uc.hook_add(UC_HOOK_CODE, alloc, begin=MATCH_ALLOC, end=MATCH_ALLOC)]
    hooks += [emu.uc.hook_add(UC_HOOK_CODE, free, begin=a, end=a) for a in MATCH_FREES]
    try:
        yield
    finally:
        for h in hooks:
            emu.uc.hook_del(h)


def run_long(emu: Emu, start: int, esp: int):
    emu.uc.reg_write(UC_X86_REG_ESP, esp)
    emu.uc.reg_write(UC_X86_REG_EBP, STACK + 0x81000)
    emu.uc.emu_start(start, RET_MAGIC, count=3_000_000)
    assert emu.uc.reg_read(UC_X86_REG_EIP) == RET_MAGIC, f"stopped at {emu.uc.reg_read(UC_X86_REG_EIP):#x}"
    return emu.uc.reg_read(UC_X86_REG_EAX) & 0xFF


def stock_match(emu: Emu, targets6: list[int], tol: int = 0, hist: int = 0) -> int:
    tg = MT + 0x6000
    emu.uc.mem_write(tg, struct.pack("<6i", *targets6))
    esp = STACK + 0x80000
    emu.uc.mem_write(esp, struct.pack("<IIIII", RET_MAGIC, MT, tg, tol, hist))
    with match_heap(emu):
        return run_long(emu, MATCH_FN, esp)


def port_match(emu: Emu, targets: list[int], tol: int = 0, hist: int = 0) -> int:
    tg = MT + 0x6000
    t8 = (targets + [-1] * 8)[:8]
    emu.uc.mem_write(tg, struct.pack("<8i", *t8))
    esp = STACK + 0x80000
    emu.uc.mem_write(esp, struct.pack("<IIIiII", RET_MAGIC, MT, tg, 8, tol, hist))
    return run_long(emu, emu.exports["RsxrNs_MatchPort"], esp)


def harmonics(midi: int, strength: float) -> list[tuple[int, float]]:
    # fundamental and the bins of partials 2-5 (+12, +19, +24, +28), decaying
    return [
        (midi + o, strength * w) for o, w in ((0, 1.0), (12, 0.6), (19, 0.4), (24, 0.3), (28, 0.2)) if midi + o < 128
    ]


def random_case(rng):
    n = rng.randint(1, 6)
    targets = [rng.randint(30, 76) for _ in range(n)]
    if rng.random() < 0.3 and n > 1:
        targets[rng.randrange(n)] = targets[0]  # duplicate
    slots = targets + [-1] * (6 - n)
    rng.shuffle(slots)
    peaks: dict[int, float] = {}
    for t in targets:
        if rng.random() < 0.8:  # played
            for b, s in harmonics(t, rng.uniform(0.2, 3.0)):
                peaks[b] = peaks.get(b, 0.0) + s
    for _ in range(rng.randint(0, 6)):  # noise
        b = rng.randint(20, 100)
        peaks[b] = peaks.get(b, 0.0) + rng.uniform(0.05, 1.5)
    plist = list(peaks.items())[:20]
    return slots, plist, rng.choice([0, 0, 1]), rng.choice([0, 1])


@pytest.mark.parametrize("seed", range(40))
def test_matcher_port_equals_stock_for_six_or_fewer_targets(emus, seed):
    import random

    rng = random.Random(seed)
    stock, patched = emus
    for case in range(10):
        slots, peaks, tol, hist = random_case(rng)
        level = rng.choice([-20.0, -20.0, -60.0]) if case else -20.0
        bass, octave_flag = rng.random() < 0.5, rng.choice([0, 1])
        for emu in (stock, patched):
            matcher_setup(emu, peaks, level, bass, octave_flag)
        want = stock_match(stock, slots, tol, hist)
        got = port_match(patched, slots, tol, hist)
        assert got == want, (seed, case, slots, peaks, tol, hist, bass, octave_flag)


@pytest.mark.parametrize("flag", [0, 1])
@pytest.mark.parametrize("bass", [False, True])
def test_matcher_port_octave_rule_equals_stock(emus, bass, flag):
    """The game passes an octave of which it hears one note only on a bass with the flag at matcher+54h set."""
    stock, patched = emus
    verdicts = {}
    for low in (30, 40):
        for targets in ([low, low + 12], [low + 12, low], [low, low + 11], [low, low + 12, low + 24]):
            for heard in range(len(targets)):
                for noise in (0.0, 2.0, 5.0):
                    for emu in emus:
                        matcher_setup(emu, [(targets[heard], 1.0), (70, noise)], bass=bass, octave_flag=flag)
                    slots = targets + [-1] * (6 - len(targets))
                    want = stock_match(stock, slots)
                    assert port_match(patched, slots) == want, (targets, heard, noise)
                    verdicts[tuple(targets), heard, noise] = want
    assert verdicts[(30, 42), 0, 0.0] == int(bass and flag)


@pytest.mark.parametrize(
    "chord", [[40, 47, 52, 55, 59, 64, 35], [40, 47, 52, 55, 59, 64, 35, 30]], ids=["7 notes", "8 notes"]
)
@pytest.mark.parametrize("missing,want", [(0, 1), (1, 1), (2, 1), (3, 0)])
def test_matcher_port_wide_chords_may_miss_two(emus, chord, missing, want):
    """[chords] wide_misses=2 (default): a 7/8-note chord passes with up to two notes missing (any
    string), not with three. The missing notes are ones no other chord note's partials cover."""
    _, patched = emus
    gone = [55, 35, 40][:missing]
    peaks = {}
    for t_ in chord:
        if t_ in gone:
            continue
        for b, s in harmonics(t_, 1.0)[:2]:
            peaks[b] = peaks.get(b, 0.0) + s
    matcher_setup(patched, list(peaks.items()))
    assert port_match(patched, chord) == want


def test_matcher_port_wide_misses_setting(emus):
    _, patched = emus
    chord = [40, 47, 52, 55, 59, 64, 35]
    peaks = {}
    for t_ in chord:
        for b, s in harmonics(t_, 1.0)[:2]:
            peaks[b] = peaks.get(b, 0.0) + s
    del peaks[35]  # the low B's fundamental missing (its octave 47 is also the chord's B2)
    var = patched.exports["g_rsxr_match_misses"]
    try:
        patched.uc.mem_write(var, struct.pack("<I", 0))  # every note required
        matcher_setup(patched, list(peaks.items()))
        assert port_match(patched, chord) == 0
        patched.uc.mem_write(var, struct.pack("<I", 1))
        assert port_match(patched, chord) == 1
    finally:
        patched.uc.mem_write(var, struct.pack("<I", 2))
    assert port_match(patched, chord[:6]) == 1


@pytest.mark.parametrize("seed", range(12))
def test_md1_up_to_six_targets_run_the_stock_body_on_the_compacted_array(emus, seed):
    """MD1 at 0x4E7B30 with an int32[8] holding at most six targets (holes anywhere) = stock 0x4E7B30
    with those targets compacted to int32[6]."""
    import random

    rng = random.Random(1000 + seed)
    stock, patched = emus
    for case in range(4):
        slots, peaks, tol, hist = random_case(rng)
        eight = slots + [-1, -1]
        rng.shuffle(eight)
        compact = [x for x in eight if x >= 0] + [-1] * (6 - sum(x >= 0 for x in eight))
        for emu in (stock, patched):
            matcher_setup(emu, peaks)
        want = stock_match(stock, compact, tol, hist)
        tg = MT + 0x6000
        patched.uc.mem_write(tg, struct.pack("<8i", *eight))
        esp = STACK + 0x80000
        patched.uc.mem_write(esp, struct.pack("<IIIII", RET_MAGIC, MT, tg, tol, hist))
        with match_heap(patched):
            got = run_long(patched, MATCH_FN, esp)
        assert got == want, (seed, case, eight, tol, hist)
        assert patched.uc.reg_read(UC_X86_REG_ESP) == esp + 4 + 16  # ret 10h


def md1_match(emu: Emu, eight: list[int], tol: int = 0, hist: int = 0) -> int:
    tg = MT + 0x6000
    emu.uc.mem_write(tg, struct.pack("<8i", *(eight + [-1] * 8)[:8]))
    esp = STACK + 0x80000
    emu.uc.mem_write(esp, struct.pack("<IIIII", RET_MAGIC, MT, tg, tol, hist))
    with match_heap(emu):
        return run_long(emu, MATCH_FN, esp)


@pytest.mark.parametrize(
    "chord,want_stock",
    [([23, 30], 0), ([23, 30, 35], 0), ([28, 35], 0), ([26, 33, 38, 43], 0)],
    ids=["B0+F#1", "B0 triad", "E1+B1", "D1 four notes"],
)
def test_md1_low_chord_matches_the_lowest_note_on_its_octave(emus, chord, want_stock):
    """A chord of two or three notes whose lowest note is below E1 (28) passes with that note heard only at
    its octave; stock needs its fundamental. E1 and chords of four notes stay stock."""
    stock, patched = emus
    low = min(chord)
    peaks = {}
    for t_ in chord:
        for b, s in harmonics(t_, 1.0)[1 if t_ == low else 0 :]:
            peaks[b] = peaks.get(b, 0.0) + s
    for emu in (stock, patched):
        matcher_setup(emu, list(peaks.items()))
    assert stock_match(stock, (chord + [-1] * 6)[:6]) == want_stock
    assert md1_match(patched, chord) == (1 if low < 28 and len(chord) <= 3 else want_stock)
    peaks.pop(low + 12)  # the octave missing as well: not played
    for emu in (stock, patched):
        matcher_setup(emu, list(peaks.items()))
    assert md1_match(patched, chord) == stock_match(stock, (chord + [-1] * 6)[:6])


@pytest.mark.parametrize("sid", ["EV1", "EV2", "EV3", "EV4", "EV5"])
def test_ev_thunks_move_the_eval_targets_to_the_int32_8(emus, sid):
    _, patched = emus
    esp = STACK + 0x80000
    patched.uc.mem_write(esp, struct.pack("<II", 0x11111111, EXT_MEM + 0x2C))
    patched.run_to_callee(patched.hook_entry(sid), site_target(sid), {UC_X86_REG_ESP: esp})
    assert patched.uc.reg_read(UC_X86_REG_ESP) == esp
    assert struct.unpack("<II", patched.read(esp, 8)) == (0x11111111, EXT_MEM + 0x284)


def test_cs1_clears_the_eval_tails(emus):
    ev = bytearray(0xC28)
    ev[0x284:0x2BC] = bytes(range(1, 0x39))
    stock, ours = run_ext_site(
        emus, "CS1", {UC_X86_REG_EAX: EXT_MEM, UC_X86_REG_ECX: 0, UC_X86_REG_EDX: 0xFFFFFFFF}, {EXT_MEM: bytes(ev)}
    )
    assert ours[0] == stock[0]
    _, patched = emus
    got = patched.read(EXT_MEM, 0xC28)
    assert struct.unpack("<ii", got[0x29C:0x2A4]) == (-1, -1)
    assert got[0x2A4:0x2AC] == bytes(8) and got[0x2AC:0x2B4] == b"\xff" * 8 and got[0x2B4:0x2BC] == bytes(8)
    assert got[0x284:0x29C] == bytes(range(1, 0x19))  # the template copy's midi[6] untouched
    assert got[0xC1C:0xC20] == b"\0\0\xff\xff"


@pytest.mark.parametrize("with_cn", [False, True])
def test_bt1_writes_the_eval_tails_and_returns(emus, with_cn):
    _, patched = emus
    t8, c8, ev = MT + 0x8000, MT + 0x9000, MT + 0xC000
    tpl = bytearray(0x80)
    tpl[0x48:0x50] = bytes([0, 2, 2, 0xFF, 0xFF, 0xFF, 0, 0xFF])
    tpl[0x50:0x58] = bytes([0xFF] * 6 + [1, 0xFF])
    struct.pack_into("<8i", tpl, 0x58, 40, 47, 52, -1, -1, -1, 35, -1)
    cn = bytearray(0x15A8)
    struct.pack_into("<8I", cn, 0x948, *([0] * 6 + [0x2004, 0]))
    cn[0x968:0x978] = b"\xff" * 16
    cn[0x96E] = 5
    patched.uc.mem_write(t8, bytes(tpl))
    patched.uc.mem_write(c8, bytes(cn))
    patched.uc.mem_write(ev, bytes(0xC28))
    ns_set(patched, [(NS_BEGIN, 1, t8, NS_BEGIN + 0x100, 1, c8, 2, 1)])
    ebp = STACK + 0x81000
    # [ebp] saved EBP, [ebp+4] return, [ebp+8] eval, [ebp+14h] template, [ebp+18h] ChordNotes; below: EDI ESI EBX
    patched.uc.mem_write(ebp, struct.pack("<7I", 0xEB0EB0, RET_MAGIC, ev, 0, 0, t8, c8 if with_cn else 0))
    esp = ebp - 12
    patched.uc.mem_write(esp, struct.pack("<III", 0xD1D1, 0x5151, 0xB0B0))
    try:
        patched.run(
            patched.mid_entries["BT1"],  # the mid-hook entry (the relocated epilogue ends in `ret 14h`)
            RET_MAGIC,
            {UC_X86_REG_ESP: esp, UC_X86_REG_EBP: ebp, UC_X86_REG_EBX: ev, UC_X86_REG_EAX: ev},
        )
    finally:
        ns_set(patched, [])
    assert patched.regs(UC_X86_REG_EAX, UC_X86_REG_EBX, UC_X86_REG_ESI, UC_X86_REG_EDI, UC_X86_REG_EBP) == (
        ev,
        0xB0B0,
        0x5151,
        0xD1D1,
        0xEB0EB0,
    )
    assert patched.uc.reg_read(UC_X86_REG_ESP) == ebp + 8 + 0x14
    got = patched.read(ev, 0xC28)
    assert struct.unpack("<ii", got[0x29C:0x2A4]) == (35, -1)
    assert got[0x2AC:0x2B0] == bytes([0, 0xFF, 1, 0xFF])
    if with_cn:
        assert struct.unpack("<II", got[0x2A4:0x2AC]) == (0x2004, 0) and got[0x2B0:0x2B4] == bytes(
            [5, 0xFF, 0xFF, 0xFF]
        )
    else:
        assert got[0x2A4:0x2AC] == bytes(8) and got[0x2B0:0x2B4] == b"\xff" * 4


# ---- capacity-sized frames: RQF / LUF grow the frame, RQT1 / RQT2 / RQP / LUT fill and pass the arrays --------
CAP = capacity.CAPACITY
T8_FRETS, T8_MIDI = 0x48, 0x48 + 2 * CAP  # nslot.h kT8Frets, kT8Midi
REQ_TARGETS, REQ_PAIRS, LUA_TARGETS = 0x38 + 12 * CAP, 0x38 + 8 * CAP, 0x24 + 4 * CAP  # request.h


@pytest.mark.parametrize(("sid", "extra"), [("RQF", 12 * CAP), ("LUF", 4 * CAP)])
def test_frame_hooks_grow_the_stock_frame(emus, sid, extra):
    stock, ours = run_ext_site(emus, sid, {}, {}, flags=True)
    regs = list(ours[0])
    esp_at = ALL_REGS.index(UC_X86_REG_ESP)
    assert regs[esp_at] == stock[0][esp_at] - extra
    regs[esp_at] = stock[0][esp_at]
    assert tuple(regs) == stock[0] and ours[1] == stock[1]


def request_setup(emu: Emu, path: int, bass: int, midi: list[int], frets: list[int]) -> tuple[int, int]:
    req, t8 = MT + 0xA000, MT + 0xA100
    blob = bytearray(0x30)
    struct.pack_into("<I", blob, 0x1C, t8)
    struct.pack_into("<I", blob, 0x24, path)
    blob[0x28] = bass
    emu.uc.mem_write(req, bytes(blob))
    tpl = bytearray(b"\xcd" * 0x100)
    tpl[T8_FRETS : T8_FRETS + CAP] = bytes(frets)
    struct.pack_into(f"<{CAP}i", tpl, T8_MIDI, *midi)
    emu.uc.mem_write(t8, bytes(tpl))
    return req, t8


@pytest.mark.parametrize("sid", ["RQT1", "RQT2"])
@pytest.mark.parametrize(("path", "bass", "octave"), [(0, 1, 0), (2, 0, 0), (2, 1, 12)])
def test_request_targets_come_from_the_t8(emus, sid, path, bass, octave):
    _, patched = emus
    midi = [40 + 5 * i if i % 3 != 1 else -1 for i in range(CAP)]
    req, _ = request_setup(patched, path, bass, midi, [0xFF] * CAP)
    esp, ebp = STACK + 0x80000, STACK + 0x81000
    patched.uc.mem_write(esp, struct.pack("<II", 0x11111111, ebp - 0x1C))
    patched.run_to_callee(
        patched.hook_entry(sid), site_target(sid), {UC_X86_REG_ESP: esp, UC_X86_REG_EBP: ebp, UC_X86_REG_ESI: req}
    )
    assert patched.uc.reg_read(UC_X86_REG_ESP) == esp
    assert struct.unpack("<II", patched.read(esp, 8)) == (0x11111111, ebp - REQ_TARGETS)
    want = [m if m == -1 else m + octave for m in midi]
    assert list(struct.unpack(f"<{CAP}i", patched.read(ebp - REQ_TARGETS, 4 * CAP))) == want


def test_request_pairs_come_from_the_t8_frets(emus):
    _, patched = emus
    frets = [(0, 0xFF, 25, 26, 5, 0x80, 12, 3, 7, 0xFF)[i % 10] for i in range(CAP)]
    req, _ = request_setup(patched, 0, 0, [-1] * CAP, frets)
    esp, ebp = STACK + 0x80000, STACK + 0x81000
    patched.uc.mem_write(esp, struct.pack("<III", 0x11111111, 0x2222, ebp - 0x34))
    patched.run_to_callee(
        patched.hook_entry("RQP"), site_target("RQP"), {UC_X86_REG_ESP: esp, UC_X86_REG_EBP: ebp, UC_X86_REG_ESI: req}
    )
    assert struct.unpack("<III", patched.read(esp, 12)) == (0x11111111, 0x2222, ebp - REQ_PAIRS)
    want = []
    for i, f in enumerate(frets):
        want += [i, f] if f < 0x1A else [-1, -1]
    assert list(struct.unpack(f"<{2 * CAP}i", patched.read(ebp - REQ_PAIRS, 8 * CAP))) == want


def test_lua_targets_extend_the_six_arguments(emus):
    _, patched = emus
    esp, ebp = STACK + 0x80000, STACK + 0x81000
    six = [40, 45, -1, 55, 0, 64]
    patched.uc.mem_write(ebp - 0x20, struct.pack("<6i", *six))
    patched.uc.mem_write(esp, struct.pack("<II", 0x11111111, ebp - 0x20))
    patched.run_to_callee(patched.hook_entry("LUT"), site_target("LUT"), {UC_X86_REG_ESP: esp, UC_X86_REG_EBP: ebp})
    assert struct.unpack("<II", patched.read(esp, 8)) == (0x11111111, ebp - LUA_TARGETS)
    got = struct.unpack(f"<{CAP}i", patched.read(ebp - LUA_TARGETS, 4 * CAP))
    assert list(got) == six + [-1] * (CAP - 6)
    assert struct.unpack("<6i", patched.read(ebp - 0x20, 24)) == tuple(six)  # the stock six untouched


def test_lua_binding_passes_the_capacity_targets_end_to_end(emus):
    """The patched 0x402100 from its entry to the chord wrapper: LUF grows the frame, LUT passes targets[capacity]."""
    _, patched = emus
    esp = STACK + 0x80000
    # ret, matcher, then targets 0, 2, 4, 5 on the stack; ECX = target 1, EDX = target 3 (stock stores at 0x402110)
    patched.uc.mem_write(esp, struct.pack("<6I", 0x11111111, 0x77, 40, 45, 50, 55))
    start = site_va("LUF") - 3
    patched.run_to_callee(start, site_target("LUT"), {UC_X86_REG_ESP: esp, UC_X86_REG_ECX: 0x99, UC_X86_REG_EDX: 64})
    ebp = esp - 4
    sp = patched.uc.reg_read(UC_X86_REG_ESP)
    assert sp == ebp - LUA_TARGETS - 8 - 4 - 4  # the extra frame, two floats, the argument, the return address
    ptr = struct.unpack("<I", patched.read(sp + 4, 4))[0]
    assert ptr == ebp - LUA_TARGETS
    assert list(struct.unpack(f"<{CAP}i", patched.read(ptr, 4 * CAP))) == [40, 0x99, 64, 45, 50, 55] + [-1] * (CAP - 6)


def test_detect_request_passes_the_capacity_targets_end_to_end(emus):
    """The patched 0x7B8820 from its entry to the chord wrapper 0x4E9470 (no hammer-on or harmonic chord: no C8)."""
    _, patched = emus
    midi = [40 + 5 * i if i != 2 else -1 for i in range(CAP)]
    req, _ = request_setup(patched, 2, 1, midi, [0xFF] * CAP)
    flags = MT + 0xA400
    patched.uc.mem_write(flags, bytes(4))
    patched.uc.mem_write(req, struct.pack("<4I", 0, 0, 0, 0) + struct.pack("<iII", -1, 0x5555, flags))
    patched.uc.mem_write(req + 0x20, bytes(4))  # no ChordNotes
    patched.uc.mem_write(MT + 0xA100, bytes(4))  # T8 dword 0: no technique bits
    esp = STACK + 0x80000
    patched.uc.mem_write(esp, struct.pack("<I", 0x11111111))
    start = site_va("RQF") - 3
    patched.run_to_callee(start, site_target("RQT2"), {UC_X86_REG_ESP: esp, UC_X86_REG_ESI: req})
    ebp = esp - 4
    sp = patched.uc.reg_read(UC_X86_REG_ESP)
    ptr = struct.unpack("<I", patched.read(sp + 4, 4))[0]
    assert ptr == ebp - REQ_TARGETS
    assert list(struct.unpack(f"<{CAP}i", patched.read(ptr, 4 * CAP))) == [m if m == -1 else m + 12 for m in midi]
    assert sp == ebp - 0x38 - 12 * CAP - 8 - 8 - 4 - 4  # extra frame, EBX/EDI, two floats, argument, return


@pytest.mark.parametrize("flag", [0, 1])
@pytest.mark.parametrize("low", [23, 30])  # below E1 the port judges the chord, above it the stock body does
@pytest.mark.parametrize("sound", [(1.0, 0.0), (0.0, 1.0), (1.0, 0.6), (0.6, 1.0)])
def test_bass_octave_does_not_depend_on_the_low_b(emus, flag, low, sound):
    """An octave whose lower note is on the low B (slot 4) gets the verdict of the same octave on the E and D strings.
    On the four stock strings the order still counts, as in the unpatched game."""
    stock, patched = emus
    heard = [(note, level) for note, level in zip((low, low + 12), sound, strict=True) if level]
    on_stock_strings = [low, -1, low + 12, -1, -1, -1]
    on_low_b = [-1, low + 12, -1, -1, low, -1]
    higher_first = [low + 12, -1, low, -1, -1, -1]

    for e in emus:
        matcher_setup(e, heard, bass=True, octave_flag=flag)

    for tol in (0, 1):
        assert md1_match(patched, on_low_b, tol) == md1_match(patched, on_stock_strings, tol)

        if low >= 28:
            assert md1_match(patched, on_stock_strings, tol) == stock_match(stock, on_stock_strings, tol)
            assert md1_match(patched, higher_first, tol) == stock_match(stock, higher_first, tol)
