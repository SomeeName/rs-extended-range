r"""Report RSMods address literals that land on our sites (the weekly CI watch, .github/workflows/rsmods-watch.yml).

    uv run python tools/rsmods_watch.py RSMODS_CHECKOUT [--report report.md] [--commit SHA]

RSMods patches game code at fixed addresses. When one of its writes lands in a site pattern, our site stops matching
(beta.9.1 and 9.2 needed hotfixes for that). This tool needs no game files. It reads every hex literal in RSMods'
DLL sources and compares it with site_addrs.json (tools/gen_site_addrs.py):

  near   the literal lies within NEAR_BYTES of a site's pattern or write range
  ref    the literal equals an address in a site's fixed bytes, such as a table RSMods moves

RSMods writes 2022 locations as addresses and Learn & Play locations as offsets from the image base (Learn & Play
has ASLR), so every literal is checked as a 2022 address and as a Learn & Play offset. RSMods' byte-pattern scans and
addresses computed at run time are not covered.

Findings listed in tools/rsmods_watch_allow.json were reviewed and accepted. The tool prints every other finding and
every site without an address in one of the builds, writes the Markdown report and exits 1 if there is any.
"""

from __future__ import annotations

import argparse
import json
import re
import subprocess
import sys
from collections.abc import Sequence
from dataclasses import dataclass
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
ADDRS = ROOT / "site_addrs.json"
ALLOW = Path(__file__).with_name("rsmods_watch_allow.json")
# The private-only features' sites and allowlist entries, absent from the public tree (.publicignore).
PRIVATE_ADDRS = ROOT / "site_addrs_private.json"
PRIVATE_ALLOW = Path(__file__).with_name("rsmods_watch_allow_private.json")
NEAR_BYTES = 16
PREFERRED_BASE = 0x400000
SOURCE_DIR = "DLL"
SOURCE_SUFFIXES = {".cpp", ".hpp", ".h"}
SKIP_DIRS = {"Tests", "Lib"}  # RSMods' unit tests and third-party libraries
# Shorter literals are sizes and flags, not image addresses. A literal can end in a suffix such as u or ul.
HEX_LITERAL = re.compile(r"\b0x([0-9A-Fa-f]{5,8})[uUlL]*\b")
SNIPPET_CHARS = 120
BUILDS = ("sept", "lp")


@dataclass(frozen=True)
class Literal:
    value: int
    where: str  # file:line
    line: str


@dataclass(frozen=True)
class Finding:
    build: str
    site: str
    how: str  # "near" or "ref"
    value: int
    literal: Literal

    @property
    def key(self) -> tuple[str, str, int]:
        return self.build, self.site, self.value


def literals(rsmods: Path) -> list[Literal]:
    """Every hex literal of at least five digits in RSMods' DLL sources."""
    out = []
    for path in sorted((rsmods / SOURCE_DIR).rglob("*")):
        if path.suffix.lower() not in SOURCE_SUFFIXES or SKIP_DIRS & set(path.relative_to(rsmods).parts):
            continue
        rel = path.relative_to(rsmods).as_posix()
        for num, line in enumerate(path.read_text(encoding="utf-8", errors="replace").splitlines(), 1):
            for m in HEX_LITERAL.finditer(line):
                out.append(Literal(int(m.group(1), 16), f"{rel}:{num}", line.strip()[:SNIPPET_CHARS]))
    return out


def readings(build: str, value: int) -> list[int]:
    """The address a literal stands for in one build, at the preferred base."""
    return [PREFERRED_BASE + value] if build == "lp" else [value]


class Sites:
    """site_addrs.json, parsed into integer ranges and referenced values per build."""

    def __init__(self, doc: dict):
        self.ranges: dict[str, list[tuple[str, int, int]]] = {}
        self.refs: dict[str, dict[int, list[str]]] = {}
        for build in BUILDS:
            ranges, refs = [], {}
            for sid, entry in doc[build]["sites"].items():
                for key in ("pattern", "write"):
                    if key in entry:
                        start, end = (int(v, 16) for v in entry[key])
                        ranges.append((sid, start, end))
                for v in entry["refs"]:
                    refs.setdefault(int(v, 16), []).append(sid)
            self.ranges[build], self.refs[build] = ranges, refs

    def match(self, lit: Literal) -> list[Finding]:
        found: dict[tuple, Finding] = {}
        for build in BUILDS:
            for addr in readings(build, lit.value):
                for sid, start, end in self.ranges[build]:
                    if start - NEAR_BYTES <= addr < end + NEAR_BYTES:
                        found.setdefault((build, sid), Finding(build, sid, "near", lit.value, lit))
                for sid in self.refs[build].get(addr, []):
                    found.setdefault((build, sid), Finding(build, sid, "ref", lit.value, lit))
        return list(found.values())


