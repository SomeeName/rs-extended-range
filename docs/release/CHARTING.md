# Charting for RS Extended Range

**How to make and test seven- and eight-string guitar and five- and six-string bass charts for RS Extended Range.**

[README](../../README.md) · [Install](INSTALL.md) · [Settings](SETTINGS.md) · **Charting** · [Changelog](CHANGELOG.md)

> [!TIP]
> Writing a chart tool? See the [chart tools guide](CHART-TOOLS.md).

## The short version

Use [DotCharter](https://github.com/SomeeName/DotCharter).

1. Create or import a song with a normal **Lead**, **Rhythm** or **Bass** arrangement.
2. Set the string count and tuning. Guitar can have seven or eight strings, bass five or six.
3. Chart as usual, on all the strings.
4. Export with **RS Extended Range**. You get a file named `<name>_rsxr_p.psarc`.
5. [Test the chart](#test-a-chart) before you share it.

Players need the mod and a CDLC enabler, or the game won't list these packages. A package can mix extended and
normal arrangements.

A song with both kinds can also be a shared package, named `<name>_p.psarc`. Players without the mod then see only the
normal arrangements, and players with the mod see all of them. Your chart tool has to support this, see
[shared packages](NATIVE-FORMAT.md#shared-packages). Don't share both versions of a song, because they clash when a
player installs both.

## Format rules

Strings are numbered by position, **thickest first**, from 0. The numbers don't change with the tuning.

| Instrument | Strings in standard tuning |
|---|---|
| 7-string guitar | 0 B, 1 E, 2 A, 3 D, 4 G, 5 B, 6 high E |
| 8-string guitar | 0 F#, 1 B, 2 E, 3 A, 4 D, 5 G, 6 B, 7 high E |
| 5-string bass | 0 B, 1 E, 2 A, 3 D, 4 G |
| 6-string bass | 0 B, 1 E, 2 A, 3 D, 4 G, 5 high C |

Other tools must write the [native format](NATIVE-FORMAT.md), with the same instrument, string count and tuning
in every file.

| Item | Rule |
|---|---|
| Arrangement XML | `<tuning extendedRange="1" strings="N" ...>`. Tuning, note and chord indices use the order above. |
| Tuning | One whole semitone offset per string, -24 to 24, from that string's standard open note. |
| Manifest and HSAN | `"ExtendedRange": {"Version": 1}` and a `Tuning` object with exactly `string0` to `string{N-1}`. |
| Chart | `SNXR` header, one tuning entry and one chord column per string. |
| Package | Plain (unencrypted) PSARC with `PSXR` magic, named `<name>_rsxr_p.psarc`. Or a [shared package](NATIVE-FORMAT.md#shared-packages), named `<name>_p.psarc`, for a song with normal and extended arrangements. |

### Charter XML

[Charter](https://github.com/Lordszynencja/Charter) 0.23.6 and later saves seven- and eight-string guitar XML in
the right order and writes `strings="7"` or `strings="8"` and `extendedRange="1"` itself. You don't need to edit
the file. With Charter 0.23.3 to 0.23.5, add `extendedRange="1"` to the `<tuning>` element yourself.

Charter's nine-string guitar export doesn't play in RS Extended Range. Use seven or eight strings.

Don't use Charter's five- or six-string bass yet. Charter puts the extra strings above the G (E A D G B), but
RS Extended Range expects the low B first (B E A D G). Such a chart plays every note a fourth off. Chart a
five-string bass with a low B instead, in DotCharter or another tool that writes the order above, or wait until
the DLC Builder converter can fix the order.

### The `Tuning` object, key by key

Seven-string Drop A lowers only the low B, so string 0 is `-2`. The manifest and HSAN entry both contain this:

```json
"ExtendedRange": { "Version": 1 },
"Tuning": {
  "string0": -2, "string1": 0, "string2": 0, "string3": 0,
  "string4": 0, "string5": 0, "string6": 0
}
```

The XML keeps at least six tuning attributes for older tools (see the [XML rules](NATIVE-FORMAT.md#arrangement-xml)).
Tunings down to G0 need no low tuning fix and no A220 reference pitch.

## Chords

Chart a chord on all its strings as one chord, not as separate notes. Each string keeps its own fret, finger and
techniques.

Chord diagrams show the extra rows (`[chords] diagrams7=1`, the default), except some generic chords from the
game's chord database.

With the default `wide_misses=2`, seven- and eight-note chords count with up to two missed notes. Test with
`wide_misses=0` first, then with the default. See [settings](SETTINGS.md). On the extra strings, test open and
fretted chords, double stops, finger markers and techniques.

## Charts made for earlier versions

The mod no longer reads old-format charts. Drag old `_p.psarc` files, or a folder such as `dlc`, onto
`tools/rsxr-convert.exe` from the release zip. For each old chart it writes `<name>_rsxr_p.psarc` next to it and
moves the old file to `old-format` as `<name>_p.disabled.psarc`. It skips normal 6-string and 4-string customs,
official DLC and charts already in the new format.

To go back to an older mod version, move each old file out of `old-format`, rename it back to `<name>_p.psarc`,
and delete the `<name>_rsxr_p.psarc` beside it.

## Test a chart

1. Export the package. Outside the game folder, check its instrument, string count and tuning.
2. Close Rocksmith. Back up any package with the same name, then copy the new one into `dlc`. Use
   RS Extended Range with `[psarc] plain=1` and a CDLC enabler.
3. The song list should show the extended tuning name. Tune every string, also in precision view.
4. Start the song. F9 **Advanced > Status** and `rsxr.log` should show the right string count. Check the audio,
   lanes and headstock.
5. Play every string on a real instrument. Check hits and misses, sustains, slides, bends, vibrato, harmonics,
   and open and fretted notes.
6. Check the [chords](#chords), section highlights and generated difficulty levels.
7. Seek, restart and finish the song.
8. Then load a six-string guitar or four-string bass song and check for leftover extra-string visuals or a crash.

Bug reports need the chart and mod versions, instrument, tuning, settings, what you saw and the log lines. Remove
personal information from logs first.
