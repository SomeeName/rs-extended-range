"""The song load fix (src/features/songload/) run on the game's own load functions of both builds.

The main thread's song load, the chart callback and the bank callback run from the unpacked game image. Everything they
call is replaced by a small stand-in. The two callbacks belong to other threads in the game, so the test stops the main
thread at a chosen point and runs a callback there on its own stack. Every order is tried.
"""

from __future__ import annotations

import itertools
import struct
import sys
from pathlib import Path

import pefile
import pytest
from unicorn import UC_ARCH_X86, UC_HOOK_CODE, UC_HOOK_MEM_READ, UC_HOOK_MEM_WRITE, UC_MODE_32, UC_PROT_ALL, Uc
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EDX, UC_X86_REG_EIP, UC_X86_REG_ESP

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from emu_common import SITES, dll_image, load_dll  # noqa: E402
from emu_harness import CODE, DATA, STACK, build_mid_entry, install_teb  # noqa: E402
from game_requirements import requires_emu  # noqa: E402
from rsxrlib import game_files  # noqa: E402
from rsxrlib.pe import text_section  # noqa: E402
from rsxrlib.sitetable import load, parse_pattern  # noqa: E402
from sitecheck import find_all  # noqa: E402

BUILDS = {"sept": game_files.UNPACKED_EXE, "lp": game_files.LP_UNPACKED_EXE}
IDS = {
    "SongLoadStart": 0x568D36,
    "SongBankState": 0x568D71,
    "SongBankResult": 0x568D8E,
    "SongBankLast": 0x568E29,
    "SongChartFailed": 0x568C44,
}
# September 2022 addresses. Both builds have the same code here, so Learn & Play differs only by one distance.
LOAD, CHART_DONE, BANK_DONE = 0x568CA0, 0x568AE0, 0x568E00
CHART_REQUESTED, BANK_REQUESTED = 0x568D56, 0x568D8E  # the main thread is back from each request
FINISH = 0x568E44  # a call of 0x5690E0, which completes the song and crashes without a chart

PAGE = 0x1000
JOB, ENTRY, MANAGER, CHART = (DATA + i * PAGE for i in range(4))
STOP = CODE + 0x800
MAIN_STACK, THREAD_STACK = STACK + 0x40000, STACK + 0x80000
LOADED, LOADING, REFUSED, NOT_LOADED = 3, 2, -1, 0
FAILED_LINE = b"song load: the chart '%s' could not be loaded, so this song cannot start\0"


