"""The 7th string meets its headstock segment at the nut like strings 0-5."""

import re

from native_harness import ROOT, compile_harness, run_harness


def test_extrapolated_attach_meets_string_size_7_nut_end(tmp_path):
    exe = compile_harness(ROOT / "tools/tests/native/nutjoint.cpp", tmp_path)
    result = run_harness(exe)
    assert result.returncode == 0, result.stdout + result.stderr
    assert result.stdout.splitlines() == ["ok"], result.stdout


def test_string_segments_are_not_moved_in_the_headstock_model():
    # A segment's local rotation (+4Ch) and translation (+70h) stay as in the model. Changing them opens a gap at the nut.
    source = "".join(p.read_text(encoding="utf-8") for p in sorted((ROOT / "src/features/headstock").glob("*.cpp")))
    assert "h.segX[" in source and "h.altSeg[" in source, "the segments have new names, update this test"
    assert not re.findall(r"\b(?:seg|(?:segX|altSeg)\[[^\]]*\]) \+ (?:0x4C|0x70|kRot)\b", source)
