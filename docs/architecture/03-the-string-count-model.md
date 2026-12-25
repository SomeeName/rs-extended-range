# 3. The string-count model (C-lite)

Part of the [RS Extended Range architecture](../ARCHITECTURE.md).

The string count belongs to the **built instrument**. Features do not switch it on their own.
Selecting an arrangement can rebuild the guitar or bass. Its visuals and tuner then use the same
count: 6, 7 or 8 for a guitar, and 4, 5 or 6 for a bass. This keeps every part of the game in
agreement about how many strings there are.

```mermaid
flowchart TD
    select["Select arrangement"] --> count["Choose string count"]
    count --> build["Build instrument"]
    build --> visual["Strings, frets<br/>and headstock"]
    build --> tuner["Tuner"]
    select --> detector["Set detector count<br/>and lowest open note"]
```

## Build and song state

The code is in `src/features/clite/`. These are its sites (all CONFIRMED, addresses in `sites.json`):

| Site | Where | What it does |
|---|---|---|
| GKT | `0x5B6098` in `Play_Tuning_SetPlayerTargetTuning` | reads the wanted count from the manifest keys and triggers the rebuild at song selection |
| GKM | `0x595ECB` in `Rnd_Guitar_RebuildIfProfileChanged` | remembers the guitar manager and the player being loaded |
| GKC | `0x593CC0` in `Rnd_GuitarProfile_Load` `0x593B00`, guitar branch | writes the guitar count (6/7/8) |
| GKB | `0x593D33` in `Rnd_GuitarProfile_Load`, bass branch | writes the bass count (4/5/6) and one peg per string |
| GKE | `0x596341` in `Rnd_GuitarProfile_Equals` | profiles with different counts are not equal, so the game rebuilds |
| GKL | `0x77CE9F` in `GetGuitarStringCount` `0x77CE50` (Lua) | answers the built count |

The count comes from the manifest `Tuning` keys (`rsxrclite::Desired`, `BassDesired`):

| Instrument | Count | Keys present |
|---|---|---|
| Guitar | 7 | `RsxrString6` |
| Guitar | 8 | `RsxrString6` and `RsxrString7` |
| Guitar | 6 | otherwise |
| Bass | 5 | `RsxrString4` (low B) |
| Bass | 6 | `RsxrString4` and `RsxrString5` (high C) |
| Bass | 4 | otherwise |

### How the rebuild works

- The rebuild uses the stock "profile changed, rebuild the guitar" path. A guitar <-> bass switch uses
  the same path. It takes a few milliseconds.
- After it, `InstrumentInfo +0Bh` holds the count for the instrument's whole life. The extra string lines and
  pegs, the wider fret bars, the headstock and the tuner strings all follow that count.
- Nothing is published at song setup, switched in the tuner or restored at song end.
- Selecting a 6-string song rebuilds a 7/8-string guitar to 6. So does entering Session Mode, Guitarcade,
  Lessons or the technique hub.

Per song, S4 (`0x7DF0FC`, `RsxrSong_WidenDetector`) sets the detector's active count and lowest open
note. It does this only for a 7/8-entry tuning on a guitar built with that count.

## Design decisions

- **Native layouts instead of per-feature extrapolation.** The stock arrays are widened to capacity
  8, and the stock code runs over them (GuitarStrings, PegSet, colors, FretGrid, pitch, next-note
  grid, publication ports, tuner, chord loops). C-lite needs the native tuner and the publication
  ports, and those need the others. Together they form one unit with no ini switch and no fallback.
  - If a member fails its startup check, the game stays stock ([chapter 2](02-patch-mechanism.md)).
  - If the ports are lost at runtime (a deferred FretGrid write fails), C-lite goes with them. N5 then gives
    every guitar the stock six-string look.