class Game:
    """The song load of one build. bank_state is what the bank manager reports before the request, bank_result what the
    request returns."""

    def __init__(self, build: str, fixed: bool, bank_state=NOT_LOADED, bank_result=LOADING, chart_loads=True):
        pe = pefile.PE(str(BUILDS[build]), fast_load=True)
        self.text, self.text_va = text_section(pe)
        self.sites = {s.id: s for s in load(SITES)[1] if s.id in IDS}
        self.shift = self.find("SongLoadStart") - IDS["SongLoadStart"]
        self.finished: list[int] = []
        self.freed = 0
        self.logged: list[bytes] = []  # the charts the DLL logged as failed
        self.bad: list[str] = []
        self.uc = uc = Uc(UC_ARCH_X86, UC_MODE_32)
        base = pe.OPTIONAL_HEADER.ImageBase
        uc.mem_map(base, (pe.OPTIONAL_HEADER.SizeOfImage + PAGE - 1) & ~(PAGE - 1), UC_PROT_ALL)
        for s in pe.sections:
            uc.mem_write(base + s.VirtualAddress, bytes(s.get_data()[: s.Misc_VirtualSize]))
        for at in (STACK, DATA, CODE):
            uc.mem_map(at, 0x100000, UC_PROT_ALL)
        install_teb(uc)
        self.stand_ins(bank_state, bank_result, chart_loads)
        self.put(ENTRY + 0x24, b"song_lead")
        self.put(ENTRY + 0x34, struct.pack("<II", ENTRY + 0x24 + len("song_lead"), ENTRY + 0x34))
        if fixed:
            self.install()
        uc.hook_add(UC_HOOK_MEM_READ | UC_HOOK_MEM_WRITE, self.on_job_access, begin=JOB, end=JOB + 15)

    def find(self, sid: str) -> int:
        site = self.sites[sid]
        hits = find_all(self.text, parse_pattern(site.pattern))
        assert len(hits) == 1, sid
        return self.text_va + hits[0] + site.offset

    def put(self, at: int, data: bytes):
        self.uc.mem_write(at, data)

    def u32(self, at: int) -> int:
        return struct.unpack("<I", self.uc.mem_read(at, 4))[0]

    def reg(self, name: int) -> int:
        return self.uc.reg_read(name)

    def stand_in(self, call: int, pops: int, action=None):
        """Replaces what the call at `call` (September 2022 address) goes to with `action` and a return."""
        call += self.shift
        code = bytes(self.uc.mem_read(call, 6))
        if code[:2] == b"\xff\x15":
            at = CODE + 0x1000 + (call & 0xFFF) * 16
            self.put(struct.unpack("<I", code[2:])[0], struct.pack("<I", at))
        else:
            assert code[0] == 0xE8, hex(call)
            at = (call + 5 + struct.unpack("<i", code[1:5])[0]) & 0xFFFFFFFF
        self.put(at, b"\xc2" + struct.pack("<H", pops) if pops else b"\xc3")

        def run(uc, address, size, user):
            value = action() if action else None
            if value is not None:
                uc.reg_write(UC_X86_REG_EAX, value & 0xFFFFFFFF)

        self.uc.hook_add(UC_HOOK_CODE, run, begin=at, end=at)

    def stand_ins(self, bank_state, bank_result, chart_loads):
        # Win32 and the C runtime
        for call in (0x568AFB, 0x568C58):  # lock, unlock
            self.stand_in(call, 4)
        self.stand_in(0x568B01, 0, lambda: 1)  # thread id
        for call in (0x568B51, 0x568B6C):  # reference count up and down, the chart always keeps one
            self.stand_in(call, 4, lambda: 1)
        self.stand_in(0x568CD2, 0, lambda: JOB)
        self.stand_in(0x568C90, 0, self.on_free)
        # the main thread's song load
        self.stand_in(0x568D3C, 8)
        self.stand_in(0x568D51, 8)  # chart request
        self.stand_in(0x568D59, 0)
        self.stand_in(0x568D65, 0)
        self.stand_in(0x568D6C, 4, lambda: bank_state)
        self.stand_in(0x568D89, 12, lambda: bank_result)
        self.stand_in(0x568D9E, 0)  # stack cookie check
        # the callbacks
        self.stand_in(0x568B30, 0, lambda: CHART)
        self.stand_in(0x568B3E, 0, lambda: CHART)
        self.stand_in(0x568B5B, 4, lambda: int(chart_loads))
        self.stand_in(0x568BE8, 8)
        self.stand_in(0x568C1A, 4)
        self.stand_in(FINISH, 4, self.on_finish)
        destroy = CODE + 0x900  # the chart's second virtual function
        self.put(destroy, b"\xc3")
        self.put(CHART, struct.pack("<I", CHART + 0x100))
        self.put(CHART + 0x100, struct.pack("<II", destroy, destroy))

    def on_free(self):
        assert self.u32(self.reg(UC_X86_REG_ESP) + 4) == JOB
        self.freed += 1

    def on_finish(self):
        chart = self.u32(self.reg(UC_X86_REG_ESP) + 4)
        self.finished.append(chart)
        if not chart:
            self.bad.append("song finished without a chart")

    def on_job_access(self, uc, access, address, size, value, user):
        if self.freed:
            self.bad.append(f"job used after it was freed (+{address - JOB:X}h)")

    def catch_log(self, callback: int):
        """RsxrLog needs Win32, so SongChartFailed's call of it is recorded and skipped."""
        lines = [address + data.index(FAILED_LINE) for address, data in dll_image()[2] if FAILED_LINE in data]
        assert len(lines) == 1

        def run(uc, address, size, user):
            esp = self.reg(UC_X86_REG_ESP)
            if uc.mem_read(address, 1)[0] == 0xE8 and self.u32(esp) == lines[0]:
                self.logged.append(bytes(uc.mem_read(self.u32(esp + 4), 64)).split(b"\0")[0])
                uc.reg_write(UC_X86_REG_EIP, address + size)

        self.uc.hook_add(UC_HOOK_CODE, run, begin=callback, end=callback + 0x100)

    def install(self, on=1):
        exports = load_dll(self.uc)
        self.catch_log(exports["Rsxr_Mid_SongChartFailed"])
        self.put(exports["g_rsxr_song_load_fix"], struct.pack("<I", on))
        self.put(exports["g_rsxr_song_bank_done"], struct.pack("<I", BANK_DONE + self.shift))
        self.put(exports["g_rsxr_song_bank_last"], struct.pack("<I", IDS["SongBankLast"] + 6 + self.shift))
        for i, sid in enumerate(IDS):
            site, va = self.sites[sid], self.find(sid)
            entry = build_mid_entry(self.uc, exports, site, va, 0, CODE + 0x20000 + i * 0x200, MAIN_STACK, STOP)
            self.put(va, b"\xe9" + struct.pack("<i", entry - (va + 5)))

    def run(self, start: int, until: int):
        self.uc.emu_start(start, until, count=200000)
        assert self.reg(UC_X86_REG_EIP) == until

    def callback(self, which: str):
        """Runs a callback of another thread to its end while the main thread stands still."""
        main = self.uc.context_save()
        args = (0, JOB, 0) if which == "chart" else (0, 1, JOB)
        self.put(THREAD_STACK, struct.pack("<4I", STOP, *args))
        self.uc.reg_write(UC_X86_REG_ESP, THREAD_STACK)
        self.run((CHART_DONE if which == "chart" else BANK_DONE) + self.shift, STOP)
        self.uc.context_restore(main)

    def load_song(self, after_chart_request=(), after_bank_request=(), afterwards=()):
        """The callbacks that run at each point, in their order."""
        self.put(MAIN_STACK, struct.pack("<I", STOP))
        self.uc.reg_write(UC_X86_REG_ESP, MAIN_STACK)
        self.uc.reg_write(UC_X86_REG_ECX, MANAGER)
        self.uc.reg_write(UC_X86_REG_EDX, ENTRY)
        at = LOAD + self.shift
        for stop, callbacks in ((CHART_REQUESTED, after_chart_request), (BANK_REQUESTED, after_bank_request)):
            if callbacks:
                self.run(at, stop + self.shift)
                at = stop + self.shift
                for which in callbacks:
                    self.callback(which)
        self.run(at, STOP)
        for which in afterwards:
            self.callback(which)

    def failed(self) -> bool:
        return self.uc.mem_read(ENTRY + 0x1E0, 1)[0] == 1


