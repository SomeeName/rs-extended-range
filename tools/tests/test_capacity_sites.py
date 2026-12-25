"""The hand-written byte patches in sites.json that hold a value following the string capacity name it in "layout",
and tools/gen_capacity_bounds.py writes those values from kStringCapacity (src/model/slots.h)."""

import json
import re
from pathlib import Path

import audit_eight_sites
import gen_capacity_bounds
from rsxrlib.capacity import CAPACITY, PATCHED
from rsxrlib.layout import values

ROOT = Path(__file__).resolve().parents[2]
NSLOT_H = ROOT / "src" / "features" / "nslot" / "nslot.h"
EIGHT = 8  # the bound audit_eight_sites reports for an eight-wide loop
GENERATED = ("CM", "FGR")  # written from the capacity by gen_colournative and gen_fretgrid
TARGET_CAPACITY = 10  # the largest capacity the layout values must fit (ten-string guitar)
# The nslot.h names of the T8 and C8 offsets that the header pins at capacity 8 (its static asserts).
HEADER_NAMES = {
    "kT8Fingers": "T8.fingers",
    "kT8Midi": "T8.midi",
    "kT8Slots": "T8.slots",
    "kT8Size": "T8.size",
    "kC8SlideTo": "C8.slideTo",
    "kC8SlideUnp": "C8.slideUnp",
    "kC8Vib": "C8.vib",
    "kC8Bends": "C8.bends",
}


def all_sites():
    for f in gen_capacity_bounds.site_files():
        yield from json.loads(f.read_text(encoding="utf-8"))["sites"]


def test_capacity_is_the_patched_capacity():
    assert CAPACITY == PATCHED


def test_layout_values_match_nslot_h():
    pinned = {k: int(v, 16) for k, v in re.findall(r"(k[TC]8\w+) == (0x[0-9A-Fa-f]+)", NSLOT_H.read_text("utf-8"))}
    assert set(pinned) == set(HEADER_NAMES), "nslot.h pins other offsets: update HEADER_NAMES"
    v8 = values(EIGHT)
    assert {HEADER_NAMES[k]: v for k, v in pinned.items()} == {n: v8[n] for n in HEADER_NAMES.values()}


def test_layout_sites_are_written_for_the_capacity():
    stale = [sid for f in gen_capacity_bounds.site_files() for sid, _, _ in gen_capacity_bounds.stale(f)]
    assert not stale, f"run tools/gen_capacity_bounds.py --write: {', '.join(stale)}"


def test_layout_values_fit_the_target_capacity():
    for s in all_sites():
        if "layout" in s:
            gen_capacity_bounds.with_layout(bytes.fromhex(s["write"].replace(" ", "")), s["layout"], TARGET_CAPACITY)


def test_every_eight_wide_byte_patch_names_the_capacity():
    unnamed = [
        s["id"]
        for s in all_sites()
        if not s["id"].startswith(GENERATED)
        and "capacity" not in s.get("layout", {}).values()
        and any((b[0] if isinstance(b, tuple) else b) == EIGHT for b in audit_eight_sites.bounds(s))
    ]
    assert not unnamed, f"these byte patches bound a string loop at 8 without a layout entry: {', '.join(unnamed)}"


def test_rewrite_changes_one_value_and_keeps_the_line_ends(tmp_path):
    path = tmp_path / "sites.json"
    text = '{\n  "id": "A",\n  "write": "06"\n},\n{\n  "id": "B",\n  "write": "06"\n}\n'
    path.write_bytes(text.encode())
    gen_capacity_bounds.rewrite(path, [("B", "06", "0A")])
    assert path.read_bytes() == text.replace('"B",\n  "write": "06"', '"B",\n  "write": "0A"').encode()
