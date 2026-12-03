"""Load and validate sites.json (shared by gen_sites.py and sitecheck.py)."""

from __future__ import annotations

import json
import re
from dataclasses import dataclass
from pathlib import Path

KINDS = {"jmp", "jmp_atomic8", "rel32", "call", "ref", "callref", "bytes"}
# Never written: "ref" binds the dword at the site, "callref" the destination of the E8 call there.
REF_KINDS = {"ref", "callref"}


class SiteError(ValueError):
    pass


def dump(doc: dict) -> str:
    """The text of a site table: two-space indent, one member per line, members in their given order."""
    return json.dumps(doc, indent=2, ensure_ascii=False) + "\n"


def upsert(path: Path, sites: list[dict], replace_prefix: str | None = None) -> int:
    """Write rows into the "sites" array and return how many were added. The table is written with dump().

    Without `replace_prefix`, only rows whose id is missing are appended and every existing row stays as it is. With
    it, every row whose id starts with the prefix is removed first and all given rows are appended at the end of the
    array; the other rows stay as they are.
    """
    doc = json.loads(path.read_text(encoding="utf-8"))
    if replace_prefix is not None:
        doc["sites"] = [s for s in doc["sites"] if not s["id"].startswith(replace_prefix)]
    have = {s["id"] for s in doc["sites"]}
    new = []
    for site in sites:
        if site["id"] not in have:
            new.append(site)
            have.add(site["id"])
    if not new and replace_prefix is None:
        return 0
    doc["sites"].extend(new)
    path.write_text(dump(doc), encoding="utf-8", newline="\n")
    return len(new)


def append_missing(path: Path, sites: list[dict]) -> int:
    """Append missing rows, keeping the existing ones."""
    return upsert(path, sites)


@dataclass(frozen=True)
class Site:
    id: str
    pattern: str
    offset: int
    expect: bytes
    kind: str
    length: int
    target: tuple[int, int, int] | None  # (rel_at, rel_size, insn_end), relative to the site
    need: str
    note: str
    write: bytes = b""  # kind "bytes": the bytes written over `expect` (same length)
    strings: str = ""  # "native": written only with the native GuitarStrings
    fretgrid: str = ""  # "native": written only with [neck] native_fretgrid=1
    pitch: str = ""  # "native": written only with [neck] native_pitch=1
    nextgrid: str = ""  # "native": written only with the native next-note grid
    publish: str = ""  # "native": request + all five native layouts
    tuner: str = ""  # "native": written only with the native tuner (features/tuner/hooks.h)
    group: str = ""  # "psarc": the plain-PSARC unit (features/psarc/psarc.h), "fast": [test] fast (features/testdrive/testdrive.h); both
    # patched early on their own, not in kRsxrSites


def parse_pattern(text: str) -> list[int | None]:
    out: list[int | None] = []
    for tok in text.split():
        if tok == "??":
            out.append(None)
        elif re.fullmatch(r"[0-9A-Fa-f]{2}", tok):
            out.append(int(tok, 16))
        else:
            raise SiteError(f"bad pattern token {tok!r}")
    if not out:
        raise SiteError("empty pattern")
    return out


def _int(v) -> int:
    return int(v, 0) if isinstance(v, str) else int(v)


def feature_files(path, without=()) -> list[Path]:
    """A feature's own sites (src/features/<name>/sites.json next to the main table), in name order. A feature that is
    not in the checkout (the public tree has no private extras) or is built without (`without`) adds none."""
    return [
        p for p in sorted((Path(path).parent / "src" / "features").glob("*/sites.json")) if p.parent.name not in without
    ]


def load_lp(path, without=()) -> dict | None:
    """sites_lp.json next to the main table, with the rows of every feature's own sites_lp.json (feature_files)."""
    lp_path = Path(path).with_name("sites_lp.json")
    if not lp_path.exists():
        return None
    doc = json.loads(lp_path.read_text(encoding="utf-8"))
    for extra in feature_files(path, without):
        own = extra.with_name("sites_lp.json")
        if own.exists():
            doc["sites"] += json.loads(own.read_text(encoding="utf-8"))["sites"]
    return doc