# Every order of the two callbacks. The bank callback can only come after the bank request.
ORDERS = [
    {"after_chart_request": ("chart",), "after_bank_request": ("bank",)},
    {"after_chart_request": ("chart",), "afterwards": ("bank",)},
    {"after_bank_request": ("chart", "bank")},
    {"after_bank_request": ("bank", "chart")},
    {"after_bank_request": ("chart",), "afterwards": ("bank",)},
    {"after_bank_request": ("bank",), "afterwards": ("chart",)},
    {"afterwards": ("chart", "bank")},
    {"afterwards": ("bank", "chart")},
]
# (bank state, request result) and where the chart callback runs. A bank that is there already gets no request.
NO_BANK_CALLBACK = [
    *itertools.product([(LOADED, NOT_LOADED), (LOADING, NOT_LOADED)], ["after_chart_request", "afterwards"]),
    *itertools.product(
        [(NOT_LOADED, REFUSED), (NOT_LOADED, NOT_LOADED)], ["after_chart_request", "after_bank_request", "afterwards"]
    ),
]


def order_name(order) -> str:
    return "-".join(f"{point}:{'+'.join(parts)}" for point, parts in order.items())


@pytest.fixture(params=BUILDS)
def build(request):
    if not BUILDS[request.param].exists():
        pytest.skip(f"needs the {request.param} unpacked image")
    return request.param


