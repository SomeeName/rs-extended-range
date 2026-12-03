"""The publication grid sites in sites.json are the rows tools/gen_publish_grid.py builds from the game exe."""

from __future__ import annotations

import json
from pathlib import Path

import gen_publish_grid
from game_requirements import requires_exe

pytestmark = requires_exe

# These two rows were edited by hand after they were generated: the table keeps a shorter pattern (a prefix of the
# generated one, PUBFA's stops before the FretGrid site FG4) and a note that explains the hook.
HAND_EDITED = ("PUBFA", "PUBBC")


def table_rows() -> dict[str, dict]:
    doc = json.loads((Path(__file__).resolve().parents[2] / "sites.json").read_text(encoding="utf-8"))
    return {s["id"]: s for s in doc["sites"]}


def test_every_generated_site_is_in_the_table():
    have = table_rows()
    for want in gen_publish_grid.manifest()["sites"]:
        got = have[want["id"]]
        if want["id"] in HAND_EDITED:
            assert want["pattern"].startswith(got["pattern"]), want["id"]
            ignore = ("pattern", "note")
            assert {k: v for k, v in got.items() if k not in ignore} == {
                k: v for k, v in want.items() if k not in ignore
            }
        else:
            assert got == want


def test_every_spec_has_one_site_and_one_registry_line():
    manifest = gen_publish_grid.manifest()
    ids = [name for name, *_ in gen_publish_grid.SPECS]
    assert [s["id"] for s in manifest["sites"]] == ids
    assert len(manifest["registry"]) == len(ids)
