"""Publish preparation: switches and verified generated ports, never turn on an unaudited count."""

from pathlib import Path
import itertools
from game_requirements import requires_exe
from rsxrlib import sitetable
from rsxrlib.pe import load_text
import sitecheck

REPO = Path(__file__).resolve().parents[2]


def test_publish_sites_exist_and_require_all_five_native_layouts():
    sites = sitetable.load(REPO / "sites.json")[1]
    ports = [s for s in sites if getattr(s, "publish", "") == "native"]
    assert ports, "publish ports have not been registered"
    for bits in itertools.product((False, True), repeat=6):
        state = dict(zip(("strings", "fretgrid", "colours", "pitch", "nextgrid", "publish"), bits))
        for s in ports:
            assert sitecheck.written_under(s, state) == all(bits)


def test_publish_off_preserves_every_original_site_selection():
    sites = sitetable.load(REPO / "sites.json")[1]
    for bits in itertools.product((False, True), repeat=5):
        state = dict(zip(("strings", "fretgrid", "colours", "pitch", "nextgrid"), bits))
        expected = [s.id for s in sites if not s.id.startswith("PUB") and sitecheck.written_under(s, state)]
        state["publish"] = False
        assert [s.id for s in sites if sitecheck.written_under(s, state)] == expected


# The three count guards of Rnd_NextNote_Register 0x7A5D50. The stock bytes are frozen here, and the image test below
# checks them against the game.
GUARDS = {
    "PUBNN1": (0x7A607C, "66 3B 8A 00 0D 00 00"),  # cmp cx,[edx+0D00h]
    "PUBNN3": (0x7A5FF2, "80 7D FA 06"),  # cmp byte [ebp-6],6
    "PUBNN4": (0x7A601E, "80 7D FA 06"),
}


def test_nextgrid_guards_change_only_the_count_immediate():
    sites = {s.id: s for s in sitetable.load(REPO / "sites.json")[1]}
    for sid in ("PUBNN3", "PUBNN4"):
        stock, new = bytes.fromhex(GUARDS[sid][1]), bytes(sites[sid].write)
        assert new[:-1] == stock[:-1]
        assert (stock[-1], new[-1]) == (6, 8)
    # The loop end compares with the count itself instead of the grid's: cmp cx,8 and three nops.
    assert bytes(sites["PUBNN1"].write) == bytes.fromhex("66 83 F9 08 90 90 90")


@requires_exe
def test_nextgrid_guards_sit_on_the_stock_bytes_of_the_game():
    text, base = load_text()
    sites = {s.id: s for s in sitetable.load(REPO / "sites.json")[1]}
    for sid, (va, stock) in GUARDS.items():
        ok, message, start, _ = sitecheck.check_site(text, base, sites[sid])
        assert ok, f"{sid}: {message}"
        raw = bytes.fromhex(stock)
        assert (start, sites[sid].length) == (va, len(raw)), sid
        assert text[va - base : va - base + len(raw)] == raw, sid
