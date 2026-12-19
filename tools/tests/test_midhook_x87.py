"""Old-vs-new equivalence of the sites that need the x87 accessors or the jmp_atomic8 kind (ARCHITECTURE.md section 14,
"Atomic sites"): S3 / PT1 (the two exits of Play_Detector_SetTuning, jmp_atomic8 sites). Frozen stubs:
tools/tests/fixtures/midhook_318618f.json. Same oracle and matrix as test_midhook_cold.py (midhook_oracle.py).
"""

from __future__ import annotations

import struct

import pytest

from emu_harness import DLL, SNAPSHOT, DATA, site_va
from game_requirements import requires_emu
from midhook_oracle import Case, Helper, Spec, oracle_tests

from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EDX, UC_X86_REG_ESI

pytestmark = requires_emu

D = DATA + 0x2000
SPECS: dict[str, tuple[Spec, list[Case]]] = {}


def blob(n: int, seed: int) -> bytes:
    return bytes((i * 31 + seed) & 255 for i in range(n))


# ---- S3 / PT1: `mov [eax+1356h],cx|dx; ret` (jmp_atomic8, the replay is the whole 8 bytes) ------------------------
# The return address is the site's own `ret` (an exit the run stops at, where the flags are dead: the old stubs left
# the helper's). The helper sees the detector with the store done.
S3_RET, PT1_RET = 0x4E2642, 0x4E26C1  # site_va + 7, constants so that collection needs no game image
DET, VEC = D + 0x1000, D + 0x200
TUNING = {UC_X86_REG_EAX: DET, UC_X86_REG_ECX: 0xABCD1234, UC_X86_REG_EDX: 0x5678FEDC, UC_X86_REG_ESI: VEC}


# One callback serves both exits and picks the stored register by the detector's instrument (+11ECh): the game takes
# the bass exit exactly when it is 2. The patterned detector holds a guitar code there; the PT1 cases write 2.
def exit_cases(ret: int, bass: bool) -> list[Case]:
    det = bytearray(blob(0x1360, 5))
    if bass:
        det[0x11EC:0x11F0] = struct.pack("<I", 2)
    return [
        Case(
            f"vec{n}",
            regs=TUNING,
            mem={DET: bytes(det), VEC: struct.pack("<3I", D + 0x300, D + 0x300 + 2 * n, D + 0x300 + 16)},
            stack={0: ret, 4: 0x1234},
        )
        for n in (0, 6, 7, 8)
    ]


for sid, helper, ret in (("S3", "Rsxr_OnDetectorTuned", S3_RET), ("PT1", "RsxrPitch_DetTuned", PT1_RET)):
    bass = sid == "PT1"
    SPECS[sid] = (
        # RsxrPitch_DetFloor (the floor follows the lowest open string) came after the frozen stubs; its behaviour is
        # tested in tests/pitch/test_floor.cpp and test_emu_pitch.py.
        Spec(
            sid,
            8,
            flags="dead",
            helpers={helper: Helper(2, deref=((0, 0x1358), (1, 12)))},
            exits=(("resume", -1),),
            quiet=("RsxrPitch_DetFloor",),
            # PT1 is installed only with the native pitch storage; Rsxr_OnDetectorTuned then calls RsxrPitch_DetTuned.
            words={"g_rsxr_native_pitch": 1} if bass else {},
        ),
        exit_cases(ret, bass),
    )

(
    test_mid_hook_matches_frozen_stub,
    test_dead_flags_are_rewritten_before_any_read,
    test_every_registered_site_calls_its_helper_at_least_once,
) = oracle_tests(SPECS, {"S3", "PT1"})


def test_exit_return_addresses_are_the_sites_ret():
    assert (site_va("S3") + 7, site_va("PT1") + 7) == (S3_RET, PT1_RET)
