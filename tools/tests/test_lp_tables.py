"""The Learn & Play tables are current and complete, and every Learn & Play site resolves in the Learn & Play image.

sites_lp.json, addrmap_lp.json, fncopy_lp.json and code_lp.json are generated from sites.json, the sources, the
generated spec headers and both unpacked images (tools/gen_lp_sites.py, lp_addrmap.py --emit, gen_lp_fncopy.py,
gen_lp_code.py). A change to any of those inputs needs the tables regenerated, and nothing may go missing: a missing
site or copy would turn its feature off in Learn & Play without anyone playing that build. Needs both unpacked images
(tools/rsxrlib/game_files.py); skipped without them, like the emulator tests.
"""

from __future__ import annotations

import json
import struct
from pathlib import Path

import pefile
import pytest

from game_requirements import requires_both_exes
from rsxrlib import game_files, sitetable
from rsxrlib.pe import text_section

ROOT = Path(__file__).resolve().parents[2]
PREF = 0x400000

pytestmark = requires_both_exes


def load(name: str) -> dict:
    return json.loads((ROOT / name).read_text(encoding="utf-8"))


@pytest.mark.parametrize(
    ("name", "module", "args"),
    [
        ("sites_lp.json", "gen_lp_sites", []),
        ("addrmap_lp.json", "lp_addrmap", ["--emit"]),
        ("fncopy_lp.json", "gen_lp_fncopy", []),
        ("code_lp.json", "gen_lp_code", []),
    ],
)
def test_table_is_current(tmp_path: Path, name: str, module: str, args: list[str]) -> None:
    gen = __import__(module)
    out = tmp_path / name
    assert gen.main([*args, "--out", str(out)]) == 0
    fresh = json.loads(out.read_text(encoding="utf-8"))
    stale = f"{name} is out of date: run tools/{module}.py {' '.join(args)}"
    assert fresh == load(name), stale
    if name == "sites_lp.json":
        for extra in sitetable.feature_files(ROOT / "sites.json"):  # a feature's own table (private extras)
            part = json.loads((tmp_path / f"{extra.parent.name}_{name}").read_text(encoding="utf-8"))
            assert part == json.loads(extra.with_name(name).read_text(encoding="utf-8")), stale


def test_nothing_is_missing() -> None:
    assert load("sites_lp.json")["missing"] == []
    assert load("addrmap_lp.json")["missing"] == []
    assert load("fncopy_lp.json")["dropped"] == []
    assert load("code_lp.json")["dropped"] == []


def test_every_site_resolves_in_the_learn_and_play_image() -> None:
    import lp_addrmap as am  # noqa: PLC0415

    lp = am.Image(am.LP)
    doc = sitetable.load_lp(ROOT / "sites.json")
    import sitecheck  # noqa: PLC0415

    rows = doc["sites"]
    assert {r["id"] for r in rows} == {s.id for s in sitecheck.load(ROOT / "sites.json")[1]}
    for r in rows:
        toks = r["pattern"].split()
        data = bytes(0 if t == "??" else int(t, 16) for t in toks)
        hits = am.search(lp, data, bytes(0 if t == "??" else 255 for t in toks), limit=2)
        assert len(hits) == 1, f"{r['id']}: {len(hits)} matches"
        site = hits[0] + int(r["offset"])
        expect = bytearray.fromhex(r["expect"])
        live = bytearray(lp.read(site, len(expect)))
        for off in r["relocs"]:  # stored at the preferred base
            v = struct.unpack_from("<I", live, off)[0]
            struct.pack_into("<I", live, off, v - lp.base + PREF)
        assert live == expect, f"{r['id']}: bytes differ at {site - lp.base + PREF:08X}"


def test_plain_psarc_sites_resolve_after_the_cdlc_enabler() -> None:
    """A CDLC enabler with plain-PSARC support may patch first. Its writes (PlainPsarc.cpp: jmp over the 5 bytes of
    PP_TOC, jmp and nops over the 11 of PP_SNGF, call over the 5 of PP_SNGD) must not hide the sites."""
    import lp_addrmap as am  # noqa: PLC0415
    import sitecheck  # noqa: PLC0415

    text, va0 = text_section(pefile.PE(str(am.LP), fast_load=True))
    rows = {r["id"]: r for r in sitetable.load_lp(ROOT / "sites.json")["sites"]}
    unit = {s.id for s in sitecheck.load(ROOT / "sites.json")[1] if s.group == "psarc"}
    assert unit == {"PP_TOC", "PP_SNGF", "PP_SNGD"}
    writes = {
        "PP_TOC": b"\xe9" + b"\x11" * 4,
        "PP_SNGF": b"\xe9" + b"\x11" * 4 + b"\x90" * 6,
        "PP_SNGD": b"\xe8" + b"\x11" * 4,
    }
    patterns = {i: sitetable.parse_pattern(rows[i]["pattern"]) for i in unit}
    stock = {i: sitecheck.find_all(text, patterns[i]) for i in unit}
    assert {i: len(hits) for i, hits in stock.items()} == dict.fromkeys(unit, 1)
    patched = bytearray(text)
    for i in unit:
        at = stock[i][0] + int(rows[i]["offset"])
        assert len(writes[i]) == len(bytes.fromhex(rows[i]["expect"])), i
        patched[at : at + len(writes[i])] = writes[i]
    assert {i: sitecheck.find_all(bytes(patched), patterns[i]) for i in unit} == stock


