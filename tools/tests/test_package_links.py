"""package.ps1: release docs in the zip link to the docs site, never to repository files the zip does not carry."""

import re
import shutil
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[2]
SHELL = shutil.which("pwsh") or shutil.which("powershell")
SITE = (
    re.search(r"^site_url:\s*(\S+)", (ROOT / "mkdocs.yml").read_text(encoding="utf-8"), re.M).group(1).rstrip("/") + "/"
)
RELEASE = ROOT / "docs/release"
DOCS = sorted(RELEASE.glob("*.md"))
# What package.ps1 puts beside the docs.
ZIPPED = {d.name for d in DOCS} | {
    f"img/{p.name}" for p in (RELEASE / "img").iterdir() if p.suffix in (".png", ".html")
}


def zip_text(doc: Path) -> str:
    rel = doc.relative_to(ROOT).as_posix()
    cmd = [SHELL, "-NoProfile", "-File", str(ROOT / "scripts/package.ps1"), "-ReleaseDoc", rel]
    return subprocess.run(cmd, check=True, capture_output=True, text=True, encoding="utf-8").stdout


@pytest.mark.skipif(not SHELL, reason="needs PowerShell")
@pytest.mark.parametrize("doc", DOCS, ids=lambda d: d.name)
def test_release_doc_links_stay_in_the_zip_or_go_to_the_site(doc):
    text = zip_text(doc)
    for url in re.findall(r"\]\(([^)\s]+)[^)]*\)", text):
        path = url.split("#")[0]
        if url.startswith(SITE):
            path = path[len(SITE) :]
            assert path == "" or path.endswith("/"), url
        elif not re.match(r"https?://", url):
            assert path == "" or path in ZIPPED, url
    assert text.count("](") == doc.read_text(encoding="utf-8").count("](")


@pytest.mark.skipif(not SHELL, reason="needs PowerShell")
def test_readme_and_developer_links_map_to_site_pages():
    text = zip_text(ROOT / "docs/release/INSTALL.md")
    assert f"]({SITE})" in text  # ../../README.md is the site's home page
    assert "](../../README.md)" not in text
