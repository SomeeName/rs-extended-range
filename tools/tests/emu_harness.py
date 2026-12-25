"""Shared Unicorn harness of the emulator tests: run the RSXR stubs in Unicorn on the game snapshot and compare them with stock code.

Two emulators share the same setup; only the patched one has the code sites rewritten exactly as the DLL does
(jmp/rel32/call into the DLL's stubs, resume/target variables set, ref variables bound to the dword at their site).
S1 and S4 call C code that uses the side store: test_emu_stubs_misc.py (S1) and test_midhook_calls.py (S4) run them
with that call replaced, and tests/pitch/test_mode.cpp tests the C code. The diagnostic logger calls (D1 in
R2, D2, D3, D5) are neutralised (see VOID_C_CALLS, VOID_C_EXPORTS); the C loggers themselves are covered by
test_diag.cpp.

On Windows, pytest's faulthandler prints "Windows fatal exception: access violation" during the
first Uc.mem_map: a first-chance exception Unicorn 2.1.4 raises and handles internally (it shows
up in a bare script too). It is not a test failure.
"""

from __future__ import annotations

import struct
import sys
from contextlib import contextmanager
from functools import lru_cache

import capstone
import pytest
from unicorn import (
    UC_ARCH_X86,
    UC_HOOK_CODE,
    UC_HOOK_MEM_FETCH_UNMAPPED,
    UC_HOOK_MEM_READ_UNMAPPED,
    UC_HOOK_MEM_WRITE_UNMAPPED,
    UC_MODE_32,
    UC_PROT_ALL,
    Uc,
    UcError,
)
from unicorn.x86_const import (
    UC_X86_REG_EAX,
    UC_X86_REG_EBP,
    UC_X86_REG_EBX,
    UC_X86_REG_ECX,
    UC_X86_REG_EDI,
    UC_X86_REG_EDX,
    UC_X86_REG_EFLAGS,
    UC_X86_REG_EIP,
    UC_X86_REG_ESI,
    UC_X86_REG_ESP,
    UC_X86_REG_FP0,
    UC_X86_REG_FPSW,
    UC_X86_REG_FS,
    UC_X86_REG_GDTR,
    UC_X86_REG_SS,
    UC_X86_REG_DS,
    UC_X86_REG_ES,
)

from rsxrlib import game_files
import sitecheck
from rsxrlib import sitetable
from emu_common import DLL, EXE, REPO, ROOT, SITES, load_dll, sites as emu_sites
from game_requirements import require
from hook_rows import MODES, read_rows

SNAPSHOT = game_files.SNAPSHOT
sys.path.insert(0, str(game_files.SCRIPTS))

STACK = 0x5D000000  # free in the snapshot (checked when the base address was chosen)
DATA = 0x5D100000
CODE = 0x5D200000  # helper code: fstp dword [DATA_OUT]
DATA_OUT = 0x5D1F0000
RET_MAGIC = 0x5D2F0000
TEB = 0x5D300000  # fake TEB page (fs base), see Emu.__init__
FLAGS_MASK = 0x8D5  # CF PF AF ZF SF OF

# Stubs whose C calls are diagnostics only (D2, D3, D5 -> Rsxr_Diag*: void cdecl loggers; R2's D1 logger is in
# VOID_C_EXPORTS). The loggers need Win32 imports the emulator does not provide, so their entries are replaced with
# `ret`; the stubs' own pushad / pushfd / push / call / stack restore / popfd / popad still run.
HAVE_DIAG = any(s.id == "D2" for s in sitetable.load(REPO / "sites.json")[1])  # private extras; not in the public tree
VOID_C_CALLS = ("D2", "D3", "D5") if HAVE_DIAG else ()
# The hooks as the DLL registers them (hook_rows.py), by site id.
HOOKS = read_rows()
# The callback of every mid-hook: the after callback of a Wrap site, or its before callback when it has no other.
MID_CALLBACKS = {sid: row.callback or row.before for sid, row in HOOKS.items() if row.callback or row.before}
CALL_AFTER = {sid for sid, row in HOOKS.items() if row.after}
# Wrap sites: (stack argument dwords, bytes the callee pops, scratch bytes, before callback, after callback).
CALL_WRAP = {sid: (*row.wrap, row.before, row.callback) for sid, row in HOOKS.items() if row.wrap}
# test_midhook_emu.py checks the light callbacks for x87/MMX/SSE code and the sse ones for x87/MMX code.
LIGHT_CALLBACKS = {sid for sid, row in HOOKS.items() if MODES[row.mode] == "Light"}
SSE_CALLBACKS = {sid for sid, row in HOOKS.items() if MODES[row.mode] == "Sse"}
REF_VARS = {sid: row.ref for sid, row in HOOKS.items() if row.ref}


