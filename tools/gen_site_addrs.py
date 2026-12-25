r"""sites.json + both game images -> site_addrs.json, the addresses of every site in both builds.

    uv run python tools/gen_site_addrs.py [--check]

The file holds numbers only, no game bytes. For each site and build it lists:

  pattern  the address range the site's pattern covers, [start, end)
  write    the range the mod writes, [start, end). Sites that only read the game have none.
  refs     every absolute image address in the code there that the site depends on (data tables, globals, function
           pointers): at least one of its bytes is a fixed byte of the pattern or an `expect` byte. When RSMods
           moves such a table, the site is no longer found. The CI watch of RSMods (tools/rsmods_watch.py) compares
           these with the address literals in RSMods' source.

Learn & Play addresses are given at the preferred base 0x400000. A site whose pattern does not match exactly once is
listed under `missing`, and the tool exits 1. With --check the tool only compares the file with a fresh run and exits
1 when it is stale.
"""

from __future__ import annotations

import argparse
import json
import sys
from collections import Counter
from dataclasses import dataclass, replace
from pathlib import Path

import capstone

import lp_addrmap
import sitecheck
from rsxrlib import game_files
from rsxrlib.sitetable import REF_KINDS, load, load_lp, parse_pattern

ROOT = Path(__file__).resolve().parents[1]
SITES = ROOT / "sites.json"
OUT = ROOT / "site_addrs.json"
# Sites of the private-only features go to their own file, which .publicignore keeps out of the public tree.
PRIVATE_OUT = ROOT / "site_addrs_private.json"
PUBLICIGNORE = ROOT / ".publicignore"
FEATURE_DIR = "src/features/"
PREFERRED_BASE = 0x400000  # Learn & Play addresses are stored at this base, as in sites_lp.json
ADDRESS_DIGITS = 8
ADDRESS_BYTES = 4
BUILDS = ("sept", "lp")
# Decoding starts at every byte from this far before a site and falls into step within a few instructions.
LEAD_BYTES = 64


def hexaddr(value: int) -> str:
    return f"0x{value:0{ADDRESS_DIGITS}X}"


@dataclass(frozen=True)
class Row:
    """One site in one build."""

    id: str
    pattern: str
    offset: int
    expect: bytes
    kind: str
    length: int

    @property
    def anchor(self) -> int | None:
        """The offset where an instruction starts for sure. A ref or a bytes site can lie inside an instruction."""
        return None if self.kind in ("ref", "rel32", "bytes") else self.offset


class Build:
    """The two images of one build. Sites are looked up in the unpacked one, the game as it is in memory. The code is
    decoded in the analysis one, which has plain import calls where the game has VMProtect stubs with a stray byte
    behind them."""

    def __init__(self, unpacked: Path, analysis: Path):
        self.live, self.code = lp_addrmap.Image(unpacked), lp_addrmap.Image(analysis)
        self.text = bytes(self.live.mem[self.live.text0 : self.live.text1])

    def find(self, pattern: list[int | None]) -> int | None:
        """The RVA of the pattern's only match, or None."""
        hits = sitecheck.find_all(self.text, pattern)
        return self.live.text0 + hits[0] if len(hits) == 1 else None

    def is_address(self, rva: int) -> bool:
        """The image's headers are left out: a value there is a constant such as 0x400000."""
        return self.live.text0 <= rva < self.live.size

    def boundaries(self, start: int, end: int, anchor: int | None) -> list[capstone.CsInsn]:
        """The instructions that touch [start, end), decoded in step with the code before them and with `anchor`."""
        base = self.code.base
        votes: Counter[int] = Counter()
        stop = start if anchor is None else anchor
        for lead in range(max(start - LEAD_BYTES, self.code.text0), start + 1):
            touching = [i for i in self.code.insns(base + lead, stop - lead) if i.address + i.size > base + start]
            in_step = anchor is None or any(i.address == base + anchor for i in touching)
            if touching and in_step:
                votes[touching[0].address - base] += 1
        if not votes:
            raise SystemExit(f"no instruction start found before {hexaddr(PREFERRED_BASE + start)}")
        first = votes.most_common(1)[0][0]
        return [i for i in self.code.insns(base + first, end - first) if i.address < base + end]

    def refs(self, fixed: set[int], anchor: int | None) -> list[int]:
        """The RVAs of the image addresses that have at least one byte in `fixed`."""
        start, end = min(fixed), max(fixed) + 1
        insns = self.boundaries(start, end, anchor)
        last = insns[-1]
        if last.address + last.size < self.code.base + end:
            raise SystemExit(f"the code at {hexaddr(PREFERRED_BASE + start)} cannot be decoded to its end")
        found = set()
        for insn in insns:
            at = insn.address - self.code.base
            for off, value in self.code.abs_fields(insn):
                if value is None or fixed.isdisjoint(range(at + off, at + off + ADDRESS_BYTES)):
                    continue
                if self.is_address(value - self.code.base):
                    found.add(value - self.code.base)
        return sorted(found)


