"""Values that the hand-written byte patches in sites.json hold and that follow the string capacity.

A "bytes" site lists them in "layout": {"<offset in write>": "<name>"}. tools/gen_capacity_bounds.py writes each
value for the current capacity (rsxrlib.capacity, from src/model/slots.h). The T8 and C8 offsets use the formulas of
src/features/nslot/nslot.h; tools/tests/test_capacity_sites.py checks them against that header.
"""

from __future__ import annotations

from rsxrlib.capacity import CAPACITY, tuner_tail

TEMPLATE_SIZE = 0x48  # the stock chord template (model/extblock.h kTemplateSize)
CHORD_NOTES_SIZE = 0x948  # the stock ChordNotes record (nslot.h kCnSize)
BEND_SIZE = 0x184  # BendData32 (nslot.h kBendSize)


def values(capacity: int = CAPACITY) -> dict[str, int]:
    """Every name a site's "layout" may use, with its value for `capacity` string slots."""
    c = capacity
    t8_frets = TEMPLATE_SIZE
    t8_fingers = t8_frets + c
    t8_midi = t8_fingers + c
    t8_slots = t8_midi + 4 * c
    c8_mask = CHORD_NOTES_SIZE
    c8_slide_to = c8_mask + 4 * c
    c8_slide_unp = c8_slide_to + c
    c8_vib = c8_slide_unp + c
    c8_bends = c8_vib + 2 * c
    return {
        "capacity": c,
        "T8.frets": t8_frets,
        "T8.fingers": t8_fingers,
        "T8.midi": t8_midi,
        "T8.slots": t8_slots,
        "T8.used": t8_slots + 1,
        "T8.size": (t8_slots + 2 + 15) & ~15,
        "C8.mask": c8_mask,
        "C8.slideTo": c8_slide_to,
        "C8.slideUnp": c8_slide_unp,
        "C8.vib": c8_vib,
        "C8.bends": c8_bends,
        "C8.size": c8_bends + c * BEND_SIZE,
        "TU.size": tuner_tail(c)["size"],  # the native tuner session (features/tuner/hooks.h rsxrtu kSessionSize)
    }
