"""Generate verified publish-preparation function copies and entry sites from the unpacked exe.

    uv run python tools/gen_publish.py
No archive or game-folder access. The reviewed edits are local to this checkout.
"""

from pathlib import Path
import struct
import gen_fncopy as fc
from rsxrlib.pe import load_text

REPO = Path(__file__).resolve().parents[1]
OUT = REPO / "src/features/publish/publish_specs.generated.h"
FNS = [
    fc.Fn(
        "PUBCL",
        0x8750C0,
        0x875424,
        arrays=False,
        edits={
            0x8751FC: ("call", "g_rsxr_callin_PubBaseG", 7),
            0x875205: ("call", "g_rsxr_callin_PubBaseB", 7),
            0x87522C: ("call", "g_rsxr_callin_PubClassify", 7),
            0x875233: (
                "bytes",
                "B9 46 00 00 00 83 C3 08 EB 03",
                (b"\xe9" + struct.pack("<i", 0x8753D2 - 0x875238) + b"\x90" * 5).hex(),
            ),
        },
    ),
    fc.Fn(
        "PUBTO",
        0x4E58E0,
        0x4E5936,
        arrays=False,
        edits={
            0x4E58E7: ("bytes", "05 4C 13 00 00", "05 C8 13 00 00"),
            0x4E58EE: ("call", "g_rsxr_callin_PUBTOLow", 7),  # ECX = tuning, EAX = open MIDI of the lowest string
        },
    ),
]


def results():
    text, base = load_text()
    return [(f, *fc.build(f, text, base)) for f in FNS]


def render():
    return fc.render(results(), generator="tools/gen_publish.py", specs="kRsxrPubSpecs", count="kRsxrPubSpecCount")


if __name__ == "__main__":
    OUT.write_text(render(), encoding="utf-8", newline="\n")
    print(f"{OUT}: {len(FNS)} functions")