def place(build: Build, rows: list[Row]) -> dict:
    """{id: addresses} of every site that is found."""
    sites = {}
    for row in rows:
        pattern = parse_pattern(row.pattern)
        start = build.find(pattern)
        if start is None:
            continue
        site = start + row.offset
        entry = {"pattern": [hexaddr(PREFERRED_BASE + v) for v in (start, start + len(pattern))]}
        if row.kind not in REF_KINDS:
            entry["write"] = [hexaddr(PREFERRED_BASE + v) for v in (site, site + row.length)]
        fixed = {start + i for i, byte in enumerate(pattern) if byte is not None}
        fixed.update(range(site, site + len(row.expect)))
        anchor = None if row.anchor is None else start + row.anchor
        entry["refs"] = [hexaddr(PREFERRED_BASE + v) for v in build.refs(fixed, anchor)]
        sites[row.id] = entry
    return sites


def private_features() -> tuple[str, ...]:
    """The feature folders .publicignore keeps private. The public tree has no .publicignore, so none."""
    if not PUBLICIGNORE.exists():
        return ()
    lines = (line.strip() for line in PUBLICIGNORE.read_text(encoding="utf-8").splitlines())
    return tuple(line[len(FEATURE_DIR) : -1] for line in lines if line.startswith(FEATURE_DIR) and line.endswith("/"))


def build(private: bool = False) -> dict:
    """The public sites, or with private=True only the sites of the private-only features."""
    _, every = load(SITES)
    _, public = load(SITES, without=private_features())
    public_ids = {s.id for s in public}
    sept = [s for s in every if (s.id not in public_ids) == private]
    sept_rows = [Row(s.id, s.pattern, s.offset, s.expect, s.kind, s.length) for s in sept]
    in_lp = {r["id"]: r for r in load_lp(SITES)["sites"]}
    lp_rows = [
        replace(
            row,
            pattern=in_lp[row.id]["pattern"],
            offset=int(in_lp[row.id]["offset"]),
            expect=bytes.fromhex(in_lp[row.id]["expect"]),
        )
        for row in sept_rows
        if row.id in in_lp
    ]
    parts = {
        "sept": place(Build(game_files.UNPACKED_EXE, game_files.ANALYSIS_EXE), sept_rows),
        "lp": place(Build(game_files.LP_UNPACKED_EXE, game_files.LP_ANALYSIS_EXE), lp_rows),
    }
    doc: dict = {
        "note": "Generated by tools/gen_site_addrs.py from sites.json and the game images - do not edit. "
        "Addresses only; Learn & Play at the preferred base 0x400000."
    }
    for name, sites in parts.items():
        doc[name] = {"sites": sites, "missing": sorted(row.id for row in sept_rows if row.id not in sites)}
    return doc


def documents() -> dict[Path, dict]:
    """Each output file and its content. The private file exists only in a checkout with private features."""
    docs = {OUT: build()}
    if private_features():
        docs[PRIVATE_OUT] = build(private=True)
    return docs


def report_missing(doc: dict) -> bool:
    """Name the sites without addresses. They would not be compared with RSMods."""
    for name in BUILDS:
        if doc[name]["missing"]:
            print(f"not found in the {name} image: {', '.join(doc[name]['missing'])}", file=sys.stderr)
    return any(doc[name]["missing"] for name in BUILDS)


def dump(doc: dict) -> str:
    """One site per line, so a changed site shows up as a one-line diff."""
    lines = ["{", f'  "note": {json.dumps(doc["note"])},']
    for bi, name in enumerate(BUILDS):
        part = doc[name]
        lines.append(f'  "{name}": {{')
        lines.append(f'    "missing": {json.dumps(part["missing"])},')
        lines.append('    "sites": {')
        items = list(part["sites"].items())
        for i, (sid, entry) in enumerate(items):
            comma = "," if i < len(items) - 1 else ""
            lines.append(f"      {json.dumps(sid)}: {json.dumps(entry)}{comma}")
        lines.append("    }")
        lines.append("  }," if bi == 0 else "  }")
    lines.append("}")
    return "\n".join(lines) + "\n"


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true", help="exit 1 when site_addrs.json is stale")
    args = ap.parse_args()
    docs = documents()
    missing = [report_missing(doc) for doc in docs.values()]
    files = {path: dump(doc) for path, doc in docs.items()}
    if args.check:
        stale = [
            path.name for path, text in files.items() if not path.exists() or path.read_text(encoding="utf-8") != text
        ]
        if stale:
            print(f"{', '.join(stale)} stale: run uv run python tools/gen_site_addrs.py", file=sys.stderr)
        return 1 if stale or any(missing) else 0
    for path, text in files.items():
        path.write_text(text, encoding="utf-8", newline="\n")
        print(f"wrote {path.name}")
    return 1 if any(missing) else 0


if __name__ == "__main__":
    sys.exit(main())