- **Rebuild faults use the callback guard.** GKT is a full-mode mid-hook at `0x5B6098`
  (`src/features/clite/registration.cpp`). A handled fault restores its context and resumes the site.
  It does not undo earlier memory writes from the rebuild. The guard counts faults and logs the first 20 as
  `hook fault: callback dinput8+<offset>` (CONFIRMED by `tests/test_midhook_guard.cpp`).
  [Chapter 2](02-patch-mechanism.md#coexistence-and-safety) describes the recovery limits.
- **No off switch.** There is no switch to turn C-lite off. To turn the mod off, remove `dinput8.dll`.

## Local co-op

Each player's instrument is built for that player's arrangement. The wanted counts are per player
(`g_rsxr_clite_desired[2]`, `g_rsxr_clite_bass[2]`).

- GKT stores and rebuilds the player whose tuning is stored (song select and tuner menu). GKC/GKB
  read the count of the player that GKM is loading.
- Entering a mode stores only player 0's tuning. So it also rebuilds player 1's 7/8-string guitar
  with 6 (`NormaliseSlot1`).
- Extended bass keeps one setup per detector (`rsxrbass::Players`; S4 runs once per player).
- The chord frames follow each highway's own guitar (`OnBoxGeom`).
- The bass low-B color swap (slot 4) is skipped when a guitar plays in the same song, because slot 4
  is the guitar's B string. The bass then gets its own slots per site (#170, #621):
  - The three getters with a player index (CBUV, CBRGB, CBSTR: notes, sustains, the string line) remap the string
    for a player marked by `SetBassShift` (`BassSlot`).
  - The note-hit effects of a single note (the flash on the note, the two fret bars and their sparks) take one colour
    that `Rnd_NoteFx_Init` `0x40CAA0` reads itself: state 13 of `colorMode[player]` at the note's string, with the
    player from the highway (+8). CONFIRMED in the disassembly (`0x40CAD2`..`0x40CB12`); it never calls CBRGB, so
    #170 left it on the guitar's slot. CBNFX (`0x40CAD9`, `cmp eax,2`) remaps EDX like CBRGB. EDX is dead after the
    read (`0x40CB09` overwrites it), so the lane hooks later in the function are unaffected. With the song-wide swap
    slot 4 and slot 6 hold the same pointers in every state, so solo bass reads the same colour as before.
  - The string glow has no player index. The GSGL copy's call-in (`Rsxr_CallIn_GlowColour`) decides from the
    renderer's GuitarStrings: a native one whose InstrumentInfo is a bass built with 5 / 6 strings reads
    `CoopBassSlot`. CONFIRMED that the copy is the only path for it: the GSGL entry runs the copy for every native
    GuitarStrings, and only native ones hold an extended bass. GLW (the stock function) needs no change.
  - The chord-diagram dots: after `UI_PushChordDiagramStringColors` `0x758100`, DGM and DGS look up the diagram's
    song (DGM through the DGB dictionary binding, DGS through the template's registered vector) and, for an
    extended-bass extension block, overwrite `B_Color` (low B, slot 6) and `HighE_Color` (high C) with
    `BassDiagramColours`. These sites are written only with `[chords] diagrams7` (the default).
  - With the swap in place (solo bass, or no guitar player) these two sites change nothing, so they read what they
    read before.
  - The fret wires themselves and the Session Mode scale markers are not per-string colors (CONFIRMED in #621).

### Which key per-player state uses

Per-player state is keyed by the object the hook sees:

| Key | Used by | Why |
|---|---|---|
| Detector | pitch song tables (`pitch/hooks.cpp`), extended bass setups (`bass.h` `Players`) | Song setup (S4) and the pitch readers get the detector |
| Player index 0 / 1 | C-lite counts (`clite/clite.cpp`) | GKT / GKM know the player, not the guitar yet |
| Guitar object | string7 modes, fret states (`kMaxGuitars` tables) | Render and bar hooks get the guitar |
| Tuner object | tuner keys (`tuner/state.h`) | The tuner hooks get their own object |

New per-player state uses the key its hooks already have. The `rsxr::ObjTable` (`model/objtable.h`) holds the
address-keyed ones. Two things stay song-wide:

- The extended bass string count that the per-note pitch callbacks read (`g_rsxr_bass_strings`, the largest of
  the players). Those callbacks have no detector, and only an extended bass asks for strings 4 / 5.
- The bass low-B color (one color slot, see above).

## Songs with more than five arrangements

The Learn a Song page has four buttons for alternate arrangements. The stock builder writes a fifth and later
button anyway, which crashes the renderer. `features/arrangements` builds only the four alternates in a scroll window
and rebuilds the page when the player scrolls (hooks ALTS, ALTR, ALTL). ALTR moves the window back to the top when the game opens
the page, before the buttons are built, because the game takes the list of selectable buttons from that build. The first shown alternate's label ends
in ` (-N)` when N alternates are above the window, and the last one's in ` (+N)` when N are below.

RSMods 2.0's "More than five arrangements" option depends on those markers. Its Learn a Song movie reads them from
the labels, removes them and draws a scroll bar and a "first-last / total" range instead. It does not scroll the list
itself, so without RS Extended Range it shows nothing extra. The marker text is therefore an interface:
`kMarkerFormat` in `arrangements.h` defines it, and a unit test pins it together with a port of RSMods' parser. Don't
change it without a matching change in RSMods. Its Score Attack movie and the co-op list don't use the markers.

## Stock readers and bounds

A guitar built with 7 or 8 strings must not reach stock readers of `+0Bh` that index six-slot
arrays. A sweep found 108 byte reads of `+0Bh` in 61 functions. The verdicts (CONFIRMED statically):

| Readers | Verdict |
|---|---|
| 53 functions | safe, because a native copy or port runs |
| 4 functions | alias inside the GuitarStrings object (cosmetic) |
| `Rnd_Headstock_LoadStringMeshes` `0x58E090` | overflowed the 0x38-byte headstock object (crash on a 6 to 7 rebuild). Sites GKH1 `0x58E1BA` / GKH2 `0x58E36D` clamp both loop bounds to 6. The asset code (`src/features/headstock/`) handles the extra segments `string_size_7` / `_8`. |
| Three Session Mode harmony readers (`0x4435F0`, `0x444C30`, `Rnd_ScaleChordMarkers_Update` `0x445740`) | index `[6][26]` arrays with `+0Bh` and overflow. This is why entering Session Mode rebuilds the guitar to 6. |

## Lua and failure handling

Lua `GetGuitarStringCount` `0x77CE50` (site GKL) answers 7/8 for such a guitar. HYPOTHESIS: Lua
tuner/diagram code loops over this count. This is not verified.

`GridBuild` waits up to 5 s for the FretGrid layout. On a timeout, the load completes but the neck is
marked FAILED. The detector then stays at six strings, and this is logged.

The next selection of the same width rebuilds a FAILED guitar, although stock `Equals` sees equal profiles
(`ForceNeckRebuild`, site GKT). It tries this up to three times in a row (`kMaxNeckRetries`).

> [!NOTE]
> Two players were covered by the 2026-10-31 release matrix ([eight strings](12-eight-strings.md#what-was-checked)).
> Not yet run in the game: Session Mode after a 7-string song.