@requires_emu
@pytest.mark.parametrize("order", ORDERS, ids=order_name)
def test_song_finishes_exactly_once_in_every_order(build, order):
    game = Game(build, fixed=True)
    game.load_song(**order)
    assert not game.bad
    assert game.finished == [CHART]
    assert game.freed == 1
    assert not game.failed() and not game.logged


@requires_emu
@pytest.mark.parametrize("order", ORDERS, ids=order_name)
def test_failed_chart_never_finishes_the_song(build, order):
    game = Game(build, fixed=True, chart_loads=False)
    game.load_song(**order)
    assert not game.bad
    assert game.finished == []
    assert game.freed == 0
    assert game.failed() and game.logged == [b"song_lead"]


@requires_emu
@pytest.mark.parametrize("bank, point", NO_BANK_CALLBACK)
@pytest.mark.parametrize("loads", [True, False])
def test_song_without_a_bank_callback(build, bank, point, loads):
    """The bank is there already or its request was refused, so only the chart callback comes."""
    state, result = bank
    game = Game(build, fixed=True, bank_state=state, bank_result=result, chart_loads=loads)
    game.load_song(**{point: ("chart",)})
    assert not game.bad
    assert game.finished == ([CHART] if loads else [])
    assert game.freed == int(loads)
    assert game.failed() != loads


@requires_emu
def test_stock_game_has_the_race(build):
    """The same orders without the fix. This shows that the test would see the crash and the endless loading."""
    outcomes = {}
    for order in ORDERS:
        game = Game(build, fixed=False)
        game.load_song(**order)
        outcomes[order_name(order)] = (bool(game.bad), game.finished)
    # The crash of 2026-12-21: the bank finished before the main thread counted it.
    assert outcomes["after_bank_request:bank-afterwards:chart"][1][0] == 0
    assert outcomes["after_bank_request:bank+chart"][1][0] == 0
    # The chart finished the song alone, so the bank callback uses a freed job.
    assert outcomes["after_bank_request:chart+bank"][0]
    # The usual orders work.
    assert outcomes["afterwards:chart+bank"] == (False, [CHART])
    assert outcomes["afterwards:bank+chart"] == (False, [CHART])


@requires_emu
def test_stock_game_crashes_on_a_failed_chart(build):
    game = Game(build, fixed=False, chart_loads=False)
    game.load_song(afterwards=("chart", "bank"))
    assert game.finished == [0]


@requires_emu
@pytest.mark.parametrize("loads", [True, False])
@pytest.mark.parametrize("order", ORDERS, ids=order_name)
def test_hooks_with_the_fix_off_behave_like_the_stock_game(build, order, loads):
    stock = Game(build, fixed=False, chart_loads=loads)
    hooked = Game(build, fixed=False, chart_loads=loads)
    hooked.install(on=0)
    for game in (stock, hooked):
        game.load_song(**order)
    assert (hooked.finished, hooked.freed, hooked.failed()) == (stock.finished, stock.freed, stock.failed())
    assert hooked.u32(JOB + 0xC) == stock.u32(JOB + 0xC)


@requires_emu
def test_sites_and_the_unlock_target(build):
    game = Game(build, fixed=False)
    for sid, va in IDS.items():
        assert game.find(sid) == va + game.shift
    # hooks.cpp continues at the target of the jne in front of SongBankLast: site + 6 + 42h.
    jne = game.uc.mem_read(IDS["SongBankLast"] - 2 + game.shift, 2)
    assert jne[0] == 0x75 and jne[1] == 6 + 0x42
