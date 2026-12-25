"""hook_rows.py: the emulator tests take each hook's mode, placement, frame and callbacks from the registration rows."""

import pytest

import hook_rows
from emu_harness import CALL_AFTER, CALL_WRAP, LIGHT_CALLBACKS, MID_CALLBACKS, REF_VARS, SSE_CALLBACKS
from hook_rows import HookRow, parse_row, read_rows
from registration_harness import registered_rows


def test_rows_match_the_real_preprocessor(tmp_path):
    want = {sid: parse_row(row) for sid, row in registered_rows(tmp_path).items()}
    assert read_rows() == want


def test_the_harness_tables_hold_known_hooks():
    assert "TP1" in LIGHT_CALLBACKS and "NG1" in LIGHT_CALLBACKS and "PUBCL" in LIGHT_CALLBACKS
    assert SSE_CALLBACKS == {"R1", "R2"}
    assert "ALTR" in CALL_AFTER and not {"ALTL", "ALTS"} & CALL_AFTER
    assert MID_CALLBACKS["PSN3"] == "Rsxr_Mid_PSN3Before" and MID_CALLBACKS["PSN2"] == "Rsxr_Mid_PSN2"
    assert CALL_WRAP["ToneRegister"] == (1, 4, 0, None, "Rsxr_Mid_ToneRegisterAfter")
    assert REF_VARS["X_CM"] == "g_rsxr_colormgr"


@pytest.mark.parametrize(
    "text,row",
    [
        ('Rsxr_Site("A").Gate(kGate)', HookRow("A")),
        ('Rsxr_Mid("A", &F, nullptr, &g_target).Gate(kGate).After().Light()', HookRow("A", "F", mode=1, after=True)),
        ('Rsxr_Mid("A", &F).InMode(RsxrMid::Mode::Sse).Diag()', HookRow("A", "F", mode=2)),
        ('NgHook("A", nullptr, &r, nullptr, &F, RsxrMid::Mode::Light)', HookRow("A", "F", mode=1)),
        ('Rsxr_Stub("A", reinterpret_cast<void*>(&F), &r)', HookRow("A")),
        ('Rsxr_Ref("A", &g_var).Gate(kGate)', HookRow("A", ref="g_var")),
        ('Rsxr_WrapRow(Rsxr_Site("A").Gate(k), {2}, &B, &F).Gate(k)', HookRow("A", "F", "B", wrap=(2, 8, 0))),
        (
            'Rsxr_WrapRow(Rsxr_Site("A"), {3, RsxrMid::Conv::Cdecl, 32}, &B, nullptr, RsxrMid::Mode::Light)',
            HookRow("A", None, "B", mode=1, wrap=(3, 0, 32)),
        ),
    ],
)
def test_parse_row(text, row):
    assert parse_row(text) == row


@pytest.mark.parametrize(
    "text",
    ['Rsxr_New("A", &F)', 'Rsxr_Mid("A", Make())', 'Rsxr_WrapRow(Rsxr_Site("A"), kNoSuchFrame, &B, &F)', "Rsxr_Site()"],
)
def test_an_unknown_row_is_an_error(text):
    with pytest.raises((AssertionError, IndexError)):
        parse_row(text)


def test_macros_comments_and_generated_rows(tmp_path):
    feature = tmp_path / "features/example"
    feature.mkdir(parents=True)
    (feature / "ids.generated.h").write_text("#define IDS(X) \\\n    X(C) \\\n    X(D)\n", encoding="utf-8")
    (feature / "rows.generated.inc").write_text("ROW(E),\n", encoding="utf-8")
    (feature / "registration.cpp").write_text(
        '#include "features/example/ids.generated.h"\n'
        '#include "model/gates.h"\n'
        "#define ROW(id) Rsxr_Mid(#id, &F_##id).Light()\n"
        "#define LIST(id) ROW(id),\n"
        "const RsxrHook kA[] = {\n"
        '    Rsxr_Mid("A", &F).After(),\n'
        '    Rsxr_Mid("B", &F),  // .After()\n'
        "    IDS(LIST)\n"
        '#include "features/example/rows.generated.inc"\n'
        "};\n"
        "#undef ROW\n"
        "#define ROW(id) Rsxr_Site(#id)\n"
        "constexpr RsxrHook kB[] = {ROW(G)};\n",
        encoding="utf-8",
    )
    rows = hook_rows.read_rows(tmp_path)
    assert list(rows) == ["A", "B", "C", "D", "E", "G"]
    assert [sid for sid, row in rows.items() if row.after] == ["A"]
    assert [sid for sid, row in rows.items() if row.mode] == ["C", "D", "E"]
    assert rows["D"].callback == "F_D" and rows["G"] == HookRow("G")
