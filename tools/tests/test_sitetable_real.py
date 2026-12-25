"""Real site metadata against compiled registration macros and their generator-owned includes."""

import json
import re

import private_features
import pytest
import sitecheck
from rsxrlib import sitetable

from emu_common import SITES
from registration_harness import registered_rows

GATES = [
    ("strings", "Strings"),
    ("fretgrid", "Fretgrid"),
    ("nextgrid", "Nextgrid"),
    ("pitch", "Pitch"),
    ("publish", "Publish"),
    ("tuner", "Tuner"),
]


@pytest.fixture(scope="module")
def rows(tmp_path_factory):
    return registered_rows(tmp_path_factory.mktemp("registrations"))


def _sites():
    return sitetable.load(SITES)[1]


def test_real_sites_json_checksum():
    checksum, _ = sitetable.load(SITES)
    assert checksum == 0x00B13D7C


def test_every_site_has_exactly_one_registered_owner(rows):
    sites = _sites()
    # Fast mode is an early byte patch with its own writer, rather than a hook-table row.
    fast = {s.id for s in sites if s.group == "fast"}
    assert fast == set(private_features.get("FAST_SITES", ()))  # [test] fast: the private extras
    assert set(rows) == {s.id for s in sites} - fast
    for site in sites:
        if site.id in fast:
            assert site.kind == "bytes"
        else:
            assert rows[site.id].startswith("Rsxr_Ref(") == (site.kind in sitetable.REF_KINDS), site.id


@pytest.mark.parametrize("field,gate", GATES)
def test_native_site_metadata_matches_registration_gates(rows, field, gate):
    registered = {
        sid
        for sid, row in rows.items()
        if re.search(rf"kRsxrGate{gate}\b", row) or (field == "nextgrid" and row.startswith("NgHook("))
    }
    assert registered, f"no registered {field} sites found"
    assert {s.id for s in _sites() if getattr(s, field) == "native"} == registered


@pytest.mark.parametrize("field", [field for field, _ in GATES])
def test_a_layout_field_other_than_native_is_refused(tmp_path, field):
    doc = json.loads(SITES.read_text(encoding="utf-8"))
    path = tmp_path / "sites.json"
    path.write_text(json.dumps(doc | {"sites": [doc["sites"][0] | {field: "legacy"}]}), encoding="utf-8")
    with pytest.raises(sitetable.SiteError, match=f"{field} must be native"):
        sitetable.load(path)


def test_shipped_switches_write_every_site():
    shipped = dict.fromkeys(sitecheck.SWITCH_NAMES, True)
    assert [s.id for s in _sites() if not sitecheck.written_under(s, shipped)] == []
