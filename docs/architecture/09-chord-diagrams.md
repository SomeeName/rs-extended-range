# 9. Chord diagrams (`[chords] diagrams7`)

Part of the [RS Extended Range architecture](../ARCHITECTURE.md).

This chapter explains how the mod draws seven- and eight-row chord diagrams. The game draws diagrams with
Scaleform movies that only know six strings. The mod adds the extra-string data and swaps in a rebuilt movie
tag at load time, without shipping any Ubisoft bytes.

Source: `src/features/diagrams/` (public interface `diagrams.h`).

## Where diagrams come from

The chord book, the song panel and the lesson scene draw chord diagrams from three Scaleform movies:

- `gfxassets/libs/commonlib.gfx`
- `gfxassets/views/contentpanel.gfx`
- `gfxassets/views/ge_game.gfx`

Seven- and eight-row diagrams need a changed ActionScript class and extra data keys. The class is in the
DoInitAction tag (type 59, class sprites 1103 / 28 / 26). Only guitar chords get extra rows.

## How the diagram is built

The mod adds the extra-string data and rebuilds the movie tag in memory. If the original tag or the
rebuilt tag fails its hash check, the game keeps the original movie.

```mermaid
flowchart TD
    chord["T8 chord record"] --> data["Add extra-string data"]
    movie["Player's movie tag"] --> check["Verify original hash"]
    recipe["Patch recipe"] --> build["Reconstruct tag"]
    check --> build
    build --> verify["Verify new hash"]
    verify --> display["Display diagram"]
    data --> display
```

## Data delivery

| Site | Address | What it does |
|---|---|---|
| DGM | `0x757698` (tail of `0x757030`) | Runs after the stock serializer. Adds the string 7 and 8 keys (below) from the native T8 record. |
| DGS | `0x7580DF` (tail of `0x757960`) | Same as DGM for the second serializer. |
| TP13 | `0x7578BC` | Routes the loaded-song template lookup through `RsxrNs_FindTplRecord`. If the lookup finds nothing, the stock pointer stays. |
| DGB | `0x55A02C` | Binds the UUID-selected attributes of PostProcess to the exact SNG song. |

DGM and DGS add these keys:

- String 7: `LowBFret/LowB_Finger/LowB_Color`.
- String 8: `LowFsFret/LowFs_Finger/LowFs_Color`.

The two colors are the colour manager's slots 6 and 7 in state 1 of player 0's mode (`rsxrcolour::ExtraDiagramColours`),
packed like the stock push packs slots 0 to 5, so they match the highway (settings, RSMods' Extended Range color,
colorblind mode). Without a native colour manager they fall back to the settings' defaults `A0A0A0` and `FF66CC`.

They also recompute the fret window over all N strings (`src/features/diagrams/diagrams.cpp`).

Six-string and bass shapes get no extra keys.

DGM also corrects the string colours after an extended-bass song (#626). The song-wide bass swap
(`rsxrcolour::SetBassLowB`: colour slot 4 shows the low B's grey, slot 5 the B string's colour) is set at song setup
and by the tuner, and only the next song or tuner clears it. CONFIRMED that the diagram colours come from it:
`UI_PushChordDiagramStringColors` `0x758100` runs at `0x757693`, just before DGM, and its getter `0x758320` reads state
1 of the native table (site `CM758384`). So a guitar diagram drawn in between, such as the Chord Book's Common Chords,
showed a grey B row and a green high e row. DGM now puts the stock slot 4 and 5 colours back into `B_Color` and
`HighE_Color` (`GuitarDiagramColours`) for a diagram with no attributes, or whose bound song (DGB) has no
extended-bass block. A song chord with no bound song keeps the stock push, since it may be the bass's own diagram.
DGS (in-song templates) is unchanged.

The Chord Book's "Common Chords" list shows the game's chord database, which has six-string shapes only. Its
content panel route (`0x757710`) passes no attributes to the manifest serializer (CONFIRMED: it pushes 0 at
`0x757799`; the song route `0x7583E0` passes the song's attributes). With no attributes and a guitar built with 7 or 8
strings (C-lite's build count for player 1, the GKL answer), DGM pads the shape with muted rows (fret -1, no finger) and
emits it (`PadMuted`, issue #622). A bass or a six-string guitar keeps the stock six rows. HYPOTHESIS: the main-menu
Chord Book follows the guitar built last, so after a seven-string song it shows seven rows until a six-string song or a
mode entry rebuilds the guitar.

These cases are not covered and get the stock output:

- catalog songs whose SNG is not loaded
- a missing extension block or missing CHDT blocks
- mismatched six-column projections

## Movie swap

The mod wraps the Scaleform `FileOpener::OpenFile` slot at run time (data word `0x121F2D0`, vtable
`0x121F2C4` slot 3 = `0xC30330`). For a target URL the hook does these steps:

1. Take the returned wrapper (`W+8` = NiFile adapter, adapter `+0x18` = IFile).
2. Check the SHA-256 of the user's original tag.
3. Rebuild the tag from the recipe.
4. Check the SHA-256 of the result.
5. Install an in-memory IFile.

On any failure the hook returns the wrapper untouched and logs `diagrams: refused ...`. Compressed
(CFX/CWS) movies are refused.

## Recipes

There is one recipe per movie (`data/chord-diagrams/*.rsxrda`, generated by `tools/diagram_patch.py`).
A recipe holds only these things:

- COPY operations (offset, length)
- literals that do not occur in the original tag
- lengths and hashes

It contains no Ubisoft bytecode. Each recipe fits one movie build. `tools/gfxpatch` produces the edited
ActionScript class offline. It needs the user's movies and FFDec.

## Known limits

- The hand-illustration fields still use the stock five-finger summaries.
- The eighth row is emitted (the `LowFs` key, `src/features/diagrams/diagrams.cpp`) and drawn by the recipe
  movies. HYPOTHESIS: its in-game look has not been checked on its own.
