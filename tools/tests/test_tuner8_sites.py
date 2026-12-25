"""Native tuner sites are written only with the native tuner and its layouts, and the tuner switch changes no other
site."""

import itertools

import sitecheck
from rsxrlib import sitetable
from emu_common import SITES


def _sites():
    return sitetable.load(SITES)[1]


def _effective(state):
    return state["tuner"] and state["strings"] and state["fretgrid"] and state["colours"]


def test_native_tuner_sites_require_the_switch_and_its_layouts_in_every_configuration():
    sites = _sites()
    native = [s for s in sites if s.tuner == "native"]
    assert len(native) == 7 + 31
    assert all(s.id.startswith(("TU8", "TS8")) for s in native)
    for bits in itertools.product((False, True), repeat=len(sitecheck.SWITCH_NAMES)):
        state = dict(zip(sitecheck.SWITCH_NAMES, bits))
        for site in native:
            assert sitecheck.written_under(site, state) == _effective(state)


def test_the_switch_changes_only_the_tuner_sites():
    sites = _sites()
    old_names = tuple(n for n in sitecheck.SWITCH_NAMES if n != "tuner")
    for bits in itertools.product((False, True), repeat=len(old_names)):
        state = dict(zip(old_names, bits))
        on = {s.id for s in sites if s.tuner != "native" and sitecheck.written_under(s, {**state, "tuner": True})}
        off = {s.id for s in sites if sitecheck.written_under(s, {**state, "tuner": False})}
        assert off == on
