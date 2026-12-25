# Extended-range support in chart tools

**How chart editors and package builders support extended-range arrangements in RS Extended Range.**

[Charting](CHARTING.md) · **Chart tools** · [Native format](NATIVE-FORMAT.md) · [Install](INSTALL.md)

For authors of chart editors, XML converters and package builders. The only supported extended format is the
native format, version 1. The [native format specification](NATIVE-FORMAT.md) has the byte-level details.

> [!TIP]
> To make charts, use DotCharter's **RS Extended Range** export. The [charting guide](CHARTING.md) shows the steps.

## 1. Overview

> [!TIP]
> Open the detailed [pipeline diagram with selectable text](img/chart-format.html).

```mermaid
flowchart LR
    A["Editor: marked positional XML"] --> B["Converter: N-wide SNXR chart"]
    B --> C["Builder: matching manifests and PSXR or shared package"]
    C --> D["RS Extended Range: translate at load"]
```

The editor writes XML with the extended-range marker. The converter turns it into a chart with one column per
string (N wide). The package builder writes matching manifest entries and a native or shared package, and RS Extended Range
translates the package when it loads it. The string order is always **thickest first**, from the editor all the way
to the package.

Each arrangement has its own format. Stock six-string guitar and four-string bass arrangements keep their normal
XML, manifest entries and chart bytes, even in a package that also has extended arrangements (a mixed package).

## 2. The rules in short

| Instrument | Standard notes in index order, starting at 0 | N |
|---|---|---|
| 7-string guitar | B E A D G B high E | 7 |
| 8-string guitar | F# B E A D G B high E | 8 |
| 5-string bass | B E A D G | 5 |
| 6-string bass | B E A D G high C | 6 |

