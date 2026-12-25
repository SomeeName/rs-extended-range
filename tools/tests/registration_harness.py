"""Read hook rows after MSVC expands their macros and generator-owned includes."""

from hook_rows import parse_row, table_rows
from native_harness import ROOT, preprocess_sources


def registered_rows(tmp_path) -> dict[str, str]:
    """Site id -> the C++ text of its row."""
    sources = sorted((ROOT / "src/features").glob("*/registration.cpp"))
    assert sources, "no registration sources found"
    rows = {}
    for row in table_rows(preprocess_sources(sources, tmp_path)):
        sid = parse_row(row).sid
        assert sid not in rows, f"duplicate registration: {sid}"
        rows[sid] = row
    assert rows, "no hook arrays found in preprocessed registrations"
    return rows