def test_patterns_hold_no_image_address() -> None:
    """Learn & Play has ASLR: a pattern byte that is part of an image address only matches at the snapshot's load
    base. Decoded at its match (from a real instruction boundary), every image-address field must be `??`."""
    import gen_lp_sites  # noqa: PLC0415
    import lp_addrmap as am  # noqa: PLC0415

    lp = am.Image(am.LP)
    bad = []
    for r in sitetable.load_lp(ROOT / "sites.json")["sites"]:
        toks = r["pattern"].split()
        data = bytes(0 if t == "??" else int(t, 16) for t in toks)
        (p0,) = am.search(lp, data, bytes(0 if t == "??" else 255 for t in toks), limit=2)
        for off, absolute in gen_lp_sites.fields(lp, p0, len(toks)):
            if absolute and any(0 <= off + k < len(toks) and toks[off + k] != "??" for k in range(4)):
                bad.append(f"{r['id']}+{off}")
    assert not bad, f"image address bytes in the pattern: {bad}"


def test_relocated_fields_are_addresses() -> None:
    """A relocated field must hold an address: its snapshot value differs from the 2022 value. The same value in both
    builds is a constant in the image's range (a bit mask such as 0x400000), and relocating it breaks the site."""
    import lp_addrmap as am  # noqa: PLC0415
    import sitecheck  # noqa: PLC0415

    lp = am.Image(am.LP)
    sept = {s.id: s for s in sitecheck.load(ROOT / "sites.json")[1]}
    bad = []
    for r in sitetable.load_lp(ROOT / "sites.json")["sites"]:
        exp = bytes.fromhex(r["expect"])
        for off in r["relocs"]:
            raw = struct.unpack_from("<I", exp, off)[0] - PREF + lp.base
            if raw == struct.unpack_from("<I", sept[r["id"]].expect, off)[0]:
                bad.append(f"{r['id']}+{off}")
    assert not bad, f"constants relocated: {bad}"


def test_code_copies_keep_every_relocation() -> None:
    """RsxrCode_Stock refuses an overlay whose relocation count differs from the generated header's."""
    import re  # noqa: PLC0415

    text = "".join(
        (ROOT / h).read_text(encoding="utf-8")
        for h in ("src/features/tuner/tuner8s.generated.h", "src/features/publish/publish_pitch.generated.h")
    )
    for c in load("code_lp.json")["copies"]:
        m = re.search(r"static const \w+ k(?:Tu8|Pitch)Rel_" + c["id"] + r"\[\] = \{(.*?)\n\};", text, re.S)
        rows = len(re.findall(r"^\s*\{\d+,", m.group(1), re.M)) if m else 0
        assert rows == len(c["rels"]), f"{c['id']}: {rows} relocations in the header, {len(c['rels'])} in code_lp.json"


def test_code_copies_build_the_same_in_both_builds() -> None:
    """The DLL builds each code copy from the running build's stock function (RsxrCode_Assemble), then writes the
    overlay's image addresses (RsxrCode_PatchLp) and the relocations. Built from the Learn & Play image, a copy must
    equal the one built from the September 2022 image with those fields written the same way."""
    import re  # noqa: PLC0415

    import lp_addrmap as am  # noqa: PLC0415
    from rsxrlib import codecopy as cc  # noqa: PLC0415

    sept, lp = am.Image(am.SEPT), am.Image(am.LP)
    delta = lp.base - PREF
    overlay = {c["id"]: c for c in load("code_lp.json")["copies"]}
    built = 0
    for header, prefix in (
        ("src/features/tuner/tuner8s.generated.h", "kTu8"),
        ("src/features/publish/publish_pitch.generated.h", "kPitch"),
    ):
        text = (ROOT / header).read_text(encoding="utf-8")
        for sid, (_, n, code) in cc.copies(text, prefix, sept.read).items():
            o = overlay[sid]
            pieces, ours = cc.parse(text, prefix, sid)
            got = bytearray(cc.build(lp.read(int(o["va"], 16) + delta, n), pieces, ours))
            want = bytearray(code)
            for off, v in o["code_abs"]:
                struct.pack_into("<I", got, off, int(v, 16) + delta)
                struct.pack_into("<I", want, off, int(v, 16) + delta)
            rels = re.search(r"static const \w+ " + prefix + "Rel_" + sid + r"\[\] = \{(.*?)\n\};", text, re.S)
            for off in re.findall(r"^\s*\{(\d+),", rels.group(1), re.M):
                got[int(off) : int(off) + 4] = want[int(off) : int(off) + 4] = bytes(4)
            diff = [k for k in range(len(got)) if got[k] != want[k]]
            assert not diff, f"{sid}: the Learn & Play copy differs at {diff[0]:#x}"
            built += 1
    assert built == len(overlay)
