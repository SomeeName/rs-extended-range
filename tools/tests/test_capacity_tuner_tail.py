"""The native tuner session tail derived from the string capacity (rsxrlib.capacity.tuner_tail, rsxrtu in
features/tuner/hooks.h), and the tuner copies (tools/gen_tuner8s.py) generated for a capacity of ten strings."""

import importlib.util
import sys
from pathlib import Path

import pytest

from game_requirements import requires_exe
from rsxrlib import capacity
from rsxrlib.capacity import tuner_tail

GEN = Path(__file__).resolve().parents[1] / "gen_tuner8s.py"
ARRAYS = (("open", 4), ("off", 4), ("peak", 4), ("letters", 8), ("picks", 4), ("last", 4))


def test_capacity_8_is_the_patched_layout():
    t = tuner_tail(8)
    assert (t["open"], t["off"], t["peak"], t["letters"], t["picks"], t["last"]) == (
        0x280,
        0x2A0,
        0x2C8,
        0x2E8,
        0x328,
        0x348,
    )
    assert (t["count"], t["native"], t["order"], t["size"]) == (0x368, 0x369, 0x36C, 0x380)
    assert t["peak_gap"] == 0x48  # the stock distance 0x5B0AA0 reads the targets at


def test_capacity_9_keeps_the_stock_peak_distance():
    t = tuner_tail(9)
    assert t["off"] + 4 * 9 == t["peak"]
    assert t["peak_gap"] == 0x48


def test_capacity_10_moves_the_peaks_after_the_offsets():
    t = tuner_tail(10)
    assert (t["open"], t["off"], t["peak"], t["letters"], t["picks"], t["last"]) == (
        0x280,
        0x2A8,
        0x2D0,
        0x2F8,
        0x348,
        0x370,
    )
    assert (t["count"], t["native"], t["order"], t["size"]) == (0x398, 0x399, 0x39C, 0x3B0)
    assert t["peak_gap"] == 0x50


@pytest.mark.parametrize("cap", [6, 7, 8, 9, 10, 12, 16])
def test_tail_arrays_do_not_overlap(cap):
    t = tuner_tail(cap)
    end = 0x278 + 8  # the stock session and the 'RUT8' magic
    for name, stride in ARRAYS:
        assert t[name] >= end, (cap, name)
        end = t[name] + stride * cap
    assert t["count"] >= end
    assert t["order"] + cap <= t["size"]
    assert t["peak"] - t["open"] == t["peak_gap"]


@pytest.fixture
def gen10(monkeypatch):
    """A separate copy of gen_tuner8s laid out for capacity 10 (kStringCapacity stays as it is)."""
    real = capacity.tuner_tail
    monkeypatch.setattr(capacity, "tuner_tail", lambda c=10: real(10))
    spec = importlib.util.spec_from_file_location("gen_tuner8s_cap10", GEN)
    mod = importlib.util.module_from_spec(spec)
    monkeypatch.setitem(sys.modules, spec.name, mod)  # dataclasses look the module up while the class is made
    spec.loader.exec_module(mod)
    assert mod.TAIL == real(10)
    return mod


@requires_exe
def test_capacity_10_copies_read_the_moved_tail(gen10):
    from rsxrlib.pe import load_text

    text, base = load_text()
    t = gen10.TAIL
    pek = next(f for f in gen10.FNS if f.id == "TS8PEK")
    _, _, _, log, _, _ = gen10.assemble(pek, text, base)
    assert f"005B0B1E lea eax, [edi + 0x80] -> eax, [edi + 0x{t['peak']:x}]" in log
    assert "005B0B2E mov esi, dword ptr [ecx - 0x48] -> esi, dword ptr [ecx - 0x50]" in log
    # Every copy re-assembles for the capacity-10 tail, and the count / order / pick reads follow it.
    header = gen10.render(text, base)
    assert "kTu8Specs" in header
    new = {
        f.id: [line.split(" -> ", 1)[1] for line in gen10.assemble(f, text, base)[3] if " -> " in line]
        for f in gen10.FNS
    }
    # TS8NTI finds the count from the NoteTuner embedded at session + 0D0h.
    assert f"byte ptr [edx + 0x{t['count'] - 0xD0:x}]" in " ".join(new.pop("TS8NTI"))
    new = [n for lines in new.values() for n in lines]
    assert any(f"byte ptr [ebx + 0x{t['count']:x}]" in n for n in new)
    assert any(f"movzx edi, byte ptr [ebx + 0x{t['order']:x}]" in n for n in new)
    assert any(f"+ 0x{t['picks']:x}]" in n for n in new)
    stale = [n for n in new for old in ("+ 0x368]", "+ 0x36c]", "+ 0x2c8]", "+ 0x328]") if old in n]
    assert not stale, "capacity-8 tail offsets in a capacity-10 copy"


@requires_exe
def test_peak_read_is_rewritten_only_when_the_distance_changes():
    import gen_tuner8s

    pek = next(f for f in gen_tuner8s.FNS if f.id == "TS8PEK")
    assert (0x5B0B2E in pek.sub) == (gen_tuner8s.TAIL["peak_gap"] != 0x48)


def test_session_allocation_follows_the_tail():
    """TU8ALLOC's push (sites.json "layout" TU.size) allocates the whole tail."""
    from rsxrlib.layout import values

    assert values(8)["TU.size"] == 0x380
    assert values(10)["TU.size"] == tuner_tail(10)["size"] == 0x3B0
