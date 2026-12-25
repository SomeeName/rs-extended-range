"""tools/rsmods_watch.py on small RSMods source snippets, tools/gen_site_addrs.py on a small code image, and the
freshness of site_addrs.json."""

from __future__ import annotations

import json
import struct
from pathlib import Path

import pytest

import gen_site_addrs
import lp_addrmap
import rsmods_watch as rw
from rsxrlib import game_files

ROOT = Path(__file__).resolve().parents[2]

# One site per build: a pattern with a write in its first bytes, and a table its code reads.
DOC = {
    "sept": {
        "missing": [],
        "sites": {
            "CM518B1E": {
                "pattern": ["0x00518B1E", "0x00518B2A"],
                "write": ["0x00518B1E", "0x00518B21"],
                "refs": ["0x012E8BB8"],
            }
        },
    },
    "lp": {
        "missing": [],
        "sites": {
            "CM518B1E": {
                "pattern": ["0x0051958E", "0x0051959A"],
                "write": ["0x0051958E", "0x00519591"],
                "refs": ["0x012E9BB8"],
            }
        },
    },
}


def rsmods_tree(tmp_path: Path, files: dict[str, str]) -> Path:
    for name, text in files.items():
        path = tmp_path / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text, encoding="utf-8")
    return tmp_path


def keys(findings) -> set[tuple[str, str, str, int]]:
    return {(f.build, f.site, f.how, f.value) for f in findings}


def test_literal_inside_the_pattern_is_found(tmp_path):
    tree = rsmods_tree(tmp_path, {"DLL/Offsets.cpp": "ptr_x = { {0x00518B22, baseHandle + 0x00119592} };\n"})
    assert keys(rw.check(tree, DOC, set())) == {
        ("sept", "CM518B1E", "near", 0x518B22),
        ("lp", "CM518B1E", "near", 0x119592),
    }


def test_literal_just_outside_the_margin_is_ignored(tmp_path):
    after_margin = 0x518B2A + rw.NEAR_BYTES
    tree = rsmods_tree(tmp_path, {"DLL/Mods/A.cpp": f"auto a = 0x{after_margin:08X};\n"})
    assert rw.check(tree, DOC, set()) == []


def test_literal_equal_to_a_referenced_table_is_found(tmp_path):
    tree = rsmods_tree(tmp_path, {"DLL/Offsets.cpp": "ptr_t = { {0x012E8BB8, baseHandle + 0x00EE9BB8} };\n"})
    assert keys(rw.check(tree, DOC, set())) == {
        ("sept", "CM518B1E", "ref", 0x012E8BB8),
        ("lp", "CM518B1E", "ref", 0x00EE9BB8),
    }


def test_tests_libraries_and_other_files_are_skipped(tmp_path):
    line = "auto a = 0x00518B22;\n"
    tree = rsmods_tree(
        tmp_path, {"DLL/Tests/T.cpp": line, "DLL/Lib/L.h": line, "DLL/notes.txt": line, "Other/X.cpp": line}
    )
    assert rw.check(tree, DOC, set()) == []


def test_allowlist_by_site_and_by_any_site(tmp_path):
    tree = rsmods_tree(tmp_path, {"DLL/Offsets.cpp": "ptr_t = { {0x012E8BB8, baseHandle + 0x00EE9BB8} };\n"})
    allow_file = tmp_path / "allow.json"
    allow_file.write_text(
        json.dumps(
            {
                "allow": [
                    {"build": "sept", "site": "CM518B1E", "value": "0x012E8BB8", "reason": "reviewed"},
                    {"build": "lp", "site": "*", "value": "0x00EE9BB8", "reason": "read only"},
                ]
            }
        ),
        encoding="utf-8",
    )
    assert rw.check(tree, DOC, rw.load_allow(allow_file)) == []


def test_allowlist_entry_needs_a_reason(tmp_path):
    allow_file = tmp_path / "allow.json"
    allow_file.write_text(json.dumps({"allow": [{"build": "sept", "site": "X", "value": "0x1"}]}), encoding="utf-8")
    with pytest.raises(ValueError):
        rw.load_allow(allow_file)


def test_report_names_the_commit_and_the_source(tmp_path):
    tree = rsmods_tree(tmp_path, {"DLL/Offsets.cpp": "ptr_x = 0x00518B22; // a | b\n"})
    text = rw.report(rw.check(tree, DOC, set()), "abc123")
    assert "`abc123`" in text
    assert "`DLL/Offsets.cpp:1`" in text and "a \\| b" in text
    assert "No new overlaps" in rw.report([], "abc123")


@pytest.mark.parametrize("suffix", ["u", "U", "ul", "UL", "ull"])
def test_literal_with_a_suffix_is_found(tmp_path, suffix):
    tree = rsmods_tree(tmp_path, {"DLL/A.cpp": f"auto a = 0x00518B22{suffix};\n"})
    assert keys(rw.check(tree, DOC, set())) == {("sept", "CM518B1E", "near", 0x518B22)}


