"""Shared pytest setup: the tools/ import path and the emulator fixtures (see emu_harness.py)."""

import sys
from pathlib import Path

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from rsxrlib import game_files
import game_requirements
from emu_harness import Emu, HAVE_DIAG, set_ext
from nextgrid_harness import Machine


def _game_files_status() -> list[str]:
    absent = (
        "MISSING (its tests fail: RSXR_REQUIRE_GAME_FILES=1)"
        if game_requirements.strict()
        else "MISSING (its tests skip)"
    )
    found = lambda p: "found" if p.exists() else absent
    source = "RSXR_GAME_FILES" if game_files.FROM_ENV else "default"
    return [
        f"rsxr game files: {game_files.ROOT} ({source})",
        f"  unpacked exe: {found(game_files.UNPACKED_EXE)}; snapshot: {found(game_files.SNAPSHOT / 'memory.bin')}",
    ]


def pytest_report_header(config):
    """Where the game files are looked up and what was found: a leftover RSXR_GAME_FILES cannot skip tests silently."""
    return _game_files_status()


def pytest_terminal_summary(terminalreporter):
    """The same lines at the end, which -q (no header) still prints."""
    for line in _game_files_status():
        terminalreporter.write_line(line)


def pytest_configure(config):
    config.addinivalue_line(
        "markers",
        "game_files(*names): the test needs these files (game_requirements.py: requires_exe, requires_emu, ...)",
    )


@pytest.hookimpl(tryfirst=True)
def pytest_runtest_setup(item):
    """A test whose required files (the game_files markers of game_requirements.py) are missing is skipped, or fails
    with RSXR_REQUIRE_GAME_FILES=1. An empty parametrize list (a generated table or a glob that found nothing) fails
    instead of pytest's silent skip, unless a skipif of the test already applies (its inputs are absent, so an empty
    list is expected)."""
    game_requirements.require(*game_requirements.required_names(item))
    if any(m.args and m.args[0] is True for m in item.iter_markers("skipif")):
        return
    for mark in item.iter_markers("skip"):
        reason = mark.kwargs.get("reason") or (mark.args[0] if mark.args else "")
        if reason.startswith("got empty parameter set"):
            pytest.fail(reason, pytrace=False)


@pytest.fixture(scope="module")
def emus(request):
    """(stock, patched) emulators of the game snapshot; module scope, each module builds its own pair.

    A module that needs extra writes into them defines `setup_emus(stock, patched)` instead of its own `emus`
    fixture, so the fixtures built on this one (diag, ext_state) use the same pair."""
    stock, patched = Emu(patched=False), Emu(patched=True)
    setup = getattr(request.module, "setup_emus", None)
    if setup is not None:
        setup(stock, patched)
    return stock, patched


@pytest.fixture(params=[1, 0], ids=["diag", "nodiag"])
def diag(request, emus):
    """rsxr.ini [debug] diagnostics: 1 = R2/R1 call the D1/D4 loggers, 0 = they do not."""
    _, patched = emus
    if request.param and not HAVE_DIAG:
        pytest.skip("needs the diagnostics loggers (private extras)")
    patched.set_diag(request.param)
    yield request.param
    patched.set_diag(1)


@pytest.fixture(params=[(1, 0), (1, 1), (0, 1)], ids=["on-mode-off", "on-mode-on", "switch-off"])
def ext_state(request, emus):
    """(g_rsxr_string7_on, g_rsxr_any7): the switch on with no extended-range arrangement active, the switch on with one
    active, and the switch off. The export names predate eight strings and bass."""
    _, patched = emus
    set_ext(patched, *request.param)
    yield request.param
    set_ext(patched, 1, 0)


@pytest.fixture(scope="module")
def machines():
    """{"stock": Machine, "native": Machine} of test_nextgrid*.py."""
    return {m: Machine(m) for m in ("stock", "native")}