def mid_mode(sid: str) -> int:
    """The builders' mode argument of a site: 0 full, 1 light, 2 sse (RsxrMid::Mode)."""
    return HOOKS[sid].mode


JMP_BUILDERS = ("RsxrMid_Build", "RsxrMid_BuildLight", "RsxrMid_BuildSse")  # by mode

# Void cdecl loggers called by stubs that also call testable C code (NG9 -> Rsxr_NeckRow6N runs for
# real, its once-per-song logger Rsxr_NeckLog needs Win32 and is replaced with `ret`).
VOID_C_EXPORTS = ("Rsxr_NeckLog", "Rsxr_String7LogMask", "Rsxr_HeadLog", "Rsxr_DiagNoteHead", "RsxrPitch_FloorLog")
# Win32 calls replaced with `xor eax, eax; ret`: a log line, and the clock check of GridBuild (0: keep waiting).
ZERO_C_EXPORTS = ("RsxrSong_Note", "RsxrPublish_GridWait")
ALL_REGS = (
    UC_X86_REG_EAX,
    UC_X86_REG_EBX,
    UC_X86_REG_ECX,
    UC_X86_REG_EDX,
    UC_X86_REG_ESI,
    UC_X86_REG_EDI,
    UC_X86_REG_EBP,
    UC_X86_REG_ESP,
)
CS = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)


TEXT_VA, TEXT_SIZE = 0x401000, 0xCB503C


@lru_cache(maxsize=1)
def snapshot():
    """The 700 MB memory snapshot, loaded once for all tests. Without it (CI, RSXR_GAME_FILES), a skip, or a failure
    with RSXR_REQUIRE_GAME_FILES=1 (game_requirements.py)."""
    require("snapshot")

    from resolve_imports import Memory

    return Memory()


@lru_cache(maxsize=1)
def game_text() -> bytes:
    """Unpacked .text (file offset == RVA in Rocksmith2014.unpacked.exe). Without the exe, a skip: of the test, or of
    the whole module when it resolves sites while pytest imports it (the shared guard, game_requirements.require)."""
    require("exe")
    return EXE.read_bytes()[TEXT_VA - 0x400000 : TEXT_VA - 0x400000 + TEXT_SIZE]


@lru_cache(maxsize=None)
def site_va(sid: str) -> int:
    sites = emu_sites()
    s = next(x for x in sites if x.id == sid)
    ok, msg, va, _ = sitecheck.check_site(game_text(), TEXT_VA, s)
    assert ok, f"{sid}: {msg}"
    return va


@lru_cache(maxsize=None)
def site_target(sid: str) -> int:
    """The site's original branch target (its continuation), as Rsxr_Startup binds g_rsxr_target_<id>."""
    sites = emu_sites()
    s = next(x for x in sites if x.id == sid)
    ok, msg, _, target = sitecheck.check_site(game_text(), TEXT_VA, s)
    assert ok and target, f"{sid}: {msg}"
    return target


