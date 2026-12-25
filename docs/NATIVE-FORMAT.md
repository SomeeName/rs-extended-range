# Native chart format implementation

**Loader translation and development evidence for the native N-string chart format.**

This page records how the mod implements the native format and the evidence that it works. The writer
specification is [release/NATIVE-FORMAT.md](release/NATIVE-FORMAT.md). Chart authors should use the
[charting guide](release/CHARTING.md). Tool authors should start with [CHART-TOOLS.md](release/CHART-TOOLS.md).

## Why

In the native format, the string order is positional throughout the package. The game cannot read this format
directly, so RS Extended Range translates it while loading. The result is stock records plus an internal
[extension block](architecture/extension-block.md) and internal manifest keys. Tools never write that internal
form.

## The three parts

The mod checks the package, manifest and chart markers independently. The public
[three-part overview](release/NATIVE-FORMAT.md#the-three-parts) has the writer rules.

| Part | Translation site |
|---|---|
| Package magic | `PN1` |
| Manifest JSON and HSAN | `JM1` |
| Inflated chart body | `XI1` |

## String numbering

The public [string numbering table](release/NATIVE-FORMAT.md#string-numbering) defines positional indices,
standard open notes and tuning offsets. The mod maps each native string to the game's internal slot:

| Instrument | native index -> slot |
|---|---|
| guitar 6 | 0-5 -> 0-5 |
| guitar 7 | 0 -> 6, 1-6 -> 0-5 |
| guitar 8 | 0 -> 7, 1 -> 6, 2-7 -> 0-5 |
| bass 4 | 0-3 -> 0-3 |
| bass 5 | 0 -> 4, 1-4 -> 0-3 |
| bass 6 | 0 -> 4, 1-4 -> 0-3, 5 -> 5 |

## Package

The [package specification](release/NATIVE-FORMAT.md#package) defines magic and naming.

The game compares the magic in exactly one place: `0x8A34D0` in the PSARC open function `0x8A3440` (CONFIRMED
as the only `PSAR` compare in the image). If the magic does not match, the game releases the file before it
allocates anything and never mounts the package. `PN1` turns `PSXR` into `PSAR` at that compare.

CONFIRMED in the game (2026-11-16). With native packages in `dlc/` and a build without `PN1`, the game starts
normally. The songs are not in the list, and nothing else is affected.

## Manifests

The [manifest specification](release/NATIVE-FORMAT.md#manifests) defines the marker and positional tuning.

### The rewrite

`JM1` sits at the entry of the game's JSON parser (`0x889010`). When a text contains `"ExtendedRange"`, the hook
rewrites it before the parser reads it. It removes the marker and turns `Tuning` into the internal form:

- `string0`-`string5` in slot order
- plus `RsxrString6`/`RsxrString7` for guitar, or `RsxrString4`/`RsxrString5` for bass

The [internal extension block](architecture/extension-block.md) describes these keys. The parser reads the
rewritten copy. The game's own buffer stays untouched.

The hook also remembers the `SongKey` of every extended arrangement for the
[arrangement labels](architecture/08-tuner-and-tuning-names.md#string-count-in-arrangement-labels).

CONFIRMED (source). The internal keys are 11 characters plus a terminator. `nativemanifest.cpp` appends them to a
`std::string`, and `model/manifest.h` passes null-terminated keys to the game lookup. Neither path uses a fixed
key length or rewrites a key in place.

### Shared packages

The writer rules are in the [public specification](release/NATIVE-FORMAT.md#shared-packages). A shared package is a
regular `PSAR` package whose header file has the extended arrangements in `RsxrEntries` instead of `Entries`.

CONFIRMED (static analysis, both game builds). The reader of the header file (`0x42AF10`) asks only for `InsertRoot`
and `Entries`, so the game never sees the other member. `JM1` moves its entries to the end of `Entries` and then
rewrites the text as usual. This doesn't depend on the magic of the package, so the section works the same in a `PSXR`
package.

CONFIRMED in the game (2026-12-21, September 2022 and Learn & Play). Without the mod, two test packages showed only
their stock arrangements. With the mod they showed all of them, and an eight-string lead and a five-string bass played
normally. Header files with more than one song are only covered by unit tests.

The mod checks the whole section before it moves anything. It ignores the section in these cases:

- `RsxrEntries` or `Entries` is not a single object, or `RsxrEntries` is empty.
- An ID is not 32 hexadecimal digits, or it is used twice. Upper and lower case count as the same ID.
- An entry has no `ExtendedRange` marker, an unknown `Version` or an invalid `Tuning`.

The log then says why, and the song shows only its stock arrangements. An invalid entry in the normal list is made
six-string instead, because the game has it either way. The mod can't see that an ID is also used in another package.
That case is the same as two normal packages with the same ID.

A mod version without this feature ignores the section, because it passes the member on and the game doesn't ask for it.

The mod doesn't depend on the names of the hidden files. CONFIRMED (static analysis, September 2022 addresses): the game
adds every file of a mounted package to an index (`0x49DA60`) that uses the file name with its extension and ignores the
folder. To resolve `ManifestUrn` or `SongAsset`, `0x49C220` translates the type of the URN to an extension with a fixed
table, and `0x49C930` looks up the name in that index. Three rows of the table matter here, `json-db` for `.json`
(`0x12EE678`), `musicgame-song` for `.sng` (`0x12EE660`) and `physx-terrain` for `.tpx` (`0x12EE648`). The JSON loader
is registered only for `json`, `hson` and `hsan`, so a manifest has to stay a `.json` file. Charts have no loader of
their own and can use `.tpx`. The extension needs three letters, because `0x568000` cuts four characters from the
chart's file name. Learn & Play has the same three rows and the same functions. Small parts of some of these functions
differ there and were not compared.

A hidden chart can be encrypted or plain in an encrypted package. CONFIRMED from the source: the hooks at `0x558C1A` and
`0x558CD4` look at the flags in the header of each SNG and not at the package, and XI1 looks for `SNXR` in the inflated
body. This needs `[psarc] plain`, which is on by default, or an enabler with plain support. It was not tested in
the game yet.

HYPOTHESIS: the aggregate graph is only a fallback for names that aren't in the index. The packages list the files
there anyway. The new names were not tested in the game yet, because the tests above used the first layout.

The xblock plays no part in the song list or in loading (HYPOTHESIS from static analysis), and the tested packages have
no entity for the extended arrangements.

### Text length

The text handed to the parser is not always zero-terminated right after its closing bracket. CONFIRMED in the
game (2026-11-16). With a rewriter that trusted the terminator, three of four header files were left native and
the song list crashed. So the hook takes the text's length from its own closing bracket and reads nothing after
it.

### Invalid marked arrangements

An arrangement can be marked but not valid. That covers any of these:

- an unknown version
- a string count the instrument does not have
- keys that are not exactly `string0`-`stringN-1`
- a value that is not a whole number from -24 to 24
- more than one `Tuning`

Such an arrangement gets a six-entry `Tuning` built from what is there, so the stock readers never see a seventh
`stringI` key. The song-list reader `0x56D0B0` overruns on `string6`. The log line for
the manifest text then ends with `INVALID native arrangement(s) made six-string`.

### Escaped names

`ExtendedRange` and `Tuning` must be written literally. If a text spells them with JSON escapes (`\u0054uning`),
the hook does not recognize them and passes the text to the game unchanged. That is a limit of this safety net.
It doesn't open a new hole, because a stock package with a `string6` key reaches the same reader without any
marker.

## Tone slots

The writer fields are in [Tone slots A through Z](release/NATIVE-FORMAT.md#tone-slots-a-through-z). The
tone-slot loader implementation and static site evidence are in the [tone research notes](agents/tones-notes.md).

To build a six-tone, 20-change demo from your own unencrypted package (`PSAR` or `PSXR`) and six existing tone
definitions, run:

```powershell
python tools/tone_demo.py SOURCE.psarc DEMO_rsxr_p.psarc --arrangement PERSISTENT_ID --keys KEY_A KEY_B KEY_C KEY_D KEY_E KEY_F
```

The first change is at 5 seconds, then one every 3 seconds. `--start` and `--interval` change those times.
Choose times within your song, and run the generator outside the game folder.

## Charts

The [chart specification](release/NATIVE-FORMAT.md#charts) owns the wrapper, native header and record layouts.

### Conversion in the mod

`XI1` sits in `SNG_Song_Load` `0x558BD0` at `0x558DD6`. It runs after the inflate checks (result 0, inflated
length == declared size) and before the first section parser. If the body starts with `SNXR`, the hook converts
it into the internal form:

- Chord templates and ChordNotes become stock six-column records. Column `slot` gets native column `i`. A slot
  without a native string gets the stock "unused" values (fret -1, finger -1, note -1, empty technique with
  slides -1).
- Guitar slots 6 and 7 go into an extension block (`STRS`, `CHDT`, `CHNT`), as the
  [internal specification](architecture/extension-block.md) defines them.
- Bass keeps all strings in the stock columns. N = 5 or 6 gets an extension block with `STRS` only
  (instrument 1).
- N = 6 guitar and N = 4 bass get a plain stock body with no block.
- Notes get `stringIndex` = slot, and the section mask bits move to their slots.
- MetaData tuning gets N guitar entries in slot order (0-5, then 6, 7). Bass always gets six entries, with
  unused = 0.

The game's buffer has a fixed size, the declared uncompressed size. So the hook copies the result back
**in place**, and the result must not be larger than the native body. With a block, the bytes after MetaData
must tile exactly. The rest of the buffer therefore becomes one more extension block section (`PAD0`) with an
unknown id and no critical bit, which readers skip.

### Padding

The writer's [padding formula](release/NATIVE-FORMAT.md#padding) reserves space for in-place conversion.
The converter checks the actual sizes. If space is missing, it logs how many bytes are missing.

### A chart that cannot be converted

The load fails. The hook continues at the loader's own failure exit `0x559249`. That exit is CONFIRMED as the
target of the stock `jne` branches at `0x558DBF` / `0x558DCD`, in the same stack frame. It destroys both streams
and returns false. The stock parser never runs over an unconverted body.

CONFIRMED in the game (2026-11-16). After such a failed load, the game does not crash and stays responsive. But
it sits in the empty venue without a note highway, and the pause menu does not open, so the player has to close
the game. The hook is only a last line of defense, and the player gets no error message. Tools must write valid
charts.

This is the game's own handling of a chart that does not load. The load job `0x568AE0` drops the song object and
sets the request's failure byte (+1E0h), and nothing in the song screen reacts to it (CONFIRMED in the decompiler
for the job). HYPOTHESIS, not tried: a damaged stock chart ends in the same empty venue.

## Arrangement XML

The mod never reads arrangement XML. Editors and package builders follow the
[version 1 XML rules](release/NATIVE-FORMAT.md#arrangement-xml). The explicit marker tells those rules apart
from other ways editors use the strings attribute.

## Converting existing charts

`tools/native_chart.py to-native IN.psarc OUT.psarc` converts former extended packages to native packages. It
converts the charts, manifests, header files and the package magic. The mod itself does not recognize the
former extended format.

- Conversion checks that every instrument chart, manifest and header-file entry agrees on the instrument and
  string count. It rejects unsupported extension sections, name-byte chord extensions, non-integral offsets,
  offsets outside -24..24 and conflicting bass tuning values.
- Six-string guitar and four-string bass arrangements keep their exact bytes. A package with only stock
  arrangements stays a `PSAR` package.
- Manifest JSON is written with two-space indentation. Line endings, byte-order mark and final newline are kept.
- `to-stock` remains an offline round-trip utility that produces the former format. Its output is not a
  supported extended package for the mod and does not use the renamed internal representation. No mod test
  needs it. The converter and its existing tests keep their former-format identifiers and behavior.

## Verified in the game

### First layout, full suite

CONFIRMED (2026-11-16, one build, automated playthrough). The 49 charts of the test suite, converted to native
packages with `tools/native_chart.py`, were compared with the same 49 in the former format. That run used the
first layout of the format. It had a chart header of 12 + N bytes with an open-note list and earlier
identifiers, and every arrangement was native.

| Instrument | Strings | Charts | Chart data seen by the game |
|---|---|---|---|
| bass | 4 | 2 | identical |
| bass | 5 | 11 | identical |
| bass | 6 | 11 | identical |
| guitar | 6 | 4 | identical |
| guitar | 7 | 12 | identical |
| guitar | 8 | 12 | identical |

- The count includes both parts of the three guitar + bass packages. That gives 52 arrangements from 49
  packages.
- From the packages with 5, 8 and 10 arrangements, one arrangement each was played. The others were only
  checked offline.
- For each chart, the run compared every note the game hands to the note detection (time, string, fret, chord,
  pitch, technique mask). It also compared the extension block read by that historical build, the tuning names
  and the string count.
- All 49 header files were rewritten. No arrangement was reported invalid, no load was refused and no hook fault
  was logged.

Hits differ on single notes in 11 of the 49 charts, in both directions. A second run of eight of those charts in
the former format differs from the first in the same way. So the difference is the normal spread between two
automated runs. It doesn't come from the format.

### Current layout, sample

CONFIRMED (2026-11-16 evening, build of commit 31af1f85) for the layout on this page: the eight-byte header,
`PSXR` / `SNXR` / `ExtendedRange`, and native per arrangement. A sample of ten plays was compared with the former
format. The sample covered:

- bass 5 and 6, guitar 7 and 8
- a six-string control (a `PSAR` package, untouched)
- the bass parts of two guitar + bass packages
- the three packages that mix stock and native arrangements, one arrangement each, among them a stock
  four-string bass arrangement inside a `PSXR` package

The notes handed to the note detection are identical in all ten. No load was refused and no hook fault was
logged. The other 37 packages of the suite were not played in this layout, and neither were the stock six-string
guitar arrangements inside the mixed packages. The 37 packages were converted and converted back offline, and
the results were equal.

### Lost song load after about 45 songs

Both runs lost one song load after about 45 songs in one game session. It was the 45th in the native run and
the 46th in the former-format run. The game enters the venue and never asks for the chart. This is not tied to
the format, because the charts in question play in a fresh session. It was not investigated here.

## Not done

- More than eight guitar strings or six bass strings. This needs work on the game side first. The format
  doesn't need to change.
- Growing the game's body buffer instead of relying on writer padding.
- Native-format export in other chart tools. The public guide uses DotCharter's RS Extended Range export.

## Pieces

| Piece | Where |
|---|---|
| Chart converter (pure, unit-tested) | `src/model/nativesng.h`, `src/model/nativesng.cpp`, `tests/model/test_nativesng.cpp` |
| Manifest rewriter (pure, unit-tested) | `src/model/nativemanifest.h`, `src/model/nativemanifest.cpp`, `tests/model/test_nativemanifest.cpp` |
| Hooks `PN1`, `JM1`, `XI1` | `src/features/native/`, `sites.json`, `tests/native/test_hooks.cpp` |
| Reference converter (package in, package out, both ways) | `tools/native_chart.py`, `tools/psarc_plain.py`, `tools/tests/test_native_chart.py` |
| Tone demo generator | `tools/tone_demo.py` |
| The converter players get (`tools/rsxr-convert.exe` in the release zip, built by `scripts/package.ps1`) | `tools/rsxr_convert.py`, `tools/tests/test_rsxr_convert.py` |