def load(path, without=()) -> tuple[int, list[Site]]:
    """The main table, then every feature's own sites (feature_files)."""
    doc = json.loads(Path(path).read_text(encoding="utf-8"))
    checksum = _int(doc["pe_checksum"])
    raws = list(doc["sites"])
    for extra in feature_files(path, without):
        raws += json.loads(extra.read_text(encoding="utf-8"))["sites"]
    sites: list[Site] = []
    seen: set[str] = set()
    for raw in raws:
        sid = raw["id"]
        if sid in seen:
            raise SiteError(f"duplicate id {sid}")
        seen.add(sid)
        kind = raw["kind"]
        if kind not in KINDS:
            raise SiteError(f"{sid}: unknown kind {kind!r}")
        parse_pattern(raw["pattern"])
        expect = bytes.fromhex(raw["expect"])
        if kind == "rel32":
            length, target = 4, (0, 4, 4)
        elif kind == "ref":
            # data reference: never written; the resolved value is the dword at the site
            length, target = 4, None
            if raw.get("target"):
                raise SiteError(f"{sid}: a ref site has no branch target")
        elif kind == "bytes":
            # in-place byte patch (an immediate, a displacement, a loop bound): `write` replaces `expect`
            write = bytes.fromhex(raw.get("write", ""))
            if not write or len(write) != len(expect):
                raise SiteError(f"{sid}: a bytes site needs `write` with as many bytes as `expect`")
            if write == expect:
                raise SiteError(f"{sid}: `write` equals `expect`")
            length, target = len(write), None
        elif kind in ("call", "callref"):
            if expect[:1] != b"\xe8":
                raise SiteError(f"{sid}: a {kind} site must start with E8")
            length, target = 5, (1, 4, 5)
        else:
            length = _int(raw["length"])
            if not 5 <= length <= 16:
                raise SiteError(f"{sid}: length {length} out of range 5..16")
            t = raw.get("target")
            target = (_int(t["rel_at"]), _int(t["rel_size"]), _int(t["insn_end"])) if t else None
            if target and target[1] not in (1, 4):
                raise SiteError(f"{sid}: rel_size must be 1 or 4")
        if len(expect) < length:
            raise SiteError(f"{sid}: expect has {len(expect)} bytes, needs at least {length}")
        strings = raw.get("strings", "")
        if strings not in ("", "native"):
            raise SiteError(f"{sid}: strings must be native (the S7 object went in 1.0)")
        fretgrid = raw.get("fretgrid", "")
        if fretgrid not in ("", "native"):
            raise SiteError(f"{sid}: fretgrid must be native")
        pitch = raw.get("pitch", "")
        if pitch not in ("", "native"):
            raise SiteError(f"{sid}: pitch must be native")
        nextgrid = raw.get("nextgrid", "")
        publish = raw.get("publish", "")
        if publish not in ("", "native"):
            raise SiteError(f"{sid}: publish must be native")
        if nextgrid not in ("", "native"):
            raise SiteError(f"{sid}: nextgrid must be native (R7b / N9 went in 1.0)")
        tuner = raw.get("tuner", "")
        if tuner not in ("", "native"):
            raise SiteError(f"{sid}: tuner must be native (the legacy tuner went in 1.0)")
        group = raw.get("group", "")
        if group not in ("", "psarc", "fast"):
            raise SiteError(f"{sid}: group must be psarc or fast")
        sites.append(
            Site(
                sid,
                raw["pattern"],
                _int(raw["offset"]),
                expect,
                kind,
                length,
                target,
                raw.get("need", "M"),
                raw.get("note", ""),
                bytes.fromhex(raw["write"]) if kind == "bytes" else b"",
                strings,
                fretgrid,
                pitch,
                nextgrid,
                publish,
                tuner,
                group,
            )
        )
    return checksum, sites