def wrap_builder_args(exports, sid: str, va: int, callee: int | None, source: int, out: int, mode: int) -> tuple:
    """RsxrMid_BuildWrap's arguments for Wrap site `sid` (CALL_WRAP) at `out`: a call site's callee, or (callee None) a
    function entry whose prologue bytes are at `source` (length from sites.json)."""
    nargs, pops, locals_, before, after = CALL_WRAP[sid]
    length = 5 if callee is not None else next(s for s in emu_sites() if s.id == sid).length
    callbacks = tuple(exports[name] if name else 0 for name in (before, after))
    return (
        out,
        256,
        out,
        callee or 0,
        0 if callee is not None else source,
        va,
        length,
        *callbacks,
        nargs,
        pops,
        locals_,
        int(mode),
    )


def build_mid_entry(uc, exports, site, va: int, target: int, out: int, esp: int, ret: int) -> int:
    """Build the mid-hook entry of `site` (MID_CALLBACKS) at `out` with the DLL's own emitter, as Rsxr_Startup does
    (mode / call placement from mid_mode / CALL_AFTER); `esp` / `ret` are a free stack and a stop address."""
    callback = exports[MID_CALLBACKS[site.id]]
    if site.id in CALL_WRAP:
        callee = target if site.kind == "call" else None
        args = (ret, *wrap_builder_args(exports, site.id, va, callee, va, out, mid_mode(site.id)))
        builder = "RsxrMid_BuildWrap"
    elif site.kind == "call":
        args = (ret, out, 256, va, target, out, callback, mid_mode(site.id), int(site.id in CALL_AFTER))
        builder = "RsxrMid_BuildCall"
    else:
        # a jmp_atomic8 site replays its whole `expect` span (startup's PrepareMid), the 5-byte jmp ends inside it
        args = (ret, out, 256, va, va, len(site.expect), out, callback)
        builder = JMP_BUILDERS[mid_mode(site.id)]
    uc.mem_write(esp, struct.pack(f"<{len(args)}I", *args))
    uc.reg_write(UC_X86_REG_ESP, esp)
    uc.emu_start(exports[builder], ret, count=50000)
    assert uc.reg_read(UC_X86_REG_EIP) == ret and uc.reg_read(UC_X86_REG_EAX) > 0, f"mid-hook rejected {site.id}"
    return out


def _callins() -> dict[str, tuple[str, int, int]]:
    """Every call-in entry the DLL defines (`RsxrMid::CallIn g_rsxr_callin_<name>{&callback, Mode::..., argBytes}` in
    src/): name -> (callback, mode 0 full / 1 light / 2 sse, argBytes), read from the C++ so the tests cannot drift from it."""
    import re

    out = {}
    pattern = re.compile(r"RsxrMid::CallIn g_rsxr_callin_(\w+)\{&(\w+), RsxrMid::Mode::(Full|Light|Sse)(?:, (\d+))?\};")
    for path in sorted((REPO / "src").rglob("*.cpp")):
        for name, callback, mode, arg_bytes in pattern.findall(path.read_text(encoding="utf-8")):
            assert name not in out, f"g_rsxr_callin_{name} defined twice"
            out[name] = (callback, ("Full", "Light", "Sse").index(mode), int(arg_bytes or 0))
    return out


CALLINS = _callins()


def build_callin_entry(uc, exports, callback: str, mode: int, arg_bytes: int, out: int, esp: int, ret: int) -> int:
    """The call-in entry of `callback` at `out` with the DLL's RsxrMid_BuildCallIn; `esp` / `ret`: a free stack and a
    stop address."""
    uc.mem_write(esp, struct.pack("<7I", ret, out, 0x40, out, exports[callback], mode, arg_bytes))
    uc.reg_write(UC_X86_REG_ESP, esp)
    uc.emu_start(exports["RsxrMid_BuildCallIn"], ret, count=50000)
    assert uc.reg_read(UC_X86_REG_EIP) == ret and uc.reg_read(UC_X86_REG_EAX) == (18 if arg_bytes else 16), callback
    return out


def callin_entry(uc, exports, sym: str, out: int, esp: int, ret: int) -> int:
    """build_callin_entry for a call-in object (g_rsxr_callin_<name>, CALLINS), as CallIn::Entry() builds it."""
    return build_callin_entry(uc, exports, *CALLINS[sym.removeprefix("g_rsxr_callin_")], out, esp, ret)


