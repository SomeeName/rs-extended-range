"""Write the hand-edited site tables (sites.json, src/features/*/sites.json) in the layout of rsxrlib.sitetable.dump.

    uv run python tools/format_sites.py           rewrite the tables in place
    uv run python tools/format_sites.py --check   exit 1 when a table is not in that layout (run by format.ps1)

Only the layout changes: the parsed content stays the same.
"""

import json
import sys
from pathlib import Path

from rsxrlib.sitetable import dump

ROOT = Path(__file__).resolve().parent.parent


def tables() -> list[Path]:
    return [ROOT / "sites.json", *sorted((ROOT / "src" / "features").glob("*/sites.json"))]


def main(argv: list[str]) -> int:
    check = "--check" in argv
    bad = []
    for path in tables():
        text = path.read_text(encoding="utf-8")
        want = dump(json.loads(text))
        if text == want:
            continue
        if check:
            bad.append(path.relative_to(ROOT).as_posix())
        else:
            path.write_text(want, encoding="utf-8", newline="\n")
    for name in bad:
        print(f"{name}: not in the site table layout; run tools/format_sites.py")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
