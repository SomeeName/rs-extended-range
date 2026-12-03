r"""Check that pull requests merged on the public repository are also in this (private) repository.

    uv run python tools/public_merged.py <public clone> [--ref main]

A release replaces the public tree with this repository's public files (docs/RELEASING.md), so a change merged on the
public repository and not brought here would be undone by the next release. This lists the public commits after the
last release commit ("Update to v...") and checks each one against the working tree here:

- `present`: its diff applies in reverse here, so the change is in this tree.
- `missing`: its diff applies forward here, so the change still has to be brought over (`git apply` it).
- `unclear`: neither applies (the files changed again since); compare by hand.

Exit code 1 when any commit is `missing` or `unclear`.
"""

from __future__ import annotations

import argparse
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
RELEASE_PREFIX = "Update to v"


def git(repo: Path, *args: str, data: bytes | None = None) -> subprocess.CompletedProcess:
    return subprocess.run(["git", "-C", str(repo), *args], input=data, capture_output=True)


def merged_commits(public: Path, ref: str) -> list[tuple[str, str]]:
    """(sha, subject) of the non-merge commits on `ref` after the newest release commit, oldest first."""
    out = git(public, "log", "--no-merges", "--format=%H%x09%s", ref)
    if out.returncode:
        raise SystemExit(out.stderr.decode(errors="replace").strip())
    commits = []
    for line in out.stdout.decode(errors="replace").splitlines():
        sha, _, subject = line.partition("\t")
        if subject.startswith(RELEASE_PREFIX):
            break
        commits.append((sha, subject))
    return commits[::-1]


def state(public: Path, private: Path, sha: str) -> str:
    diff = git(public, "show", "--format=", "--binary", sha).stdout
    if not diff.strip():
        return "present"  # an empty commit
    if git(private, "apply", "--check", "--reverse", "-", data=diff).returncode == 0:
        return "present"
    if git(private, "apply", "--check", "-", data=diff).returncode == 0:
        return "missing"
    return "unclear"


def main(argv: list[str]) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("public", type=Path, help="a clone of the public repository")
    ap.add_argument("--ref", default="main", help="the public branch to check (default: main)")
    ap.add_argument("--private", type=Path, default=ROOT, help=argparse.SUPPRESS)
    args = ap.parse_args(argv)
    commits = merged_commits(args.public, args.ref)
    bad = 0
    for sha, subject in commits:
        s = state(args.public, args.private, sha)
        bad += s != "present"
        print(f"{s:8} {sha[:10]} {subject}")
    print(f"{len(commits)} public commit(s) since the last release, {bad} not in this tree")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
