# 13. Known limitations and open risks (1.0)

Part of the [RS Extended Range architecture](../ARCHITECTURE.md).

This chapter lists what is still limited or unproven. Read it before you rely on a feature in a new
situation, or when you look for something to fix.

> [!NOTE]
> These items were collected in the 1.0 reviews (October and November 2026). They were checked again for
> 1.0.0-beta.9 on 2026-12-19. Items marked "open" had no fix then.

## At a glance

| Area | What remains open or limited |
|---|---|
| Patching and lifetime | Each write round runs with the game's other threads frozen. A timed-out freeze writes nothing (`src/platform/isolate.cpp`). A rollback that cannot restore every site is logged as `UNRECOVERABLE` and stops patching. Both are by design, because they keep the game from running with half-written sites. The mod frees the T8/C8 song data only at a later song free, so threads that read it without a lock do not read freed memory ([lifetime of the arrays](07-chords-on-the-extra-strings.md#lifetime-of-the-arrays), issue #642). The render publication data frees nothing. |
| Memory | Edited-headstock holders are released at a rebind, a new frame and slot removal. The growth of `bindalt` seen in `[debug] alloc_stats` was a counting bug (the counter was never decremented), fixed by #653, and not a leak of holders. When a guitar goes away while the edited model is shown, the game's own release at 0x58DAB0 is expected to drop the references it took from us (HYPOTHESIS). A faulting ramp path cannot release local COM ownership. This only happens after a fault that is already a bug, and fixing it would risk more than the small leak. |
| Settings and input | Overlay editing narrows text to ASCII, because the text settings are file names, a key name and tuning-name parts that ASCII covers. Table settings fail closed, which is intended. The debug switches that are read directly are strict too (see below). While the overlay uses the mouse or keyboard, that input is hidden from the game, by design ([chapter 11](11-window-input-overlay-logging.md)). |
| Tuner and UI | Names are English only, because the game has no translated strings for extended tunings. The tuning filter lists seven common extended tunings (extended by #628). Others show only under ANY TUNING, because a fixed list keeps a saved choice valid and the list shows nine rows at a time. |
| Verification | Real-guitar bends, slides and harmonics on string 6, and chord techniques, still need a check with a real seven-string guitar. |
| Very low tunings | Open strings below G0 cannot be detected, because the detector's sample buffer is too short for lower notes and a longer buffer would change the game's audio analysis. The unchecked subharmonic-table reads below MIDI 22 read the mod's own table since beta.9 (see below). |

## Fixed in beta.9

These items were open in the 1.0 reviews and are closed now.

- Plain PSARC loading: the writes are made with the other threads suspended. A write waits while any thread runs
  inside a patched site, and the instruction cache is flushed afterwards. A suspended thread resumes through the
  kernel, which serializes its core, so the old open question about code that another thread executes no longer
  applies. This follows from the code and has not been tested on hardware.
- The co-op low B colors (glow, chord dots and note-hit effects, #627 and #632) and the Riff Repeater tail color on
  six-string bass.
- A rare `GridBuild` timeout no longer keeps the neck marked as failed. The next song selection rebuilds the guitar,
  at most 3 times in a row. A neck that keeps failing stays six-string for scoring (#641, #648).
- The direct-read debug switches are strict now (#643, #647).
- The overlay device Reset was hit in game on the September 2022 build (#644). Alt+Enter with the overlay open
  caused four resets.
- The four unchecked subharmonic-table readers (#640, #646).

## Settings outside the documented range

Settings in the settings tables fail closed (`src/platform/settings.cpp`, with `RsxrConfig_ReadInt` from
`src/platform/config.cpp`).

- A `Bool` or `Int` value that is not an integer, or that lies outside its range, reads as 0 (off) and is
  logged.
- An invalid `Float`, `Text` or color value uses the row's default.

The debug and diagnostic keys that are not in the settings tables are read with `RsxrConfig_ReadInt` too (through
`RsxrConfig_ReadSwitch`), as [SETTINGS.md](../release/SETTINGS.md#how-settings-work) documents.

- `[debug] veh_log`, `spin_probe` and `publish_trace`: only 0 and 1 are valid. Any other value counts as off and is
  logged.
- `[debug] log_redact`: an invalid value keeps the log redacted, because the log may be shared.
- `[window] console_quickedit_off`: an invalid value keeps QuickEdit off (the default), because a click in the
  enabler console with QuickEdit on can freeze the game.
- `[debug] plain_delay_ms`: 0 to 30000. A larger or malformed value means no delay and is logged.
- `[debug] song_load_delay_ms`: 0 to 10000, with the same rule.

## Low-tuning subharmonic table

The subharmonic table at `0x119A398` has rows for MIDI 22–93 only (`[m, m - 19, ...]`). Most readers
check the range.

Four readers index it with an unchecked detected note: `0x4DFD72`, `0x4E05D2`, `0x4E6FF7` and `0x4E7D11`.
In the stock game a peak at MIDI 19–21 reads the stock default tunings that are stored before the table. Row 21 is
`{38, 43}`. RSMods' floor of 18 (it only rewrites the immediate at `0x4DBF79`) has the same exposure.

Fixed in beta.9 (issue #640): the mod builds its own table of 128 rows at startup (`src/features/nslot/subharm.h`).
Rows 22–93 are copied from the game's table (bound by `X_MTAB`), every other row is the note alone with no
subharmonics, like the game's rows 22 and 23. Light mid-hooks over the four `lea` pairs (`SB1`–`SB4`) point the
readers at row `m` of that table, so notes below 22 and above 93 get a row of their own. If the game's table does
not look as expected (a row that does not start with its note), the readers stay stock and the log says so. The
log line `subharmonic table: N reads of a row outside MIDI 22-93` at a song start counts the previous song's reads
outside the game's rows. RSMods' floor patch does not overlap these sites.

**HYPOTHESIS (not checked in game yet):** a low note could suppress D2 / G2 played at the same time before the fix.
This was not seen in the chord charts.

Open strings below G0 (19) remain undetectable because of the lag buffer.
