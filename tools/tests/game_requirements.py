"""The one set of markers for tests that need files outside this repository (tools/rsxrlib/game_files.py) or the built DLL.

Use `pytestmark = requires_emu` for a whole module or `@requires_exe` on a single test. conftest.py checks the markers
before each test runs. A missing file skips the test, or fails it when RSXR_REQUIRE_GAME_FILES=1 is set, so that a
maintainer run cannot skip the emulator tests without anyone noticing. Code that reads a file while pytest collects
a module (a parametrize list built from the game image) calls `require(...)` first, which skips or fails the whole
module in the same way.
"""

from __future__ import annotations

import os
from pathlib import Path

import pytest

from rsxrlib import game_files

STRICT_ENV = "RSXR_REQUIRE_GAME_FILES"
MARKER = "game_files"
REPO = Path(__file__).resolve().parents[2]

# Each name maps to the file that must exist and a short description of it for the skip reason.
FILES: dict[str, tuple[Path, str]] = {
    "exe": (game_files.UNPACKED_EXE, "the unpacked game exe"),
    "lp_exe": (game_files.LP_UNPACKED_EXE, "the unpacked Learn & Play exe"),
    "analysis": (game_files.ANALYSIS_EXE, "the analysis exe"),
    "snapshot": (game_files.SNAPSHOT / "memory.bin", "the memory snapshot"),
    "dll": (REPO / "bin" / "Release" / "dinput8.dll", "the built DLL"),
}


def strict() -> bool:
    """True when RSXR_REQUIRE_GAME_FILES=1 turns a missing file into a failure."""
    return os.environ.get(STRICT_ENV) == "1"


def missing(names) -> list[str]:
    """The descriptions and paths of the named files that do not exist, in the order given."""
    unknown = [name for name in names if name not in FILES]
    assert not unknown, f"unknown required file name(s) {unknown}; known: {sorted(FILES)}"
    return [f"{FILES[name][1]} ({FILES[name][0]})" for name in names if not FILES[name][0].exists()]


def require(*names: str) -> None:
    """Skip the current test, or the module while pytest imports it, when one of the named files is missing. In strict
    mode the same check fails instead."""
    gone = missing(names)
    if not gone:
        return
    reason = "needs " + " and ".join(gone) + " (tools/rsxrlib/game_files.py)"
    if strict():
        pytest.fail(f"{reason}; {STRICT_ENV}=1 makes this a failure", pytrace=False)
    pytest.skip(reason, allow_module_level=True)


def required_names(item) -> list[str]:
    """Every file name the markers of a test item ask for, without duplicates, in marker order."""
    names: list[str] = []
    for mark in item.iter_markers(MARKER):
        names += [name for name in mark.args if name not in names]
    return names


requires_exe = pytest.mark.game_files("exe")
requires_both_exes = pytest.mark.game_files("exe", "lp_exe")
requires_analysis = pytest.mark.game_files("analysis")
requires_snapshot = pytest.mark.game_files("snapshot")
requires_dll = pytest.mark.game_files("dll")
requires_exe_and_dll = pytest.mark.game_files("exe", "dll")
requires_emu = pytest.mark.game_files("dll", "snapshot")  # every emulator test module that runs on the snapshot
