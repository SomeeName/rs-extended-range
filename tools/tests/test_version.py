"""RSXR_VERSION must name the newest changelog release, so a build never shows a stale version."""

import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def test_version_matches_newest_changelog_release():
    version = re.search(r'RSXR_VERSION "([^"]+)"', (ROOT / "src/version.h").read_text()).group(1)
    changelog = (ROOT / "docs/release/CHANGELOG.md").read_text(encoding="utf-8")
    # The heading forms scripts/release.ps1 accepts: `## 1.0.0`, `## [1.0.0]`, both also with ` - <date>`.
    newest = re.search(r"^##[ \t]+\[?(\d[^\s\]]*)\]?(?:[ \t]+-[ \t]+.+)?[ \t]*$", changelog, re.M).group(1)
    assert version.removesuffix("-dev") == newest


def test_numeric_version_matches_the_version_string():
    header = (ROOT / "src/version.h").read_text()
    version = re.search(r'RSXR_VERSION "(\d+)\.(\d+)\.(\d+)', header).groups()
    numeric = tuple(re.search(rf"RSXR_VERSION_{part} (\d+)", header).group(1) for part in ("MAJOR", "MINOR", "PATCH"))
    assert numeric == version
