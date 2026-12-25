# 5. Rendering the extra strings

Part of the [RS Extended Range architecture](../ARCHITECTURE.md).

This chapter covers how the extra strings appear on screen. The native grid and string layouts
([chapter 4](04-native-capacity-8-layouts.md)) give the seventh and eighth string real slots. Rendering combines
that geometry with color tables, note color ramps and a headstock model built on the player's machine.

| Part | Responsibility | Section |
|---|---|---|
| FretGrid | Gives the extra lane a real cell for gems and note tails. | [Lane and gems](#lane-and-gems) |
| Color manager and ramps | Supply the string color to the game and keep RSMods compatibility. | [RSMods color compatibility](#rsmods-color-compatibility), [Note color](#note-color) |
| String and fret geometry | Draw the extra string and extend fret bars across the instrument. | [Seventh-string line](#seventh-string-line), [Fret bars](#fret-bars) |
| Headstock | Builds and selects the matching model from the player's installation. | [Headstock model](#headstock-model) |
| Cameras | Keep the outer pegs and the fret numbers on screen. | [Cameras](#cameras) |

## Lane and gems

String 6 is a real FretGrid cell. Its lane lies above the low E lane
(`z = 2*z(string 0) - z(string 1)` before the native grid).

- Gem color (`0x7A8590`), NoteFx sparks (`0x40CAD5`), hit/miss text (`0x7F2FDD`) and the Riff Repeater marker
  (`0x79BBFD`) read string 6's color from the native eight-column color manager (CM* sites).
- Note tails (sustain ribbons, slides, vibrato, bends) follow the 7th lane, because the native grid gives
  string 6 a real cell.
- TL1 (`0x5325D1` in `Rnd_NoteTail_CreateMesh`) sets the draw layer of each new tail. The game draws the highest
  layer first, and the stock layer `(string + 0x14) * 2` puts strings 6 and 7 behind every stock string. TL1 gives
  them 38 and 36, one and two steps in front of the low E's 40 (issue #614). On an extended bass the low extras get
  the same places in `kBassLowSlots` order: the low B (slot 4) 38 and the low F# (slot 6) 36. The high C (slot 5)
  keeps the stock 50, behind the G. The bass `Publish()` sets the bass layout with the same condition as the low B's
  colors, so a song with a guitar player keeps the guitar rule for every tail. HYPOTHESIS until checked in game: in
  such a song the bass low B keeps the stock layer 48.
- BD1-BD4 give string-6 bends the direction of string 0. BD5 counts bent strings 6 and 7 in a chord sustain's
  bend direction vote with string 0's direction (issue #593).

## RSMods color compatibility

RSMods writes string colors into the game's color manager. The mod widens that manager without moving the tables
RSMods writes to, so both mods keep working.

CONFIRMED by source and native regression tests: RSMods `GetStringColor` reads `*0x135F58C` and the player mode at
`+0x348`. It then uses mode stride `0xA8` and six-column state offsets starting at `+0x350`. Widening those tables
in place would send RSMods' custom-color, Extended Range and rainbow writes to other states/modes.

What the mod does instead:

- The manager keeps the stock RGB-pointer/UV ABI at `+0x350` / `+0x890`.
- It appends eight-column RGB-pointer/UV tables at `+0xDD0` / `+0x14D0` (allocation and sized free `0x1BD0`).
- CMINIT/CMBUILD and palette publication mirror the first six pointer entries of every state and mode into the
  stock tables. Both views alias the same source RGB storage.
- RSMods writes therefore reach the matching game color at once, including colorblind mode, named peg colors and
  fret-number states.
- The extra strings remain owned by RS Extended Range. Game readers/writers use the appended tables.

Still open: in-game confirmation with the reported custom/rainbow settings and 3+3 headstock.

### Selected peg refresh

CONFIRMED by game code and native tests: `0x59BD70` / `0x59BF80` copy a named color into each PegSet slot at
`+0x10`. Palette edits do not invalidate this copy. RSMods deliberately delays applying its tuner palette.

N5 refreshes these copies on the game thread for both six- and seven-string guitars. It uses the player index of
the last PSN1 session.

- Names 0/1 keep reset/success states 6/5. String names use state 4.
- The seventh peg recalculates its brightness from the current ratio of stock state 4 to state 1.
- Taken flags, named indices and animation scalars at `+0x20/+0x24` stay intact.

`0x543150` also writes this copied RGB times `ClipFade*2` into `StringColor` before the `0x543910` glow blur. Stale
RGB therefore affects both the peg and its colored bloom. The black quads at `0x544610` are a separate path.
**HYPOTHESIS:** the RGB/intensity mismatch explains the reported difference in glow width. Verify the appearance
in the same tuner stage in game.

The pass doubles that RGB, so `NamedColour` caps the brightest channel of the seventh peg at 0.5. That is the peak
of the stock named colors logged in game. With RSMods' 00C68E and a state-4/state-1 ratio near 1, the doubled
color exceeded 1 in two channels, and the glow turned cyan. HYPOTHESIS: an 8-bit target clamps the value. The ×2
is CONFIRMED in `0x543150`, but the target format is not.

### Seventh-string default

CONFIRMED by RSMods source and native tests. At startup, the mod reads the XInput proxy in the game directory as
resource data:

1. It identifies the proxy's RSMods version resource and reads the adjacent `RSMods.ini`. This works before
   RSMods loads, and it avoids the system XInput DLL of the same name.
2. With `ExtendedRange=on`, the mod uses `string0_CB` for custom-color mode 2 (RSMods' default `C12A2A` when
   the key is missing), or RSMods' default ER low B `00C68E` for modes 0/1. It applies this color to both profile color modes.
3. If the configuration is missing or invalid, the mod falls back to RS Extended Range's own colors.

`[color] rsmods_extended_range=0` explicitly selects those saved colors. Toggling the preference never overwrites
them. RSMods configuration changes need a restart.

### Pure red glow

CONFIRMED by RSMods' source (`CollectColors.cpp`, versions 1.2.7.4 to 2.0) and emulator tests, but not yet seen in
game.

**The problem.** With custom string colors, RSMods writes each string's Glow every tick as HSL(hue - 4, 1, 0.5) of
its Enabled color (int hue from its `RGB2HSL`). For a hue of 0..3 (e.g. `800000`), the result is negative.
RSMods' `HSL2RGB` then matches no sextant and returns the color it converted before. That is the string's own Disabled
color (state 2), so the glow outline is dark. RSMods versions after 2.0 wrap the hue and don't have the bug, and neither
does 2.0 with `UseExactColors=on`.

**The fix.** RS Extended Range corrects the read side, not RSMods' table, because RSMods rewrites the table every
tick.

- `Rnd_StringRenderer_UpdateGlow` `0x5441A0` loads the glow RGB pointer at `0x544384` and copies it at
  `0x54438B`.
- Two hooks replace that pointer with the answer of `Rsxr_GlowFixPtr`: GLW (mid-hook at `0x54438B`, stock
  function) and `Rsxr_CallIn_GlowColour` (the GSGL copy's call-in).
- `Rsxr_GlowFixPtr` answers with a buffer holding HSL((hue - 4 + 360) % 360, 1, 0.5) for strings 0-5 whose
  Enabled color (state 1, same mode, stock or native layout) has an RSMods hue of 0..3 and whose glow equals the
  Disabled color bit for bit. It uses RSMods' own conversions, float for float (`src/features/colours/glow.cpp`). Any
  other glow keeps the pointer, so what RSMods got right stays, in any version. Rainbow strings have one color in all
  states and are left alone too.

**When it runs.** Only with `g_rsxr_glow_fix`. That requires that the XInput proxy is RSMods and that its
`RSMods.ini` has `CustomStringColors=2` (read once at startup). Stock and Zag colors
are therefore never touched. GLW is its own failure group (Glow), so a failed site turns off only the correction.

## Note color

The game colors a note by sampling a 256x128 ramp texture at a V coordinate. The texture has 16 rows, one per
string and color mode. The mod sets the note color of the extra strings in two steps:

1. It writes the exact `[color]` RGB for sparks and text.
2. It gives the extra strings their own rows in the ramp texture (below).

### Fixed V coordinates

The extra strings' V coordinates are constant from the game's start:

| String | Normal | Colorblind |
|---|---|---|
| String 6 (V6) | 57/128 | 121/128 |
| String 7 (V7) | 62/128 | 126/128 |

- CMUV writes them into slots 6/7 of the texture-row states 15, 17 and 21 the moment the manager builds them.
- Every publication (`PublishExtraUV`) writes the same values.
- The wire and index states 11 and 14 still copy a stock slot.
- Nothing ever switches the V. So whatever reads it once can never keep a borrowed row: sustain tails at their
  creation (CONFIRMED CBUV 0x532643 in 0x5321D0), the Riff Repeater marker and the chord spawner. This fixed
  #538, where tails kept string 0's row.

Both bands lie inside row 7 / 15 (lines 56-63 / 120-127 at 128 lines), on lines no stock V reads. The stock taps
of row 7 are lines 59-60, the V6 taps lines 56-57, the V7 taps lines 61-62.

### Painting the bands into the ramp textures

The mod paints these band lines into the ramp textures themselves:

1. A worker walks the engine's texture list under the game's lock (list head `0x1360B00`, lock
   `0x1383D74`, `next` at `+0x34`, renderer data `+0x2C`, the `IDirect3DTexture9*` at renderer data
   `+0x64`).
2. It collects `note_gradient_map.dds` / `gradient_map_additive.dds` (and unnamed 256x128 NIF textures).
3. About 15 s after `d3d9.dll` appears, it patches slot 65 (`SetTexture`) of the game device's vtable. The hook
   only observes. It always binds what the caller asked for, and `GetTexture` is not hooked.
4. On the render thread (inside that hook), each note and additive ramp is painted in place at the next
   `SetTexture` call after the worker found it, so before its first bind. NIF textures are painted at their
   first bind.
   - The ramp is revalidated under the list lock and read.
   - The band lines are built (`RsxrRamp_Build`: row 7 / 15's point line recolored to the `[color]` colors) and
     checked (`RsxrRamp_Verify`: every other line unchanged).
   - Only the changed lines are written. Every written level is read back and compared. No reference is kept.
5. A color change sends every painted ramp back to pending. It is painted again the same way.

d3d9.dll gives each device its own vtable copy and rewrites it at times (e.g. at song load), so the worker checks
the slot again every second.

The band colors are exact on the levels where the bands miss the stock taps. That is levels 0 and 1 (128 and 64
lines) for the 7th string and only level 0 for the 8th. From level 2 (32 lines) the V6 tap overlaps row 6 and row 7. Those levels stay as they are, and a far, small note shows a
blend there. RSMods' generated ramps have one level only.

### When a ramp cannot be painted

A ramp is not painted when it is not MANAGED, has a usage flag, is DXT or has an unexpected size. The same happens
when a lock or the read-back fails, or on a fault. It is then logged and left as it is (a failed read-back writes the old lines
back).

The extra strings then show what that ramp holds in their band lines. That is row 7 / 15 itself if the row is
uniform over its eight lines:

- the gray preview row for the stock ramps (uniformity HYPOTHESIS, logged, see below)
- RSMods' fixed gray 909090 / 4C4C4C
- string 5's hue under RSMods' rainbow notes

### Ramp log line

Each ramp's first paint attempt writes one log line: `ramp: note d3d=... '<path>': fmt=.. pool=.. levels=..
256x128 usage=..; row 7 (lines 56-63): R lo-hi G lo-hi B lo-hi spread r/g/b; row 15 (lines 120-127): ...;
painted levels 0-N (L lines), read-back ok` (or `not painted: <why>`). A spread of 0/0/0 means the row is uniform
over its lines.

### RSMods note ramps

CONFIRMED by RSMods source `D3DHooks.cpp` / `Settings.cpp` and the in-game log. With custom string colors,
Extended Range, Separate Note Colors or rainbow notes, RSMods' draw hooks bind their own generated ramp on stage 1.
They do this after the game bound the stock one, through our `SetTexture` hook. That ramp is 256x128 A8R8G8B8
MANAGED with one level. Its rows 6/7 and 14/15 are fixed grays, or under rainbow notes a copy of string 5's hue
(RSMods `D3D.cpp` "Add two extra colors"; RSMods generates the 180 rainbow ramps once at startup).

When the installed `xinput1_3.dll` identifies as RSMods (`rsxrrsmods::Present`), the hook paints each such ramp in
place at its first bind, before the draw that follows. It paints only a ramp that matches all of these
(`RsxrRamp_Kind`):

- stage 1, 256x128 A8R8G8B8 MANAGED, no usage
- rows 7 / 15 either gray or equal to rows 5 / 13 on their point lines

Anything else is left as it is.

- The texture remembers that it is done through a private data tag (`SetPrivateData`) holding the color
  generation. A ramp RSMods rebuilds is a new texture without the tag (even at a reused address), and a color
  change makes every tag stale.
- No reference is held and there is no cache or rate limit.
- RSMods identifies its own textures by pointer and reads the game's ramp at each row's middle line, which the
  bands never touch.

**Rainbow notes.** The extra strings get their own `[color]` colors, shaded by the lightness of row 7 / 15's point
line. The band's gray value is the texel's HSL lightness, which on a gray row is the gray itself. They do not cycle
with the rainbow. Each of the 180 rainbow ramps is painted at its first bind. The first 48 RSMods ramps get a
first-sight log line each (`ramp: RSMods ramp ...: <desc>; <kind>; painted, read-back ok`), then one line says
that further ones are not logged.

**Separate Note Colors.** RSMods 2.0 adds Separate Note Colors (`[Toggle Switches] SeparateNoteColors`,
`[Mod Settings] SeparateNoteColorsMode`: 0 same as strings, 1 the game's note colors, 2 custom). In mode 2 with the
toggle on, it binds a ramp built from its note palette (`[String Colors] note0_N` .. `note5_CB`, six strings)
instead of the one built from its string colors (RSMods source `D3DHooks.cpp`, `Settings.cpp`; not yet seen in
game).

- The bands are painted with the gem palette. That is the string 6 palette, except in that mode with RSMods'
  Extended Range on. Then it is `note0_CB`, the counterpart of the `string0_CB` the string takes
  (`rsxrrsmods::ReadNote`, `CachedGem`).
- The eighth string's V7 band keeps `[color] string7_color` in every mode.

### Source files

The ramp painter lives in `src/d3d/` (public interface `swap.h`):

| File | Contents |
|---|---|
| `swap_hook.cpp` | vtable slot 65, thunk, re-check; `HookState` |
| `swap_ramp.cpp` | candidate painting, recolor, overlay status; `RampState` |
| `swap_foreign.cpp` | the RSMods ramps above |
| `swap_texio.cpp` | level reads, the in-place paint with read-back, the first-sight description |
| `hookutil.cpp` | log and module-name helpers and the one- or two-slot vtable hook shared with `present.cpp` |

Tests: `tests/test_d3d_hook.cpp`, `test_d3d_ramp.cpp`, `test_d3d_foreign.cpp`, `test_d3d_texio.cpp` on
`tests/swap_fixture.h`.

The color code lives in `src/features/colours/` (public interface `colours.h`). The D3D side above includes
only that header.

| Part | Files |
|---|---|
| Logic | `rgb.cpp` (color text, channels, ramp-line recolor), `native.cpp` (the eight-column layout and `Publish`), `ramp.cpp` (the ramp band model), `rampstate.cpp` (candidate table), `rsmods.cpp` (RSMods proxy and `RSMods.ini`), `glow.cpp` (RSMods' glow conversions) |
| Glue | `hooks.cpp` (CMUV / CMIX / CMFALL, GLW, `Rsxr_GlowFixPtr`, `RsxrColour_Start` / `RsxrColour_CheckManager`), `hooks_publish.cpp` (CMINIT / CMBUILD and which thread may write the manager) |
| State | `state.h` (one `State`) |
| Registration | `registration.cpp` (`kRsxrColourHooks` with the generated `colour_hooks.generated.h` from `tools/gen_colournative.py`, group Colours; `kRsxrGlowHooks`, group Glow) |
| Settings | `settings.cpp` holds the `[color]` settings table and its startup read (`RsxrColour_ReadIni`). |
| Tests | `tests/colours/` |

`g_rsxr_v6` (constant, kept as an export), `g_rsxr_fx_rgb` (`native.cpp`) and the data references X_CM, X_TCS,
X_THEAD (`kRsxrColourRefHooks`, group Core) also belong to the feature. The CM / GLW write conditions stay in
`Rsxr_ShouldPatch` (`src/hook_rules.cpp`) with the other write conditions.

## Seventh-string line

With `string7_line`, string 6 is a stock 0x110 string object of the native GuitarStrings. The code is in
`src/features/strings/`, and the per-guitar state is in `src/features/string7/`.

- String 6 uses slot 6 of the capacity-8 arrays, ghost included, and the stock string loops drive it.
- Its atlas row is V = 0.4, which is string 0's row (`rsxrs7::kDefaultAtlasRow`; 0.0-0.3 are the bass rows).
- The game's own section dimming lights it (SNG section string mask bits 6 and 7: N12 `0x55CC71` / N13 `0x55CE3A`).

These also reach the native string 6:

- bends N18-N20 (detected bend `bendup_NN` through `Rnd_GuitarString_SetBend` `0x598910`)
- CLGU/CLGE (the chart bend on the ghost string, `ghost_up_NN`)
- the chord pluck PL1

`Rnd_GuitarStrings_ResetState` `0x59AC20` (restart/seek) runs as the GSRS copy over the loaded count. So it calls
`Rnd_GuitarString_StopBend` `0x598CC0` on the main and ghost objects of strings 6 and 7 as well (CONFIRMED by
emulation, `tools/tests/test_fncopy.py`, issue #580).

The tuner teardown `0x5AF080` (called by `UI_PlayerTuner_Teardown` at `0x5AE9B2` without ClearHighlight) clears the
tuner highlight (+6Dh) of the stock count's strings only, at `0x5AF0C4`. TU8TD (`0x5AF0D5`, after that loop) clears
it on the extra native strings, guitar 6/7 and bass 4/5 (issue #583).

## Fret bars

The fret bars, the nut and the fret glow must reach across the extra lanes. The code is in `src/features/frets/`.

### Bars and nut

On a guitar built with 7/8 strings, F1 (`0x58FB20`) makes every bar and the nut cover the extra lanes, one for
seven strings and two for eight.

- `rsxrfrets::Compute` takes the shift and scale from the real lane positions.
- For seven strings, a bar moves half a string spacing towards string 6. It is scaled uniformly by
  `k = (L + d/2)/L`, with L = 4.61 (`rsxrfrets::kHalfLen`, the mesh's half length).
- Measured values: d 1.6079, k 1.1744. Bars are about 17 % thicker.
- Locators and span data are never written.
- Chord frames (B1 `0x7A2BCA`, B2 `0x7A91E4`) get a string-axis scale and shift from the guitar's lane positions.
  On 7/8-string guitars they always reach the last string, like the extended bass's.

### Fret glow at a hand position

The fret glow (`Rnd_FretRangeFx_Init` `0x40DA40`) has five pieces:

- Four fixed-size bar effects (+70h..+7Ch) light the wires at both ends of the range.
- Between them, it draws the cyan box (+6Ch, effect `FA400094`). The box is a skinned mesh whose `bone_root` /
  `bone_tail` sit on the two fret centers. Its width follows the frets and its height is the stock model's.

The game only centers these pieces between the wire ends. The effect's own scale field (+14h, sent at creation)
does not change their size (CONFIRMED in game: doubling it changed nothing).

How the mod stretches them:

| Site | Where | What it does |
|---|---|---|
| FRG1 | `0x40DCCD` | moves the wire ends beyond string 0 out to the floor, so the center follows all strings. Records the five pieces with the uniform entity scale `rsxrfrets::GlowStretch`. |
| FRG2 | `0x40BAE3`, in the effect update `0x40B8D0` | scales a bar being shown |
| FRG2B | `0x40BC60`, in the effect update `0x40B8D0` | scales a bar being moved, the path the fret glow takes |
| FRG3 | `0x40C5E7`, in the box update `0x40C590` | scales the box right after its entity is first placed |

`rsxrfrets::GlowStretch` = (all strings' width + 2 margins) / (the stock 8.04 + 2 stock margins). The width comes from
the real string spacing. With `[neck] spacing_*` the margin beyond string 0 and the wire ends are scaled with the
strings.

CONFIRMED in game (2026-11-13, #283). Without FRG2B / FRG3, neither the bars nor the box were ever scaled (no
FRG2 call in a whole song), and the 8-string box ended between the 7th and 8th string. With them, it spans 8.3
lanes (x1.268) and ends just below the 8th string. It has the same margins as the stock 6-string glow (a little
more above the top string than below the lowest).

### Single-note glow

A single note has the same two bars. `Rnd_NoteFx_Init` `0x40CAA0` (spawned for every single note) reads the two
frets' wire ends into +28h / +34h and +40h / +4Ch. It shows two bars (+ACh, +B0h, both effect `AF25DCE0`, the fret
range glow's first bar) on them when the note is hit. CONFIRMED in the decompile: the effect hash at `0x40CBC5`, the
four `Rnd_FretGrid_GetFretWireEnd` calls at `0x40CE45`..`0x40CE78`.

These bars are also centered between the wire ends with the stock size, so they stopped short of the extra strings
(#585). The fix:

- FRG4 (`0x40CE7D`, right after the four reads) applies FRG1's change to those ends and records the two bars.
- FRG2 / FRG2B scale them from a separate queue, because a note is set up some seconds before it is hit and a
  dense chart keeps many pending.

HYPOTHESIS until checked in game: the bars then span all strings like the chord glow's.

## Headstock model

The game loads a headstock frame's nif once and caches it. Every guitar it builds gets a clone. That is why the mod
merges its own models (brandless "Facet", authored for this project) next to the stock one in the cached nif. It
then shows whichever model fits the built guitar. The code is in `src/features/headstock/assetload*` and `hsbuild.*`.

### Merging the model

When the game's nif handler (AL1 `0x4A8560`) loads a guitar frame, the mod:

1. loads the model with the same handler under the same resource name
2. renames the model `rsxr_alt` and culls it
3. attaches it as the last child of the stock top node

The stock part comes first, so name lookups (`string_size_%d`, `Locator_Peg_%d`) still bind stock nodes.

While the guitar shows the 7th string:

- `rsxr_alt` is shown and the stock sibling is culled.
- The six segment param objects point at the model's `string_size_1..6`.
- `string_size_7` gets its own params and the 7th string's color every frame (as `0x58E4F0` does for the
  stock segments).
- The PegSet's locator pointers move to the model's `Locator_Peg_1..6`. `Locator_Peg_7` carries the 7th
  peg and the tuner's B letter.

### Seven- and eight-peg models

The guitar frame carries the 8-peg model as `rsxr_alt` and the 7-peg one as `rsxr_alt5` (`HandFiles::fileFewer`,
like the 5-string bass). The head shows the one the guitar is built with.

The stock binder seats peg slot 6 on the frame's first `Locator_Peg_7`. That locator can be the hidden model's, and
the binding can happen after our locator swap (CONFIRMED in game 2026-10-29: the B peg sat at the 8-peg model's
post, next to E). So `KeepExtraLocators` re-points the seated extra slots to the shown model every shown frame.

### Textures

The model's own textures are registered through the game's dds handler (`0x4A81D0`, NiFile adapter ctor
`0x49FF90` over an in-memory IFile) under the stock folder's names. `headstock7_wood` darkens the DXT1 end points
of the wood texture. The game shows the texture unlit, so the texture is the only brightness control.

### Self-build

The `.nif` files are not shipped. At the first guitar-frame load, the mod builds them from the user's own installed
game.

- `data/headstock/rsxr_headstock*.bin` is a versioned copy/insert program (`RSXRH1`, hex framed). The mod applies
  it to the game's own template NIFs, which it identifies by SHA-256. Unknown templates are refused, never patched
  heuristically.
- The package holds only authored geometry, node edits, copy ranges and hashes, plus six procedural
  `rsxrhs_*.dds` textures. Template bytes are copied at run time. The generator checks that no 16-byte run of
  either template occurs in the literals.
- A build takes about 0.2 s inside the loader thread.
- The build runs when a model file is missing, or when the package next to the DLL changed since the last build
  (an update). Each build writes `<package>.stamp` with the package's size and write time into the model folder.
- When the build runs, it compares existing files against the manifest hashes and rebuilds any that do not match.
- A `headstock7_file` that the player set is never replaced.
- If the build fails, guitars and basses keep the model files of an earlier build. Without any, the stock headstock
  stays.
- The left-handed frame (`epi_whilshire_cherry_lh.nif`, the right-handed model mirrored in NIF Y; CONFIRMED by
  comparing the files) has its own package and artifact `rsxr_inline7_lh.nif`.
- Offline regeneration: `tools/gen_headstock.py` (needs the maintainer's extracted templates and pipeline
  outputs).

### Layouts

`kLayouts` in `assetload_paths.cpp` has two layouts:

| Layout | Frame | Stock part | Pegs |
|---|---|---|---|
| "6 in Reihe" | `guitar_standard_inline` | `Wilshire_RH/LH` | `epi_whilshire_peg.nif` |
| "3+3" | `guitar_standard/gib_lespaul*.nif` | | `peg_bakelite.nif` |

With 3+3, the in-line model sits correctly on the Les Paul neck. The pegs follow the profile option, not the
frame, so the mod swaps in the in-line peg model (`RsxrHeadstockRead_InlinePeg`).

`UI_PlayerTuner_PlacePegLetters` `0x5B1A10` would turn the letters of pegs >= count/2 round when the
InstrumentInfo in-line byte (`+0Ah`, from profile `+13h`; `+8` = InvertGuitarStrings, `+9` = LeftHandGuitar) is
0. So LT1 `0x5B1B53` (and the same edit in the native tuner's copy) reports such a guitar as in-line (CONFIRMED in
game).

### Peg and knob tint

The 7th peg is slot 6 of the native PegSet, so the stock peg highlight pass `0x543150` tints its knob like the
others.

The pass draws the mesh list that `Rnd_StringRenderer_Setup` `0x541880` collected per peg clone with NiNode
`0x9E1360`. NiNode `0x9E1360` ignores the cull flag, and the pass never checks the flag itself (CONFIRMED by
disassembly). Every 3+3 clone carries both the bakelite knob and `rsxr_alt`, so the hidden knob got the glow too
(the wider bakelite shape). PGH1 `0x5431DC` skips a mesh whose culled ancestor is `rsxr_alt` or one of its siblings
(`RsxrAsset_PegMeshHidden`).

### Headstock draw layer and string order

The noteway draws its list highest layer first. **CONFIRMED** (`0x58E1A8..0x58E1B7`, setter call `0x58E2FC`):
`Rnd_Headstock_LoadStringMeshes` gives the stock `string_size_1..6` layer 11 in normal string order and 0 when
`InstrumentInfo +8` (reversed order) is set. In reversed order it also turns the whole headstock frame 180 degrees
about the string axis, so the wood sits between the camera and the strings and the strings must draw after it.
The loader never reaches the edited model's segments. `LayerSegments` (`assetload_segs.cpp`) gives each of them,
`string_size_7` / `_8` and a bass's added segments included, the layer the loader gave the culled stock slot-0
segment (`string_size_6` on a guitar, `string_size_10` on a bass), every frame while the edited model shows.
Without a layer on the stock segment it uses the loader's rule (`StockSegLayer`). Before issue #623 the segments
kept 11 in reversed order and the wood faded them out before the posts.

### Headstock limits

- The stock headstock shows for about 0.1 s when the pre-song tuner hands over to the song.
- Unverified input: `headstock7_file` can name any custom NIF. The mod passes it to the game's NIF handler after a
  size check only (HYPOTHESIS: a malformed file can still damage the stock parser).

<details markdown="1">
<summary><b>Reference counts</b></summary>

Edited-model holders own up to 126 references (`altHold[6][9]`, `paramsX[2][9]`,
`stockHold[6][9]`). Guitar release destroys the headstock BEFORE `Rnd_GuitarStrings_Free` `0x599D70`
(CONFIRMED `0x58D9E0`, `0x592770`). NIF/DDS handler wrappers start with a zero count. Their vtable `+4`
is AddRef (`0x88A200`) and `+8` is Release (`0x8A53D0`). Calling NiObject DeleteThis on them calls AddRef.
`Rnd_SetStringShaderParams` `0x5998F0` owns nine output slots (assignment increments the LONG at `+4`,
zero calls vtable `+4`). The stock holder destructor `0x58DAB0` releases them last slot first.

</details>

## Cameras

### Tuner camera

TF2 (`0x5B297F`): the stock overview framing fits six pegs. For a right-handed guitar built with 7/8 strings, or a
5/6-string bass, the view pans 6 units along the neck (world y, `[EBP-24h]`). The outer pegs and letters then stay
on screen (CONFIRMED in game: the high e, and the six-string bass's high C, fell off the left edge). Left-handed
views have the room.

TF1 picks the reference string at the edge opposite string 0. A five-string bass's string 4 is the low B next to
string 0, so TF1 uses string 3 (CONFIRMED in game 2026-10-31: the view sat low and co-op cut off the bass's D and G
pegs).

### Song camera

SC1 (`0x593A1A`, full mid-hook in `src/features/frets/hooks_camera.cpp`) makes all four outgoing camera markers
follow the z shift of the highway floor.

CONFIRMED by the send path `0x593980`: three z values are at `[ESP+18h/24h/30h]`. EDX holds the fourth z as float
bits from guitar `+34h`, stored to `[ESP+3Ch]` after the hook. The computed pair at `0x5938A0` alone does not cover
every marker.

How the shift is computed:

- `rsxrfretglue::FloorOffset` is shared with the floor. It calls `FloorMove` with the actual string-0/1 attach
  points and the stock local bar-B locator. With `[neck] spacing_*` it scales that locator with the strings first, and
  the shift includes this step.
- It moves by `nearLanes * (a0-a1)` beyond string 0, or by `-farLanes * (a0-a1)` beyond the stock far string.
  That is 1/2 near lanes for a 7/8-string guitar, one for a 5/6-string bass, and one far lane for the six-string
  bass's high C.
- Handedness (`InstrumentInfo +9`) and inverted string order (`+8`) are independent. The attach geometry
  determines the side and sign.
- Stock six-string guitar, four-string bass and `g_rsxr_frets_on=0` leave the markers unchanged.
- Missing attach points or an unready bar leave this send unchanged, and the mod tries again at the next send. No
  guessed spacing is used.
- Only outgoing values change, so repeated sends do not add up to a growing shift.

HYPOTHESIS pending in-game checks: following the floor restores the stock screen position of the fret numbers in
every song/co-op camera pose.
