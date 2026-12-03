"""tools/check_exports.py on the built DLL (exports, image base, no d3d9.dll import)."""

from __future__ import annotations

import pytest

import check_exports
from emu_common import DLL
from game_requirements import requires_dll


@requires_dll
def test_built_dll_passes():
    import pefile

    assert check_exports.problems(pefile.PE(str(DLL))) == []


@requires_dll
def test_built_dll_imports_only_expected_windows_libraries():
    import pefile

    # user32: the [window] options (src/features/window/window.cpp); the game has it loaded anyway.
    # bcrypt: verify owner movie/tag hashes; no bundled crypto or encryption keys.
    assert check_exports.imports(pefile.PE(str(DLL))) == {"kernel32.dll", "user32.dll", "bcrypt.dll"}


def test_d3d9_is_forbidden():
    assert "d3d9.dll" in check_exports.FORBIDDEN_IMPORTS
    assert {"g_rsxr_v6", "g_rsxr_colormgr"} <= set(check_exports.REQUIRED_DATA)
