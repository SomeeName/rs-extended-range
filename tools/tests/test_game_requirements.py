"""game_requirements.py: a missing file skips, RSXR_REQUIRE_GAME_FILES=1 turns the skip into a failure."""

from __future__ import annotations

import pytest

import game_requirements as gr


@pytest.fixture
def files(tmp_path, monkeypatch):
    """One file that exists and one that does not, in place of the real game files."""
    present = tmp_path / "present.bin"
    present.write_bytes(b"x")
    monkeypatch.setattr(
        gr, "FILES", {"here": (present, "a present file"), "gone": (tmp_path / "gone.bin", "a gone file")}
    )
    monkeypatch.delenv(gr.STRICT_ENV, raising=False)
    return tmp_path


def test_present_files_neither_skip_nor_fail(files):
    gr.require("here")
    assert gr.missing(["here"]) == []


def test_a_missing_file_skips_with_its_description_and_path(files):
    with pytest.raises(pytest.skip.Exception, match="needs a gone file") as info:
        gr.require("here", "gone")
    assert str(files / "gone.bin") in str(info.value)


def test_strict_mode_turns_the_skip_into_a_failure(files, monkeypatch):
    monkeypatch.setenv(gr.STRICT_ENV, "1")
    with pytest.raises(pytest.fail.Exception, match=f"needs a gone file.*{gr.STRICT_ENV}=1"):
        gr.require("gone")


@pytest.mark.parametrize("value", ["", "0", "yes"])
def test_only_the_value_1_is_strict(files, monkeypatch, value):
    monkeypatch.setenv(gr.STRICT_ENV, value)
    assert not gr.strict()
    with pytest.raises(pytest.skip.Exception):
        gr.require("gone")


def test_an_unknown_name_is_an_error(files):
    with pytest.raises(AssertionError, match="unknown required file name"):
        gr.missing(["typo"])


@gr.requires_emu
@gr.requires_exe
def test_markers_collect_every_name_once(request):
    assert sorted(gr.required_names(request.node)) == ["dll", "exe", "snapshot"]