def site_mid_entry(uc, exports, sid: str, out: int, esp: int, ret: int) -> int:
    """build_mid_entry for site `sid` of sites.json: what the game's jump at the site goes to (tests that enter a hook
    directly, in place of the naked stub they entered before the conversion). The site's bytes must be mapped."""
    sites = emu_sites()
    site = next(x for x in sites if x.id == sid)
    ok, msg, va, target = sitecheck.check_site(game_text(), TEXT_VA, site)
    assert ok, f"{sid}: {msg}"
    return build_mid_entry(uc, exports, site, va, target, out, esp, ret)


def install_teb(uc) -> None:
    """A minimal TEB at TEB, so DLL code with MSVC __try frames can register SEH (fs:[0] = end of chain). Every
    mid-hook callback runs inside one (RsxrMid_Guard), so every machine that runs DLL code needs it."""
    try:
        uc.mem_map(TEB, 0x1000, UC_PROT_ALL)
    except UcError:
        pass  # already mapped by the caller's own layout
    uc.mem_write(TEB, struct.pack("<II", 0xFFFFFFFF, STACK + 0x100000) + struct.pack("<I", STACK))
    uc.mem_write(TEB + 0x18, struct.pack("<I", TEB))
    # 32-bit unicorn has no FS_BASE register: GDT entry 1 = flat-limit data segment at TEB.
    gdt = TEB + 0x800
    desc = 0xFFFF | (TEB & 0xFFFFFF) << 16 | 0x92 << 40 | 0xF << 48 | 0xC << 52 | (TEB >> 24) << 56
    flat = 0xFFFF | 0x92 << 40 | 0xF << 48 | 0xC << 52  # entry 2: flat data (SS/DS/ES)
    uc.mem_write(gdt + 8, struct.pack("<QQ", desc, flat))
    uc.reg_write(UC_X86_REG_GDTR, (0, gdt, 0x18 - 1, 0))
    uc.reg_write(UC_X86_REG_FS, 0x8)
    for seg in (UC_X86_REG_SS, UC_X86_REG_DS, UC_X86_REG_ES):
        uc.reg_write(seg, 0x10)