ANY_SITE = "*"


def load_addrs(path: Path, private: Path) -> dict:
    """site_addrs.json, with the private sites added when their file is there."""
    doc = json.loads(path.read_text(encoding="utf-8"))
    if private.exists():
        extra = json.loads(private.read_text(encoding="utf-8"))
        for build in BUILDS:
            doc[build]["sites"].update(extra[build]["sites"])
            doc[build]["missing"] += extra[build]["missing"]
    return doc


def load_allow(path: Path) -> set[tuple[str, str, int]]:
    """Allowlist keys (build, site, literal value). Site "*" covers every site, for globals RSMods only reads."""
    keys = set()
    for entry in json.loads(path.read_text(encoding="utf-8"))["allow"]:
        if not entry.get("reason") or entry["build"] not in BUILDS:
            raise ValueError(f"allowlist entry needs a build in {BUILDS} and a reason: {entry}")
        keys.add((entry["build"], entry["site"], int(entry["value"], 16)))
    return keys


def allowed(f: Finding, allow: set[tuple[str, str, int]]) -> bool:
    return f.key in allow or (f.build, ANY_SITE, f.value) in allow


def check(rsmods: Path, doc: dict, allow: set[tuple[str, str, int]]) -> list[Finding]:
    """The findings that are not in the allowlist, one per (build, site, literal value) and source line."""
    sites = Sites(doc)
    new = [f for lit in literals(rsmods) for f in sites.match(lit) if not allowed(f, allow)]
    return sorted(set(new), key=lambda f: (f.site, f.build, f.value, f.literal.where))


def unchecked(doc: dict) -> list[str]:
    """The sites without an address, as "site (build)"."""
    return [f"{sid} ({build})" for build in BUILDS for sid in doc[build]["missing"]]


def report(findings: list[Finding], commit: str, missing: Sequence[str] = ()) -> str:
    lines = [f"RSMods develop commit checked: `{commit}`", ""]
    if missing:
        lines += [
            f"Not checked, because `site_addrs.json` has no address for them: {', '.join(missing)}. "
            "Run `tools/gen_site_addrs.py` and fix what it reports.",
            "",
        ]
    if not findings:
        lines.append("No new overlaps with our sites.")
        return "\n".join(lines) + "\n"
    lines += [
        "These RSMods address literals land on or next to one of our sites and are not in "
        "`tools/rsmods_watch_allow.json`. Check whether RSMods writes there, then fix the site or add a reviewed "
        "allowlist entry.",
        "",
        "| Site | Build | Match | Literal | RSMods source |",
        "|---|---|---|---|---|",
    ]
    for f in findings:
        snippet = f.literal.line.replace("|", "\\|").replace("`", "'")
        lines.append(f"| {f.site} | {f.build} | {f.how} | 0x{f.value:08X} | `{f.literal.where}` {snippet} |")
    return "\n".join(lines) + "\n"


def head_commit(rsmods: Path) -> str:
    done = subprocess.run(["git", "-C", str(rsmods), "rev-parse", "HEAD"], capture_output=True, text=True)
    return done.stdout.strip() or "unknown"


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("rsmods", type=Path, help="checkout of Lovrom8/RSMods")
    ap.add_argument("--report", type=Path, help="write the Markdown report here")
    ap.add_argument("--commit", help="RSMods commit to name in the report (default: the checkout's HEAD)")
    args = ap.parse_args()
    doc = load_addrs(ADDRS, PRIVATE_ADDRS)
    allow = load_allow(ALLOW) | (load_allow(PRIVATE_ALLOW) if PRIVATE_ALLOW.exists() else set())
    findings = check(args.rsmods, doc, allow)
    missing = unchecked(doc)
    text = report(findings, args.commit or head_commit(args.rsmods), missing)
    if args.report:
        args.report.write_text(text, encoding="utf-8")
    print(text, end="")
    return 1 if findings or missing else 0


if __name__ == "__main__":
    sys.exit(main())