Indices follow the string's position, even when an alternate tuning makes the pitches cross. A note's pitch is
`standard open MIDI note + tuning offset + fret`. The [open-note table](NATIVE-FORMAT.md#string-numbering) lists
the standard open notes.

| Part | Writer rule |
|---|---|
| Arrangement | Use the existing Lead, Rhythm or Bass arrangement type. |
| XML | `<tuning extendedRange="1" strings="N" ...>`. All tuning, note and chord indices are positional. |
| Chart | `SNXR` header, N-wide chord arrays, positional note indices and section bits, N tuning entries, then zero padding. |
| Manifest and HSAN | `"ExtendedRange": {"Version": 1}` in each extended arrangement's `Attributes`. `Tuning` has exactly N positional keys. |
| Package | A song with stock and extended arrangements can be a shared package, with stock `PSAR` magic and the name `<name>_p.psarc`. Other packages with extended arrangements are plain PSARCs with `PSXR` magic, named `<name>_rsxr_p.psarc`. See [Package](#6-package). |

The XML, chart, manifest JSON and HSAN must agree on instrument, string count and tuning. Don't write a trailing
extension block or separate extra-string tuning keys. The [native specification](NATIVE-FORMAT.md#charts) defines
the byte layouts.

## 3. Arrangement XML

These rules are fixed for version 1. The full [XML specification](NATIVE-FORMAT.md#arrangement-xml) covers import
and export.

| Element | Extended arrangement |
|---|---|
| `<tuning>` | Add `extendedRange="1"` and `strings="N"`, and write positional tuning offsets. Include at least `string0` through `string5`, with unused values set to `0`, plus the higher attributes guitar needs. |
| `<note>` | `string="i"` is the positional index, 0 through N-1. |
| `<chordTemplate>` | `fret{i}` and `finger{i}` refer to the same positional strings. |
| `<chordNote>` | `string="i"` uses the same index as the template column and tuning attribute. |
| Other elements | Keep stock anchors, hand shapes, phrases, sections, beats, events and tones. |

Offsets count from each string's standard open note ([string numbering](NATIVE-FORMAT.md#string-numbering)), so
all zeros is standard tuning. Here are the four extended instruments in standard tuning.

```xml
<!-- 7-string guitar: B E A D G B E -->
<tuning extendedRange="1" strings="7" string0="0" string1="0" string2="0" string3="0" string4="0" string5="0" string6="0" />

<!-- 8-string guitar: F# B E A D G B E -->
<tuning extendedRange="1" strings="8" string0="0" string1="0" string2="0" string3="0" string4="0" string5="0" string6="0" string7="0" />

<!-- 5-string bass: B E A D G (string5 only for other tools) -->
<tuning extendedRange="1" strings="5" string0="0" string1="0" string2="0" string3="0" string4="0" string5="0" />

<!-- 6-string bass: B E A D G C -->
<tuning extendedRange="1" strings="6" string0="0" string1="0" string2="0" string3="0" string4="0" string5="0" />
```

Another tuning changes only the offsets. Seven-string drop A (A E A D G B E) lowers string0 by two semitones.

```xml
<!-- 7-string guitar, drop A: A E A D G B E -->
<tuning extendedRange="1" strings="7" string0="-2" string1="0" string2="0" string3="0" string4="0" string5="0" string6="0" />
```

Five-string bass XML still has `string5="0"`, because stock XML readers such as Rocksmith2014.NET require all six
attributes. Its manifest and chart have only five tuning entries. The marker and `strings` set the string count,
and an extra tuning attribute doesn't change it.

When you read XML, reject an unknown marker version. Read a file without the marker as stock. In a stock file,
`strings` and tuning attributes above `string5` don't enable extended mode, and notes beyond the stock string range
are errors.

## 4. XML to SNG

Stock arrangements keep the stock conversion. For an extended arrangement:

1. Validate the marker, instrument, count and string indices.
2. Write the native header from [Charts](NATIVE-FORMAT.md#charts), with matching instrument and N.
3. Write N tuning entries in MetaData in positional order, also on five-string bass.
4. Keep note indices positional. Apply the stock techniques, sustains, slides, bends, vibrato and harmonics to
   every string.
5. Use bit i for string i in each section's string mask, including strings used in chords.
6. Write N entries in each chord-template array for frets, fingers and notes. Use the stock unused values for
   strings outside the chord. Deduplicate using all N columns.
7. Write N entries in each per-string ChordNotes array. Keep the stock open-string and technique flags, chord-note
   references and double-stop handling on every sounding string. Deduplicate across all N strings.
8. Include every string when generating difficulty levels and their shared chord tables.
9. Append the zero [padding](NATIVE-FORMAT.md#padding) after MetaData. Compress header, body and padding together,
   and count all of them in the wrapper's uncompressed size.

Record layouts, sizes and the padding formula are only in the [native format](NATIVE-FORMAT.md#charts). Don't split
chord data into separate stock and extra-string tables.

## 5. Manifest and HSAN

Write the marker and positional tuning inside `Attributes` in **both** the arrangement JSON and its HSAN entry.
For a five-string bass with the low B tuned down to A:

```json
"ArrangementName": "Bass",
"ExtendedRange": { "Version": 1 },
"Tuning": {
  "string0": -2, "string1": 0, "string2": 0, "string3": 0, "string4": 0
}
```

- There is no unused sixth key.
- Seven- and eight-string guitar use `string6` and `string7` as ordinary positional keys, **with the marker**.
- Write the `ExtendedRange` and `Tuning` names literally, with no JSON escapes.
- The marker's only member is `Version`, equal to 1.
- Offsets are whole numbers from -24 to 24.
- Identify bass by `ArrangementName`, in HSAN too. See [Manifests](NATIVE-FORMAT.md#manifests).
- Leave the other attributes stock. Don't mark stock arrangements or vocals.

## 6. Package

Choose the package type by what the song contains. The [package rules](NATIVE-FORMAT.md#package) have the details.

| Package contains | Type | Magic | Encryption | File name |
|---|---|---|---|---|
| Stock and extended arrangements | [Shared](NATIVE-FORMAT.md#shared-packages) | `PSAR` | As usual for CDLC | `<name>_p.psarc` |
| Only extended arrangements | Native | `PSXR` | None | `<name>_rsxr_p.psarc` |
| Only stock arrangements | Stock | `PSAR` | As usual for CDLC | `<name>_p.psarc` |

Use a shared package when players without the mod should be able to play the stock arrangements. It works for up to
five stock guitar and bass arrangements. Use `PSXR` for a song with more, or when the package is only for players with
the mod.

To turn a stock package into a shared one:

1. Add the manifest JSON and `SNXR` chart of each extended arrangement, and list both in the aggregate graph. Put the
   manifest into `rsxr/songs_dlc_<key>/` and give the chart the extension `.tpx`. This hides them from tools that would
   show or rebuild them as stock arrangements. The [specification](NATIVE-FORMAT.md#shared-packages) lists the
   attributes that change with the names.
2. Write the HSAN entries of the extended arrangements into `RsxrEntries`, not into `Entries`.
3. Leave the extended arrangements out of the xblock.
4. Encrypt the package as usual. A package without encryption doesn't load in a normal game. Only the `SNXR` charts can
   also be plain.

Never ship a shared and a `PSXR` version of a song with the same IDs. A player who installs both has the same
arrangements twice.

In a plain package, each chart uses the plain SNG wrapper with flags 1 (zlib) and zeroed IV and signature slots. Entry
names, audio, art and other contents keep their stock formats in every type. The magic selects the format, so renaming
a stock package doesn't convert it.

The game lists native packages, and the extended arrangements of shared ones, only with a compatible RS Extended Range
version. Players also need a CDLC enabler.

## 7. Reading packages back

1. Treat `PSXR` as a native package. A `PSAR` package is shared if its HSAN has `RsxrEntries`, otherwise it is stock.
   Don't go by the file name alone.
2. Check each arrangement on its own, because native and shared packages can contain stock arrangements. In a shared
   package, read the entries of both `Entries` and `RsxrEntries`, and look for charts with both extensions, `.sng` and
   `.tpx`.
3. Read the marker and exactly N positional tuning entries from both manifest representations, and check that
   they agree on instrument, count and tuning.
4. Inflate the SNG wrapper. For `SNXR`, validate the version, instrument, count and reserved byte against the
   [header specification](NATIVE-FORMAT.md#charts), then read N-wide records and positional indices.
5. Validate counts, indices, tuning and padding. Reject invalid native data instead of importing it as stock.
   Charts without a native header use the stock body layout.
6. For extended arrangements, restore the XML marker, string count and positional indices. Write stock XML for
   six-string guitar and four-string bass.

Convert charts in the old format first, as described in [Charts made for earlier versions](CHARTING.md#charts-made-for-earlier-versions).

## 8. Worked example

A seven-string guitar in B standard with two power-chord templates. String 0 is the low B, string 1 the low E and
string 2 the A. The fragments sit inside normal stock XML.

```xml
<tuning extendedRange="1" strings="7" string0="0" string1="0" string2="0" string3="0" string4="0" string5="0" string6="0" />
<chordTemplates count="2">
  <!-- C#5: low B fret 2 and low E fret 4 -->
  <chordTemplate chordName="C#5" displayName="C#5"
    fret0="2" fret1="4" fret2="-1" fret3="-1" fret4="-1" fret5="-1" fret6="-1"
    finger0="1" finger1="3" finger2="-1" finger3="-1" finger4="-1" finger5="-1" finger6="-1" />
  <!-- F#5: low E fret 2 and A fret 4 -->
  <chordTemplate chordName="F#5" displayName="F#5"
    fret0="-1" fret1="2" fret2="4" fret3="-1" fret4="-1" fret5="-1" fret6="-1"
    finger0="-1" finger1="1" finger2="3" finger3="-1" finger4="-1" finger5="-1" finger6="-1" />
</chordTemplates>
<!-- Inside a level's chords: -->
<chord time="2.000" chordId="0">
  <chordNote time="2.000" string="0" fret="2" sustain="1.000" />
  <chordNote time="2.000" string="1" fret="4" sustain="1.000" />
</chord>
<chord time="4.000" chordId="1" />
```

| Output | Expected result |
|---|---|
| Package | `example_rsxr_p.psarc`, magic `PSXR` |
| Manifest JSON and HSAN | `"ExtendedRange": {"Version": 1}`, and `Tuning` has `string0` through `string6`, all zero |
| Chart header | `SNXR`, version 1, guitar, N = 7, reserved zero |
| MetaData tuning | Seven zero entries |
| Template 0 | Frets `2 4 -1 -1 -1 -1 -1`, fingers `1 3 -1 -1 -1 -1 -1` |
| Template 1 | Frets `-1 2 4 -1 -1 -1 -1`, fingers `-1 1 3 -1 -1 -1 -1` |
| Pitches | C#5 is MIDI 37 and 44, and F#5 is MIDI 42 and 49 |
| Section mask | Bits 0 and 1 for the first chord, bits 1 and 2 for the second |
| ChordNotes | Sustain data for strings 0 and 1 of the first chord, with the ordinary technique flags |
| Padding | At least 256 zero bytes after MetaData, inside the compressed body and declared size |

## 9. Testing

1. Check exported XML and package data against the [specification](NATIVE-FORMAT.md): header values, array widths,
   positional indices, matching manifest and HSAN entries, and padding.
2. Round-trip every supported extended instrument and count through export and import. Include alternate tunings,
   open and fretted chords, technique data on extra strings, and chords that differ only on an extra string.
3. Check stock-only, native and shared packages. Stock chart bytes and manifest entries must not change, and only
   native packages get the native magic and name. Test a shared package with and without the mod.
4. Reject unknown versions, unsupported counts, out-of-range indices, invalid tuning and too little padding.
5. Follow [Test a chart](CHARTING.md#test-a-chart) with the current mod. Check the tuner, chord diagrams, scoring
   with a real instrument, and a stock song after the extended one.

## 10. Open points

Version 1 fixes the package, manifest, chart and XML rules above.

More than eight guitar strings, more than six bass strings and other string setups need game support first, so
tools can't export them for play yet. Each editor and package builder must implement the format itself. A
`strings` attribute alone doesn't make a file compatible.