class Emu:
    native_pitch = False  # test_emu_pitch.py: also write the native pitch sites (P*)
    native_chordloops = False  # test_emu_chordloops.py: opt in to CL* (the game writes them with native strings)

    def __init__(self, patched: bool):
        self.mem = snapshot()
        self.uc = Uc(UC_ARCH_X86, UC_MODE_32)
        self.mapped: set[int] = set()
        for base in (STACK, DATA, CODE):
            self.uc.mem_map(base, 0x100000, UC_PROT_ALL)
        self.uc.hook_add(UC_HOOK_MEM_READ_UNMAPPED | UC_HOOK_MEM_WRITE_UNMAPPED | UC_HOOK_MEM_FETCH_UNMAPPED, self._map)
        self.uc.mem_write(CODE, bytes.fromhex("D9 1D") + struct.pack("<I", DATA_OUT))  # fstp dword [out]
        install_teb(self.uc)
        self.exports = load_dll(self.uc)
        for name in ZERO_C_EXPORTS:  # DLL-side, patched or not
            self.uc.mem_write(self.exports[name], bytes.fromhex("31 C0 C3"))  # xor eax, eax; ret
        if patched:
            self._patch()

    def _map(self, uc, access, address, size, value, user):
        import bisect

        i = bisect.bisect_right(self.mem.bases, address) - 1
        if i < 0:
            return False
        r = self.mem.regions[i]
        if not (r["base"] <= address < r["base"] + r["size"]) or r["base"] in self.mapped:
            return False
        uc.mem_map(r["base"], r["size"], UC_PROT_ALL)
        uc.mem_write(r["base"], self.mem.blob[r["offset"] : r["offset"] + r["size"]])
        self.mapped.add(r["base"])
        return True

    def _patch(self):
        # The native features (strings, fret grids, colours, tuner, pitch, publication) are off here, as when their
        # setup failed. The test_publish / test_tuner8 / test_fretgrid / test_nextgrid modules and the native sites of
        # test_emu_pitch.py and test_emu_chordloops.py cover them switched on.
        sites = emu_sites()
        self.mid_entries = {}
        for s in sites:
            if s.id not in HOOKS:  # no hook row (test_sitetable_real.py: only the [test] fast patches)
                continue
            if "native" in (s.strings, s.fretgrid, s.nextgrid, s.publish, s.tuner):
                continue
            if s.pitch == "native" and not self.native_pitch:
                continue
            if s.id.startswith("CL") and not self.native_chordloops:
                continue
            if s.id.startswith("CM"):  # the native colour ports
                continue
            if s.id.startswith("GK"):  # g_rsxr_clite = 0 (features/clite/clite.h)
                continue
            if s.id.startswith("TV"):  # [test] force_* off (features/testdrive/testdrive.h)
                continue
            self.write_site(s)
        for sid in VOID_C_CALLS:
            address = self.exports[MID_CALLBACKS[sid]] if sid in MID_CALLBACKS else self.exports[f"Rsxr_Stub_{sid}"]
            for callee in self._stub_calls(address, tail=sid in MID_CALLBACKS):
                self.uc.mem_write(callee, b"\xc3")  # cdecl void -> plain ret
        for name in VOID_C_EXPORTS:
            if name in self.exports or HAVE_DIAG:  # the diagnostics loggers are private extras
                self.uc.mem_write(self.exports[name], b"\xc3")
        # D2/D3/D5 are written, as with rsxr.ini [debug] diagnostics=1. With 0 the DLL leaves them unwritten and R2
        # skips its D1 call (the `diag` fixture flips the switch).
        self.set_diag(1)

    def write_site(self, s):
        """Write one site as the DLL does."""
        ok, msg, va, target = sitecheck.check_site(game_text(), TEXT_VA, s)
        assert ok, f"{s.id}: {msg}"
        if s.kind in sitetable.REF_KINDS:  # never written: the dword / callee goes to the variable
            self.uc.mem_write(self.exports[REF_VARS[s.id]], struct.pack("<I", target))
            return
        self.read(va, 1)  # map the page
        if s.kind == "bytes":  # in-place byte patch, no stub
            self.uc.mem_write(va, s.write)
            return
        if s.id in MID_CALLBACKS:
            stub = self._build_mid(s, va, target)
            self.mid_entries[s.id] = stub
        else:
            stub = self.exports[f"Rsxr_Stub_{s.id}"]
        if s.kind in ("jmp", "jmp_atomic8"):
            rel = stub - (va + 5)
            self.uc.mem_write(va, b"\xe9" + struct.pack("<i", rel) + b"\x90" * (s.length - 5))
        elif s.kind == "rel32":
            self.uc.mem_write(va, struct.pack("<i", stub - (va + 4)))
        elif s.kind == "call":
            self.uc.mem_write(va + 1, struct.pack("<i", stub - (va + 5)))
        if f"g_rsxr_resume_{s.id}" in self.exports:
            self.uc.mem_write(self.exports[f"g_rsxr_resume_{s.id}"], struct.pack("<I", va + s.length))
        if f"g_rsxr_target_{s.id}" in self.exports:
            self.uc.mem_write(self.exports[f"g_rsxr_target_{s.id}"], struct.pack("<I", target))

    def _build_mid(self, site, va, target):
        """Run the actual DLL emitter before patching the real game site."""
        out = CODE + 0x80000 + len(self.mid_entries) * 0x100
        return build_mid_entry(self.uc, self.exports, site, va, target, out, STACK + 0x70000, RET_MAGIC)

    def _stub_calls(self, stub: int, tail=False) -> list[int]:
        """Targets of the `call rel32` instructions in a naked stub. The Release DLL is linked
        without /INCREMENTAL, so exports and calls are direct (test_exports_are_direct)."""
        out = []
        for insn in CS.disasm(self.read(stub, 0x400), stub):
            if insn.bytes[0] == 0xCC:  # int3 padding after the naked function
                break
            if insn.bytes[0] == 0xE8 or (tail and insn.bytes[0] == 0xE9):
                out.append(insn.address + 5 + struct.unpack("<i", insn.bytes[1:5])[0])
        assert out, f"no call found in the stub at {stub:#x}"
        return out

    def read(self, va: int, n: int) -> bytes:
        try:
            return bytes(self.uc.mem_read(va, n))
        except Exception:
            self._map(self.uc, 0, va, n, 0, None)
            return bytes(self.uc.mem_read(va, n))

    def hook_entry(self, sid: str) -> int:
        """Where the game's patched jump / call of `sid` goes: its mid-hook entry or its naked stub."""
        return self.mid_entries.get(sid) or self.exports[f"Rsxr_Stub_{sid}"]

    def run_to_callee(self, start: int, callee: int, regs: dict[int, int]):
        """Run until the hooked code continues into `callee`. A code hook stops there (Unicorn bakes an `until` address
        into blocks it translated earlier, and a callee usually was), with the callee's cached block dropped."""
        hook = self.uc.hook_add(UC_HOOK_CODE, lambda uc, address, size, user: uc.emu_stop(), begin=callee, end=callee)
        self.uc.ctl_remove_cache(callee, callee + 1)  # a block translated before the hook would not call it
        try:
            for r, v in regs.items():
                self.uc.reg_write(r, v)
            self.uc.emu_start(start, 0xFFFFFFF0, count=50000)
        finally:
            self.uc.hook_del(hook)
        assert self.uc.reg_read(UC_X86_REG_EIP) == callee, f"stopped at {self.uc.reg_read(UC_X86_REG_EIP):#x}"

    def run(self, start: int, until: int, regs: dict[int, int]):
        for r, v in regs.items():
            self.uc.reg_write(r, v)
        self.uc.emu_start(start, until, count=50000)
        assert self.uc.reg_read(UC_X86_REG_EIP) == until, f"stopped at {self.uc.reg_read(UC_X86_REG_EIP):#x}"

    def st0(self) -> float:
        """Pop ST0 into memory with the helper `fstp` and return it as float32."""
        eip = self.uc.reg_read(UC_X86_REG_EIP)
        self.uc.emu_start(CODE, CODE + 6)
        self.uc.reg_write(UC_X86_REG_EIP, eip)
        return struct.unpack("<f", self.read(DATA_OUT, 4))[0]

    def regs(self, *names: int) -> tuple[int, ...]:
        return tuple(self.uc.reg_read(n) for n in names)

    def fpu_top(self) -> int:
        """x87 TOP (FPSW bits 11-13): the FPU stack depth relative to the start."""
        return (self.uc.reg_read(UC_X86_REG_FPSW) >> 11) & 7

    def x87(self, index: int) -> tuple[int, int]:
        """ST(index) as (64-bit mantissa, sign and exponent). Reading UC_X86_REG_ST0 only returns the mantissa."""
        return self.uc.reg_read(UC_X86_REG_FP0 + (self.fpu_top() + index) % 8)

    def set_diag(self, value: int):
        if HAVE_DIAG:
            self.uc.mem_write(self.exports["g_rsxr_diag"], struct.pack("<I", value))

    @contextmanager
    def count_calls(self, sid: str):
        """Addresses of the C calls the stub of `sid` makes while the block runs."""
        hits: list[int] = []
        hooks = [
            self.uc.hook_add(UC_HOOK_CODE, lambda uc, addr, size, user: hits.append(addr), begin=c, end=c)
            for c in set(
                self._stub_calls(
                    self.exports[MID_CALLBACKS[sid]] if sid in MID_CALLBACKS else self.exports[f"Rsxr_Stub_{sid}"],
                    tail=sid in MID_CALLBACKS,
                )
            )
        ]  # R1: 2 calls, 1 callee
        try:
            yield hits
        finally:
            for h in hooks:
                self.uc.hook_del(h)


