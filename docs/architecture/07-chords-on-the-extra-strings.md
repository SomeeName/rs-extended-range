# 7. Chords on the extra strings (native N-slot)

Part of the [RS Extended Range architecture](../ARCHITECTURE.md).

Stock chord records hold six strings. The mod expands every chord record to eight slots at song load, so the
game's own chord code can match and draw chords on the extra strings. This happens for every song. Six-string and
bass songs get the same records, with slots 6/7 empty.

The code lives in two places:

| Folder | Contents |
|---|---|
| `src/features/nslot/` | the records, the matcher port, the tracker aggregation, the extension block store and their stubs |
| `src/features/chords/` | the chord frame span (B1/B2) and the chord loops (the CL* hook sites, where the game's per-string chord loops are widened to 8 strings) |

## Data flow

The extension block supplies the data for the extra strings. At load time the mod combines it with the stock
records. The matcher and the rendering paths then read the expanded records.

```mermaid
flowchart LR
    sng["SNG stock records<br/>and extension block"] --> records["T8 templates<br/>and C8 techniques"]
    records --> match["Matching<br/>and rendering"]
```

## Expanded records

At song load, the mod expands two kinds of records into relocated per-song arrays:

| Record | Stock part | Added |
|---|---|---|
| T8 (from each chord template) | `0x48` bytes | `frets[8]`, `fingers[8]`, `midi[8]` |
| C8 (from each ChordNotes record) | `0x948` bytes | `mask[8]`, `slideTo[8]`, `slideUnpitchTo[8]`, `vibrato[8]`, `bends[8]` |

- XB1 `0x55922C` builds the arrays at load. PP1 `0x569137` runs after `SNG_Song_PostProcess`. SF1 `0x558686`
  unpublishes them, and they are freed later (see [Lifetime of the arrays](#lifetime-of-the-arrays)).
- The stock stride sites (`begin + id*48h` / `948h`: TP1-TP12, CP1/CP2) hand out the superset records.
- CONFIRMED (source: `src/features/nslot/hooks.cpp`, `ExtCols`): slots 6/7 come from the extension block. Without
  a valid block, the extra chord columns are empty.

### Lifetime of the arrays

The lookups (`RsxrNs_TplRecord`, `RsxrNs_CnRecord`, `RsxrNs_T8ForStockTpl` and the others in
`src/features/nslot/hooks_lookup.cpp`) walk the registry without the lock and return pointers into the arrays. Only
the writers (load, post-process and song free) take the lock. So a writer never frees an array at once (issue #642).

- A writer first unpublishes the array by setting its begin pointer in the registry entry to 0. New lookups then miss.
- It then moves the array to a retire list instead of freeing it. This happens on a song free, on a reload of a
  recycled song object, on a failed build and on every post-process, which builds new T8 and C8 arrays. A record
  that was handed out is never rewritten.
- The next song free (SF1) frees every retired array that is at least one second old. An array retired by a song
  free therefore lives until the following song free.
- The game keeps the records it gets from GetChord / GetChordNotes (TP1, CP1) in its own objects (trackers, chord
  spawn, the diagram holder), and our helpers read them back later. Each one stands in for a pointer into the stock
  template or ChordNotes vector, and the stock game frees or reallocates those vectors at the same points (song
  destructor, reload, Fixup appending to ChordNotes). A game object that used one after that would already read freed
  memory in the stock game, so the retired array outlives every such use the stock game allows. HYPOTHESIS: this
  covers every place the game keeps a record. It is argued from the code, not measured in the game.
- Each registry entry has a write sequence (a seqlock in `hooks_lookup.cpp`). A writer makes it odd while it changes
  the entry, and a lookup reads the begin, array and count once each between two reads of it. A changed sequence is a
  miss, so a lookup never combines an array with the count of another build, even when a reload publishes the same
  begin again. The registry keeps its 32-byte entries for the asm lookups.
- The retire list holds 256 arrays. When it is full, the oldest one is leaked (and logged once) rather than freed,
  since it may have been retired moments ago. This needs about 128 rebuilds without a song free, which the game does
  not do.
- `[debug] alloc_stats` counts retired arrays as live. The `nsT8` and `nsC8` values on a "song start" line include
  the previous song's arrays and stay flat from song to song.

CONFIRMED by `tests/nslot/test_retire.cpp`, for the mod's side only. In tests a freed array is filled with a poison
byte and kept (`RsxrNs_SetPoisonForTests`). A stress test with three reader threads during song churn (reloads with
a changing template count, post-processes, frees) then fails when the retire step is bypassed, and passes with it. A
second test changes an entry's array and count in two steps and fails when the lookups skip the write sequence. Both
failures were checked by reverting the code locally.

The render publication data (`src/features/publish/`) uses fixed storage and frees nothing, so it does not have this
problem.

### When building fails

CONFIRMED by `test_nslot_rejected_reload_unpublishes_arrays_and_allows_retry`. When allocation fails, a vector is
rejected or the registry is full, the redirects use immutable, allocation-free empty T8/C8 records.

- Their stock prefixes and widened arrays contain no chord notes or techniques, including on the unused strings
  6/7. This keeps retained render pointers valid and keeps every widened read in bounds.
- The cost: a failed song loses its chord contents, while single notes continue. The song's six-string chords are
  not preserved either.
- Rejecting the song instead would need an established game-side failure path, and these loader hooks do not
  provide one.
- A later successful rebuild restores normal chord records.

### Stock pointers in lookups

CONFIRMED by `test_tp13_resolves_registered_t8_and_preserves_stride_registers`: the diagram lookup TP13
(`0x7578BC`) keeps the stock pointer when no registered T8 matches. DGS checks that a record is in the registry
before it reads widened fields. `test_loaded_serializer_tail_real_output` checks that a stock pointer past the
count emits no extra-string keys. The gameplay redirects keep the empty widened fallback described above.

## Detection and scoring

`Play_Matcher_DetectChord` `0x4E7B30` (MD1) takes int32 targets[8]. Which code runs depends on the chord:

| Chord | Code |
|---|---|
| Up to six targets, except the low chords in the next row | the stock body, bit for bit |
| 2-3 distinct targets, lowest below MIDI 28 | the port, with [octave acceptance](06-detection-and-scoring.md#low-tunings) |
| Seven or eight targets | the port (`rsxrmatch`, with the game's sort and subharmonic table) |

CONFIRMED by `test_md1_low_chord_matches_the_lowest_note_on_its_octave`.

Chord requests (`0x7B8820`), the Lua binding, mistake analysis, the whole-chord tracker and the eval wrappers
all pass int32[8]. Strings 6/7 live in the unread name area of the template copy (BT1/CS1). Sustained and
technique chords get child evals for string 6 (AG1-AG3).

### Allowed misses

`[chords] wide_misses` (default 2) sets how many notes a wide chord may miss, on any string.

| Chord size | Notes it may miss |
|---|---|
| 7/8 notes | up to `wide_misses` |
| 5/6 notes | one |
| 2-4 notes | none (stock behavior) |

With the default of 2, a 7-note chord passes without its low B. This is by design.

## Rendering

Rendering uses the game's own chord code over the N-slot arrays, through byte patches NR*, NS*, CT*, SH*,
HS*, NN*, NK*, NM* and FG*. It covers these parts:

- gems on the 7th lane, and the open-string bar for an open string 6
- tails, slides, bends and vibrato
- fret labels and finger numbers
- next-note neck targets (NG9, native grid)
- the section string mask
- the double-stop variant (one stock string plus string 6)
- chord pluck PL1 `0x7E2EFE`

## Regression record

These are the results of the automated test runs (lead 40 ms).

| Run | Result |
|---|---|
| RS7 Test | 36/36 |
| Runs across 7 strings | 55/55 |
| Techniques A | 24/24 |
| Two-note chords | 25/25 |
| Three-note chords | 15/21 |
| Full 7-note chords, with `wide_misses=2` | 16/16 |

The 6-string controls are unchanged. Techniques on string 6 render in the 7th lane. Their detection (bend
target, slide end) has had only light testing.

## Extension block

The extension block carries the data of the strings beyond the six stock slots. The parser is in
`src/model/extblock.*`. The per-song store and site XB1 are in `src/features/nslot/`. The byte format is in the
[extension block specification](extension-block.md).

- The native chart on disk stores every string directly in its N-wide records.
- After native conversion, the strings beyond the six stock slots live in the internal loader buffer after
  MetaData.
- The stock loader never reads this buffer. CONFIRMED: `SNG_Song_Load` `0x558BD0` only checks the inflated size
  against the container's size field, and returns after MetaData without comparing the stream position.

XB1 hands the stream to `RsxrExt_OnSngLoaded`. That function validates the stream against the loaded song and
keeps it per song, and the N-slot records are built from it.

- An open extended string gets a ChordNotes record with its OPEN bit set, like an open stock string.
- A chord of one stock string plus one extended string is a double stop.
