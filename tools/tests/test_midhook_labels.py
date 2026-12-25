"""LBREC, LBSA and LBNSP, the string count in the arrangement labels (issue #692, features/tuner/hooks_wrap.cpp),
against the built DLL in Unicorn.

They run after the three calls of the label function 0x56A440. Each hands the label string and the arrangement's
Attributes (LBNSP: its id) to a stand-in here when the tuning names are on.
"""

from __future__ import annotations

import pytest
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_EBX, UC_X86_REG_EDI

from game_requirements import requires_emu
from emu_harness import DATA
from midhook_oracle import FLAG_PATTERNS, Case, Helper, Machine, Spec

pytestmark = requires_emu

LABEL, SOURCE = DATA + 0x2100, DATA + 0x2200
SITES = {
    "LBREC": (6, "Rsxr_TnLabelAttributes", {"regs": {UC_X86_REG_EDI: LABEL, UC_X86_REG_EBX: SOURCE}}),
    "LBSA": (7, "Rsxr_TnLabelAttributes", {"regs": {UC_X86_REG_EAX: LABEL}, "stack": {0x28: SOURCE}}),
    "LBNSP": (6, "Rsxr_TnLabelUuid", {"regs": {UC_X86_REG_EDI: LABEL}, "ebp": {-0x130: SOURCE}}),
}


@pytest.mark.parametrize("on", (0, 1))
@pytest.mark.parametrize("sid", SITES)
def test_label_hook_hands_over_the_label_and_the_arrangement(sid, on):
    length, helper, inputs = SITES[sid]
    spec = Spec(sid, length, helpers={helper: Helper(2)}, flags="exact")
    calls = Machine(spec).run("new", Case(f"on{on}", words={"g_rsxr_tn_on": on}, **inputs), FLAG_PATTERNS[0], 0)[
        "calls"
    ]
    assert list(calls) == ([(helper, (LABEL, SOURCE), ())] if on else [])