# ---- helpers shared by the site tests (run_ext_site and friends) ------------------------------
# Stock songs never get a string object (S7): on those paths every stub must leave the registers,
# the stack and the flags it does not own exactly as stock.

EXT_ESP = STACK + 0x80000


EXT_EBP = STACK + 0x81000


EXT_MEM = DATA + 0x9000  # profile / GuitarStrings / guitar / info / pool for these tests


EXT_REGS = {
    UC_X86_REG_EAX: 0xA0A0,
    UC_X86_REG_EBX: 0x0B0B,
    UC_X86_REG_ECX: 0x0C0C,
    UC_X86_REG_EDX: 0x0D05,
    UC_X86_REG_ESI: 0x5151,
    UC_X86_REG_EDI: 0xD1D1,
    UC_X86_REG_EBP: EXT_EBP,
    UC_X86_REG_ESP: EXT_ESP,
}


def set_ext(emu: Emu, on: int, any7: int):
    emu.uc.mem_write(emu.exports["g_rsxr_string7_on"], struct.pack("<I", on))
    emu.uc.mem_write(emu.exports["g_rsxr_any7"], struct.pack("<I", any7))


def run_ext_site(emus, sid: str, regs: dict[int, int], mem: dict[int, bytes], flags: bool = False):
    """Runs both emulators from the site to site + length; returns (stock, patched) states:
    registers, flags (only where they are live after the site), the 0x20 stack bytes at ESP and
    the bytes of `mem`."""
    va = site_va(sid)
    length = next(s for s in emu_sites() if s.id == sid).length
    out = []
    for emu in emus:
        for a, b in mem.items():
            emu.uc.mem_write(a, b)
        emu.run(va, va + length, {**EXT_REGS, **regs})
        esp = emu.uc.reg_read(UC_X86_REG_ESP)
        out.append(
            (
                emu.regs(*ALL_REGS),
                emu.regs(UC_X86_REG_EFLAGS)[0] & FLAGS_MASK if flags else None,
                emu.fpu_top(),
                emu.read(esp, 0x20),
                {a: emu.read(a, len(b)) for a, b in mem.items()},
            )
        )
    return out


