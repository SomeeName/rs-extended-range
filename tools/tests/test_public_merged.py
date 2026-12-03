"""tools/public_merged.py: public commits after the last release are reported present, missing or unclear."""

from __future__ import annotations

import subprocess
from pathlib import Path

import public_merged


def git(repo: Path, *args: str) -> None:
    subprocess.run(["git", "-C", str(repo), *args], check=True, capture_output=True)


def commit(repo: Path, files: dict[str, str], msg: str) -> None:
    for name, text in files.items():
        (repo / name).write_text(text, encoding="utf-8", newline="\n")
    git(repo, "add", "-A")
    git(repo, "-c", "user.name=t", "-c", "user.email=t@t", "commit", "-q", "-m", msg)


def setup(tmp_path: Path) -> tuple[Path, Path]:
    public, private = tmp_path / "public", tmp_path / "private"
    for repo in (public, private):
        repo.mkdir()
        git(repo, "init", "-q", "-b", "main")
    base = {"a.txt": "one\ntwo\nthree\n", "b.txt": "x\ny\nz\n"}
    commit(public, {"old.txt": "before the release\n"}, "Older work")
    commit(public, base, "Update to v1.0.0")
    commit(private, base, "Base")
    return public, private


def test_present_missing_and_unclear(tmp_path: Path) -> None:
    public, private = setup(tmp_path)
    commit(public, {"a.txt": "one\nTWO\nthree\n"}, "Fix a")
    commit(public, {"b.txt": "x\nY\nz\n"}, "Fix b")
    commit(public, {"c.txt": "new\n"}, "Add c")
    # Here: "Fix a" brought over, b.txt changed differently, c.txt not brought over.
    commit(private, {"a.txt": "one\nTWO\nthree\n", "b.txt": "x\nQ\nz\n"}, "Work")

    commits = public_merged.merged_commits(public, "main")
    assert [s for _, s in commits] == ["Fix a", "Fix b", "Add c"]
    got = [public_merged.state(public, private, sha) for sha, _ in commits]
    assert got == ["present", "unclear", "missing"]
    assert public_merged.main([str(public), "--private", str(private)]) == 1


def test_nothing_since_the_release(tmp_path: Path) -> None:
    public, private = setup(tmp_path)

    assert public_merged.merged_commits(public, "main") == []
    assert public_merged.main([str(public), "--private", str(private)]) == 0