@pytest.mark.parametrize("private", [False, True])
def test_a_site_without_an_address_fails_the_watch(tmp_path, monkeypatch, capsys, private):
    """The watch must not say that all is well about a site it never compared."""
    empty = {build: {"missing": [], "sites": {}} for build in rw.BUILDS}
    with_gap = {**empty, "lp": {"missing": ["GKB"], "sites": {}}}
    files = {"ADDRS": empty if private else with_gap, "PRIVATE_ADDRS": with_gap if private else empty}
    for name, doc in files.items():
        path = tmp_path / f"{name}.json"
        path.write_text(json.dumps(doc), encoding="utf-8")
        monkeypatch.setattr(rw, name, path)
    monkeypatch.setattr("sys.argv", ["rsmods_watch.py", str(tmp_path), "--commit", "abc"])
    assert rw.main() == 1
    assert "GKB (lp)" in capsys.readouterr().out
    for name in files:
        (tmp_path / f"{name}.json").write_text(json.dumps(empty), encoding="utf-8")
    assert rw.main() == 0


BASE, SIZE, TEXT, TEXT_END = 0x400000, 0x10000, 0x1000, 0x2000
AT = 0x1100  # where the code of these tests starts
TABLE, GLOBAL = 0x405678, 0x40789A


def code_build(code: bytes, before: bytes = b"") -> gen_site_addrs.Build:
    """A Build on an image that holds only `code` at AT, with `before` right in front of it."""
    image = lp_addrmap.Image.__new__(lp_addrmap.Image)
    image.base, image.size, image.text0, image.text1 = BASE, SIZE, TEXT, TEXT_END
    image.mem = bytearray(b"\x90" * SIZE)
    image.mem[AT - len(before) : AT + len(code)] = before + code
    image.md = lp_addrmap.capstone.Cs(lp_addrmap.capstone.CS_ARCH_X86, lp_addrmap.capstone.CS_MODE_32)
    image.md.detail = True
    build = gen_site_addrs.Build.__new__(gen_site_addrs.Build)
    build.live = build.code = image
    build.text = bytes(image.mem[TEXT:TEXT_END])
    return build


def dword(value: int) -> bytes:
    return struct.pack("<I", value)


def refs_of(build, pattern: str, kind="bytes", offset=0, expect=b"") -> list[int]:
    row = gen_site_addrs.Row("S", pattern, offset, expect, kind, max(len(expect), 1))
    return [int(v, 16) for v in gen_site_addrs.place(build, [row])["S"]["refs"]]


def test_refs_of_a_pattern_that_cuts_its_first_and_last_instruction():
    code = b"\xc7\x05" + dword(TABLE) + dword(7) + b"\x8b\x0d" + dword(GLOBAL)  # mov [TABLE],7 ; mov ecx,[GLOBAL]
    build = code_build(code)
    assert refs_of(build, code.hex(" ")) == [TABLE, GLOBAL]
    assert refs_of(build, code[3:13].hex(" ")) == [TABLE, GLOBAL]  # one byte of GLOBAL, three of TABLE
    assert refs_of(build, code[5:12].hex(" ")) == [TABLE]
    assert refs_of(build, code[6:12].hex(" ")) == []


def test_refs_leave_out_wildcards_but_not_the_expect_bytes():
    code = b"\xa1" + dword(TABLE) + b"\x85\xc0\x74\x05\x33\xdb"  # mov eax,[TABLE] ; test eax,eax ; jz ; xor
    pattern = "A1 ?? ?? ?? ?? 85 C0 74 05 33 DB"
    assert refs_of(code_build(code), pattern) == []
    assert refs_of(code_build(code), pattern, "jmp", 0, code[:5]) == [TABLE]


def test_refs_leave_out_constants_and_branch_targets():
    code = b"\xf7\x46\x08" + dword(BASE) + b"\xe8" + dword(BASE + 0x3000)  # test [esi+8],400000h ; call rel32
    assert refs_of(code_build(code), code.hex(" ")) == []


def test_refs_start_at_the_hook_behind_a_jump_table():
    """The table's last bytes read as an instruction that swallows the first bytes of the function."""
    code = b"\x68" + dword(TABLE) + b"\x83\xec\x14\x33\xdb"  # push TABLE ; sub esp,14h ; xor ebx,ebx
    build = code_build(code, dword(0x4014E5) * 24)
    assert refs_of(build, code.hex(" "), "bytes") == []  # without the hook's place the decode is out of step
    assert refs_of(build, code.hex(" "), "jmp", 0, code[:5]) == [TABLE]


def test_a_site_that_is_not_found_is_left_out():
    row = gen_site_addrs.Row("S", "0F 0B 0F 0B", 0, b"", "jmp", 1)
    assert gen_site_addrs.place(code_build(b"\x90"), [row]) == {}


def test_checked_in_files_load():
    doc = rw.load_addrs(rw.ADDRS, rw.PRIVATE_ADDRS)
    assert rw.unchecked(doc) == []
    sites = rw.Sites(doc)
    assert sites.ranges["sept"] and sites.ranges["lp"]
    assert rw.load_allow(rw.ALLOW)


IMAGES = (
    game_files.UNPACKED_EXE,
    game_files.ANALYSIS_EXE,
    game_files.LP_UNPACKED_EXE,
    game_files.LP_ANALYSIS_EXE,
)


@pytest.mark.skipif(not all(exe.exists() for exe in IMAGES), reason="needs the game images of both builds")
def test_site_addrs_is_current():
    """Fails after a site change until tools/gen_site_addrs.py has been run."""
    for path, doc in gen_site_addrs.documents().items():
        assert path.exists() and gen_site_addrs.dump(doc) == path.read_text(encoding="utf-8"), path.name