def stack(*dwords: int) -> bytes:
    return struct.pack(f"<{len(dwords)}I", *dwords)


def set_u32(emu: Emu, name: str, value: int):
    emu.uc.mem_write(emu.exports[name], struct.pack("<I", value))


@contextmanager
def entry_calls(emu: Emu, entry: str):
    """The C entry replaced with `ret` (it needs Win32); yields the (esp, 3 stack args) of each call."""
    addr = emu.exports[entry]
    saved = emu.read(addr, 1)
    emu.uc.mem_write(addr, b"\xc3")
    calls: list[tuple[int, tuple[int, int, int]]] = []

    def hook(uc, a, size, user):
        esp = uc.reg_read(UC_X86_REG_ESP)
        calls.append((esp, struct.unpack("<3I", bytes(uc.mem_read(esp + 4, 12)))))

    h = emu.uc.hook_add(UC_HOOK_CODE, hook, begin=addr, end=addr)
    try:
        yield calls
    finally:
        emu.uc.hook_del(h)
        emu.uc.mem_write(addr, saved)


# ---- native N-slot chord data: the registered-song table g_rsxr_ns --------------------------------

NS_BEGIN, NS_SUPER = 0x12340000, 0x22220000


def ns_set(emu: Emu, entries: list[tuple[int, ...]]):
    """g_rsxr_ns: (tplBegin, tplCount, t8, cnBegin, cnCount, c8, song, origCn) per entry, rest free."""
    blob = b"".join(struct.pack("<8I", *e) for e in entries)
    emu.uc.mem_write(emu.exports["g_rsxr_ns"], blob + b"\0" * (64 * 32 - len(blob)))
