# Changelog

**What is new in each RS Extended Range version (called rs7string up to 1.0.0-beta.4).**

[README](../../README.md) · [Install](INSTALL.md) · [Settings](SETTINGS.md) · [Charting](CHARTING.md) · **Changelog**

## 1.0.0-beta.10

One song file can now work for everyone, with or without the mod. The menus show how many strings each arrangement has, the mod tells you when something is wrong, and there are a lot of fixes, mostly for the tuner, five- and six-string bass and running next to RSMods 2.0.

To update, close the game and replace the mod files as described in [Install](INSTALL.md). Your settings stay.

### Added

#### One file for everyone

- A song can now have its normal and its extended arrangements in the same file. Without the mod you see only the normal ones. With this version or later you see all of them.
- Charts have to be exported again for this. Your old `_rsxr_p` files keep working.
- If you switch to such a file, delete the older versions of the same song. Two copies of one song can clash.
- Keep the original file. Repairing it in a song manager can remove the extended arrangements.

#### In the menus

- Extended arrangements show their string count, for example `Lead (8 str)` or `Bass (5 str)`. The other guitar and bass arrangements of the same song show theirs too. Songs without extended arrangements look the same as before. You can turn this off with `names=0` in `[tuner]`.
- If the mod can't start, or some of its features are off, the main menu shows a short message that says what to do. It never shows during a song. You can turn it off with `notices=0` in `[overlay]`.
- On a game version the mod doesn't support, you now get a message too. Before, the mod just did nothing.

#### Logs and downloads

- The log of the previous start is kept as `rsxr.previous.log`, so you can still send it after you started the game again.
- The log tells you when your game's exe is not the one Steam installs. If something could not be patched, it also shows what is there instead and what else is loaded into the game.
- GitHub now builds the release files from the public source code. [Install](INSTALL.md#check-your-download) shows how to check your download.
- There is a separate symbols zip for developers who want to read crash reports. Players don't need it.

### Improved

- The mod checks each place in the game's code again right before it changes it. If another mod got there first, that change is left alone.
- RSMods' Fast Load and our own fix for the endless loading screen no longer overwrite each other. If RSMods already handles it, our fix stays off.
- If a headstock update fails, the mod keeps using the headstock from before. A five- or six-string bass got the game's own headstock in that case.
- The converter for old charts, `rsxr-convert`, no longer stops at a file it can't read. It names the file and converts the rest.
- Part of the converter is now built from source, because a few antivirus programs flag the ready-made version of it.

### Fixed

#### Crashes and hangs

- The game could crash while a song was loading. This is a rare bug in the game itself and could happen with any song.
- Running out of memory while a song loaded could make the game hang.
- On a game version the mod doesn't support, the mod could in rare cases have crashed the game at the start.

#### Tuner

- After you opened the tuner from the pause menu, the game no longer listened for the low strings of a seven- or eight-string guitar until the end of the song.
- The tuner now listens all the way down to the low B of a five- or six-string bass.
- With Emulated Bass, the tuner asked for strings a guitar doesn't have on five- and six-string bass songs. It now asks for the four strings the game normally uses.
- On a five-string bass, tuning in reverse order started on a string that doesn't exist.
- The high C of a six-string bass was shown as a small `c`, and one label could say `E7` instead of C.
- One tuner message could show the name of a six-string tuning for an extended one.

#### Note detection

- After an extended song, Guitarcade and other modes kept listening for the extra low strings. They now use the normal range again.
- Octaves that use the low B of a five- or six-string bass were judged more strictly than other octaves.

#### Song menu

- On songs with more than five arrangements, scrolling the list could make the other arrangements of the next song impossible to select.
- Page Up and Page Down didn't scroll long arrangement lists when the mod's menu was turned off.

#### Colors and strings

- The glow of the low B and high C on a bass used the wrong part of the string texture.
- With a changed string spacing, some strings could lie below the fret numbers, and chord frames didn't fit. The floor, the fret numbers and the chord frames now move along. The default spacing was fine.
- If you use RSMods' custom string colors and never changed the low E, the low B now gets the color that RSMods shows.
- With newer RSMods test builds, the mod replaced the glow RSMods had already set for red strings.
- In a very long session, the neck of a new guitar could stop updating.

#### The mod's menu (F9)

- With RSMods 2.0, one press of F9 could open both menus.
- F9 now also opens the menu after a failed start when `notices=0` is set.
- The colors of the 7th string were locked in the menu when RSMods only set the note colors, although the mod still used them.
- The menu showed a code such as `VK 2D` for keys like Insert.

#### Log

- Lines were missing from `rsxr.log` when a folder name had, for example, Cyrillic, Polish or Japanese letters in it.
- When the mod couldn't start, the log sometimes gave the wrong reason. On Learn & Play it could also look as if another program had changed the game.

### For charters and tool authors

- The [native format](NATIVE-FORMAT.md#shared-packages) page explains how to make one file for everyone.
- The chart checker `native_chart.py` now reports impossible frets, fingers and slides on the extra strings. Before, you only noticed when the song didn't load.
- The settings, install and charting guides were checked against the code, and wrong parts were corrected.

### Behind the scenes

- The comments in the source code were rewritten to be short and easy to read.
- Unused code was removed.
- A weekly check tells us when RSMods starts changing the same places in the game as this mod, so we can react before it causes trouble.

### Known problems

- The picture can freeze while the game keeps running. We have seen this only with newer RSMods test builds and don't know the cause yet. If it happens to you, please send us `rsxr.log` and `RSMods_debug.txt`.
- If two players play the same five- or six-string bass song, one with a real bass and one with Emulated Bass, player 1 may be asked to tune when it isn't needed.

## 1.0.0-beta.9.2

A hotfix for starting the mod next to RSMods 2.0 and its newer test builds.

### Fixed

- With RSMods 2.0 the mod sometimes found nothing to patch at start on some PCs (RSMods changes some of the same game code, and its newer test builds change more); fixed.

## 1.0.0-beta.9.1

A small update that helps the mod start next to RSMods 2.0.

### Fixed

- With RSMods' Fast Load on, the mod sometimes switched itself off completely when the game started. Now at most the mod's menu loading retry is off.
- If the mod can't find the game code for the extended tuning filter entries, only those entries are missing. Before, the mod patched nothing at all.

## 1.0.0-beta.9

Mostly fixes for seven- and eight-string guitar and five- and six-string bass, such as the tuner, chords, colors and the headstock. Extended instruments now always use the mod's own headstock, the mod works better next to RSMods 2.0, and the guides were rewritten in plain language.

### Changed

- **Headstock:** extended guitars and basses always use the mod's headstock, so every string has its own peg. The settings `headstocks`, `headstock7` and `follow_rsmods_headstock` are gone. RSMods' Remove Headstock now hides the mod's headstock too, at the same times as the stock one.
- **Default color:** the 7th string and the bass's low B are now a darker gray (`A0A0A0` instead of `C8C8C8`), so they no longer glare when they vibrate. Colors you set yourself stay as they are.
- **Note colors:** the 7th and 8th strings' notes have their own colors from the start. If the mod can't set them, they show gray and the log says why.
- **RSMods colors:** with rainbow notes, the 7th and 8th strings keep their own shaded colors. With RSMods 2.0's "Separate Note Colors", the 7th string (and a bass's low B) uses RSMods' `note0_CB` color.
- **Documentation:** the readme, install guide, settings and charting guides were rewritten to be shorter and easier to read.

### Fixed

**Tuner**
- The tuner now comes up when a song differs from the last one only on the 7th or 8th string, for example B Standard after A Standard.
- The tuner uses the right base note for the 7th and 8th strings, so they no longer count as in tune too easily.
- Leaving the tuner no longer leaves an extra string glowing in the song.
- When the game's own headstock is shown, the tuner now shows pegs and note letters for every extra string on guitar and bass.
- The 2+2 bass headstock has smaller pegs, so they no longer overlap or reach the top of the screen.

**Chords**
- A chord on the 7th and 8th strings only now shows its notes, gets its fret number, and moves the hand position correctly after a slide.
- Accent highlights, links to the next note or chord, and palm-mute or open-string marks now cover the 7th and 8th strings.
- Two chords that differ only on the 7th or 8th string no longer share their techniques.
- `[neck] string7_line=0` now applies to chords as well as single notes.
- A chord that bends the 7th or 8th string curves its sustain in the right direction.

**Highway**
- The 7th and 8th strings' tails, and the bass's low B tail, are drawn in front of the low E, so a bent tail no longer disappears behind it.
- Extra strings' tails show their own color from the first song on, and in Riff Repeater on six-string bass.
- The glowing bars around your hand on a note hit now reach every string.
- The small pitch allowance on the lowest string now uses the 7th or 8th string's tuning.

**Chord Book**
- Common Chords show all strings of a seven- or eight-string guitar. The extra strings show as muted, because the game's chord list only has six-string shapes.
- After a five- or six-string bass song, the diagrams show the B and high e strings in their normal colors again.
- The 7th and 8th string rows now use the strings' own colors instead of fixed gray and cyan.

**Co-op**
- With a guitar and a five- or six-string bass, the bass's low B and high C glow, flash and show chord dots in the bass's own colors instead of the guitar's.
- With more than eight arrangements, scrolling "Other arrangements" no longer turns the song length into "1:001".

**Other**
- Very low tunings (a low note at G0, G#0 or A0, for example the open low A of a drop-A bass) no longer make notes played at the same time count as missed.
- If the neck for a seven- or eight-string song fails to build, the next song you pick rebuilds the guitar.
- With the game's reversed string order, the headstock strings now reach their posts.
- Nonstop Play's tuning filter has entries for extended tunings, for example B Standard 7Str and B Standard 5Str.
- With RSMods 2.0, F9 no longer opens both RSMods' window and the mod's overlay. The overlay moves to F6 (or F7, F8, F11) for that session.
- A rare crash risk when songs are switched is fixed.

<details>
<summary>Full technical entries</summary>

**Changed**

- The tuning filter in Nonstop Play has entries for common extended tunings, for example B Standard 7Str and B
  Standard 5Str. They use the same names as the tuner.
- The notes of the 7th and 8th strings now have their own colors from the moment the game starts. If the mod
  cannot set those colors, the notes show gray (or, with RSMods' rainbow notes, the 6th string's color), and the
  log says why.
- RSMods rainbow notes: the 7th and 8th strings' notes now keep their own colors (`[color] string6_color` and
  `string7_color`), shaded like the rainbow. Before, they showed the 6th string's rainbow color.
- RSMods 2.0 "Separate Note Colors": with the Custom note colors and RSMods' Extended Range on, the notes of the 7th
  string (and a bass's low B) use `note0_CB`. That is RSMods' colorblind slot for the first note, and the mod uses it
  whether colorblind mode is on or off, the same way the string itself uses `string0_CB`. The 8th string keeps its own
  `[color] string7_color`. The other note color modes, and RSMods 1.x, look the same as before. Like the other RSMods
  colors, the mod reads them when the game starts.
- Extended guitars and basses always use the mod's headstock, so every string has its own peg. The settings
  `headstocks`, `headstock7` and `follow_rsmods_headstock` are gone. If RSMods' Remove Headstock is on, the mod now
  hides its own headstock and pegs at the same times as RSMods hides the stock one: in the song with
  `RemoveHeadstockWhen = song` (the tuner still shows it), or always with `startup`. A change in RSMods' settings
  applies within a second.
- The 7th string, and the low B of a five- or six-string bass, are now a darker gray by default (`A0A0A0` instead
  of `C8C8C8`), so their vibration no longer glares brighter than the other strings. A color you set yourself in
  `rsxr.ini` stays as it is, and RSMods' Extended Range color still takes precedence when it is on.

**Fixed**

- Very low tunings: a low note at G0, G#0 or A0 (for example the open low A of a drop-A five-string bass) no
  longer reads game data that is not meant for it while the game matches notes. Before, it could make D2 or G2
  played at the same time count as missed.
- Seven- and eight-string guitar: if the neck for a song rarely fails to build, the next song you pick now rebuilds the
  guitar. Before, the guitar kept the failed neck until you picked a six-string song.
- Local co-op, "Other arrangements" with more than eight arrangements: scrolling no longer adds a digit to the song
  length in the header ("1:001" for "1:00").
- Chord Book: the Common Chords now show all strings of a seven- or eight-string guitar. The game's chord database
  only has six-string shapes, so the extra strings show as muted.
- Local co-op with a guitar and a five- or six-string bass: the bass's low B and high C now glow in the bass's own
  colors, and its chord diagrams show their dots in those colors too. A note hit on those strings also lights up in
  the bass's colors, with the flash on the note and the glowing bars and sparks on the frets. Before, they took the
  guitar's B and high e colors.
- With the game's reversed string order, the strings on the mod's headstock no longer fade out before they reach
  their posts. They now use the same draw order the game gives its own headstock strings in that order.
- Chord Book after a five- or six-string bass song: the diagrams now show the B and high e strings in their own
  colors. Before, the B string was gray and the high e had the B string's color until the next song.
- Chord diagrams on seven- and eight-string guitar: the 7th and 8th strings' rows now use the same colors as on the
  highway, including your own colors, RSMods' Extended Range color and colorblind mode. Before, they were always
  gray and cyan.
- Seven- and eight-string guitar and five- and six-string bass: when a slide without pitch ends where the hand
  position changes, a following chord that is fretted only on the extra strings now counts as fretted. The hand
  position then moves at the same time as for the same chord on the stock strings.
- Seven- and eight-string guitar and five- and six-string bass: a chord that is fretted only on the extra strings
  now gets the fret number on the highway like the same chord on the stock strings. Before, it only got one right
  after the hand position changed.
- A chord that bends the 7th or 8th string now curves its bent sustain the same way as a single-note bend on that
  string. Before, those strings did not count when the game picked the chord's bend direction.
- The sustain tails of the 7th and 8th strings and of the bass's low B are now drawn in front of the low E's tails,
  as the strings lie on the highway. Before, a bent 7th-string tail that crossed the low E's tail disappeared
  behind it.
- When you hit a single note on a seven- or eight-string guitar or a five- or six-string bass, the two glowing bars
  on the frets around your hand now reach every string. Before, they kept the six-string (or four-string) size and
  stopped short of the extra strings.
- With RSMods 2.0, F9 opened both RSMods' new settings window and the mod's overlay. When RSMods uses the overlay's
  key, the overlay now takes F6 for that session (or F7, F8 or F11 if RSMods uses F6 too). The overlay's title and
  the log show the key it uses. Your `[overlay] hotkey` setting is not changed, and you can set it to another key.
- The extra strings' sustain tails in the first song after the game starts could show the low E string's color.
  They now show their own string's color from the start. This includes the low B of a five- or six-string bass.
- Six-string bass in Riff Repeater: a note's tail could sometimes show another string's color until you paused.
  Each tail now keeps its own string's color.
- Five- and six-string bass, when the game's own in-line headstock is shown (if the mod's headstock could not be
  built): the tuner now shows a peg and note letter for
  the low B (and the 6th string) past the last stock peg. Before, it showed only four. The 2+2 stock headstock
  still shows four.
- Seven- and eight-string guitar: the small extra pitch allowance for notes on the lowest string now uses the
  tuning of the 7th or 8th string. Before, it used the low E string's tuning.
- Five- and six-string bass with the 2+2 headstock option: the pegs are drawn smaller on the extended range
  headstock, so they no longer overlap and the low B peg no longer reaches the top of the screen in the tuner.
- Seven- and eight-string guitar, when the game's own headstock is shown (if the mod's headstock could not be
  built): the tuner now shows pegs and note letters for the
  7th and 8th strings, past the last stock peg. Before, it showed only six. Headstocks with three pegs per side
  still show six.
- Seven- and eight-string guitar: the highlight of an accented chord now reaches the seventh and eighth strings, also
  on repeated chords. Before, it stopped at the sixth string.
- Seven- and eight-string guitar: a chord that uses only the seventh and eighth strings now shows its notes. Before,
  the game showed only the chord frame, as if the chord were repeated.
- Seven- and eight-string guitar: the tuner now comes up before a song whose tuning differs from your last one only
  on the 7th or 8th string, for example a B Standard song after an A Standard one. Before, the game compared only
  the six standard strings and skipped the tuner.
- Seven- and eight-string guitar: the tuner now uses the right base note for the 7th and 8th strings. Before, it
  read values meant for bass, which made those strings easier to count as in tune.
- Seven- and eight-string guitar: a note on the 7th or 8th string with a link to the next chord could miss that
  chord.
- Seven- and eight-string guitar: a chord whose 7th or 8th string links into the next note now links it, so that
  note continues the chord's sustain. Before, only the six standard strings of a chord were linked.
- Seven- and eight-string guitar and five- and six-string bass: leaving the tuner while it highlighted an extra string
  could leave that string glowing in the song. The tuner now clears the highlight on the extra strings too.
- Seven- and eight-string guitar: two chords that are the same on the six standard strings but differ on the 7th or
  8th string, for example one with an open 7th string and one with a palm-muted 7th string, no longer share their
  techniques. Each chord now keeps its own open string and palm mute marks on those strings.
- Seven- and eight-string guitar: with `[neck] string7_line=0`, chords now follow the setting the same way single
  notes do. Before, the setting only applied to single notes.
- Leaving or switching songs: the mod frees the T8/C8 chord data of a song only at a later song free instead of at
  once. Before, a part of the game that still read that data without a lock, such as the chord diagram code, could
  read freed memory when songs were switched (issue #642).

</details>

## 1.0.0-beta.8

A small update with one fix for five- and six-string bass.

### Fixed

- Five- and six-string bass: with RSMods custom string colors, the low B could glow red on upcoming and played
  notes, even though the string itself was white. This happened when its color was a white with a slight red tint.
  It now glows in its own color.

### For tool makers

- The mod's `dinput8.dll` now has a version number in its file properties, so mod managers and other tools can see
  which version is installed. In Windows you can see it under Properties, Details.

## 1.0.0-beta.7

The biggest change is that the mod now works with **Rocksmith 2014 Learn & Play**.

### Learn & Play support

- The mod now runs on Learn & Play, the new version of the game from December 2024. It still runs on the
  September 2022 version too.
- The download is the same for both versions. The mod sees by itself which version you have.
- Seven- and eight-string guitar, five- and six-string bass, chords, headstocks, the tuner and two players
  were all tested on it.
- If you use RS ASIO on Learn & Play, the mod helps it start properly. Without that, the game can say
  that the cable is removed, and the sound can drop out.
- You still need a CDLC enabler made for Learn & Play.
- Lessons, Guitarcade games and RSMods haven't been tested much on Learn & Play yet. Please report anything that
  looks wrong.

### New

- **More tones per song.** A chart can now use up to 26 tone slots (A to Z) plus the base tone. The game itself only
  has four (A to D) plus the base tone. This works for normal six-string charts too, but players need the mod to hear
  the extra tones.
- **High C color on six-string bass.** You can choose between the B string color (green) and the high e color
  (purple). It is in the F9 menu, or set `bass_high_c_b=0` under `[color]` for purple.

### Changed

- The high C on a six-string bass is now green by default, like the B string of a guitar. It was purple before. If
  RSMods changes your string colors, the high C uses the B string color from there.
- The `headstock7` setting is now called `headstocks`, because it turns all of the mod's headstocks on or off. Your
  old setting still works as long as `headstocks` isn't in your `rsxr.ini`.

### Fixed

- Sorting songs by tuning now puts seven- and eight-string guitar songs and five- and six-string bass songs in their
  own groups. Before, some were mixed in with six-string tunings.
- The tuning filter no longer shows these songs under six-string tunings. Choose Any Tuning to see them.
- If you play a five- or six-string bass chart on a guitar (Emulated Bass), the low B now has the right color, the
  grey of the bass. The extra bass strings are still only scored on a real bass.
- The Remove Headstock option in RSMods works again. To keep the mod's headstocks anyway, set
  `follow_rsmods_headstock=0` under `[assets]`.

## 1.0.0-beta.6

A bug-fix release for the finger markers (the "hand shape" markers on the neck) and a rare crash. Everything
else works as in 1.0.0-beta.5.

### Fixed

- A barre marker on a seven- or eight-string guitar now reaches across all strings. Before, it stopped at the sixth
  string.
- On five- and six-string basses, and with custom string spacing, barre markers now have the right length.
- On seven- and eight-string guitars, a barre over the low strings was drawn one string too high. Its finger
  marker now sits on the barre's lowest string.
- On bass, finger markers follow the bass string order, so they sit on the right string and have the right size.
- Fixed a rare crash while the game loads the headstock model.

## 1.0.0-beta.5

**rs7string is now RS Extended Range (RSXR), and extended-range charts have one format for every instrument.
Playing works the same as in 1.0.0-beta.4. If you update from an older version, follow the
[update steps](INSTALL.md#updating-from-100-beta4-or-earlier) to rename a few files and convert your charts once.**

### Changed

- **New name: RS Extended Range (RSXR).** The mod started with seven-string guitars and now also covers eight-string
  guitars and five- and six-string basses, so rs7string no longer fits. The files in the game folder are now
  `rsxr.ini`, `rsxr.log`, `rsxr_headstock*.bin`, the `rsxr\headstock` folder and the `*.rsxrda` files in
  `chord-diagrams`. The release zip is `rsxr-<version>.zip`. The mod no longer reads the old file names.
- **New address.** The project moved to [github.com/SomeeName/rs-extended-range](https://github.com/SomeeName/rs-extended-range),
  and the guides are at [someename.github.io/rs-extended-range](https://someename.github.io/rs-extended-range/).
  Links to the old repository still work. The old guide site address doesn't.
- **One chart format.** Extended-range charts are now ordinary charts made N strings wide, in packages named
  `<name>_rsxr_p.psarc`. Strings are numbered the same way everywhere, starting with the thickest string. Charts
  made for 1.0.0-beta.4 or earlier no longer load. Six-string guitar and four-string bass charts are not affected.
- **Chart converter in the zip.** Drag your `dlc` folder onto `tools\rsxr-convert.exe` to convert your old
  extended-range charts once. It writes a new `<name>_rsxr_p.psarc` next to each old chart and moves the old file
  into an `old-format` folder, where the game doesn't load it. It leaves official DLC and ordinary customs alone and
  deletes nothing.

### For chart authors

- The chart format has a public specification, [NATIVE-FORMAT.md](NATIVE-FORMAT.md). It covers the arrangement XML,
  the manifest, the chart and the package.
- An extended arrangement's XML is marked with `extendedRange="1"` and `strings="N"` on `<tuning>`. Seven- and
  eight-string guitar XML from Charter 0.23.3 or newer uses the same string order and only needs that marker. See
  [Charter XML](CHARTING.md#charter-xml).
- The charting guide, the chart tools guide and the format diagram were rewritten for the new format.

### Other changes

- The README and all guides were rewritten in plainer English and checked against the code. The charting guide
  now explains the `Tuning` keys for each instrument, and the known limits are up to date.

<details>
<summary>Under the hood</summary>

- The code, the files inside the headstock packages and the markers the mod writes into game memory use the RSXR
  name throughout.
- The readers for the old chart format were removed, including the old way of storing chord shapes for the extra
  strings in the chord name. This removes code that only old charts used.
- The headstock packages contain the same models as before. Only the names inside them changed, so the mod builds
  the headstock again on the first start.

</details>

## 1.0.0-beta.4

**The biggest update so far: eight-string guitar, five- and six-string bass, local co-op with the extra strings and
very low tunings without workarounds. It also fixes the game getting stuck on the white loading screen.**

> [!NOTE]
> Updating from an older version? Follow the short [update steps](INSTALL.md#update). Your own `rs7string.ini` keeps
> working.

### New

- **Eight-string guitar.** Eight-string charts play with eight strings, with nothing to set up. Notes, chords,
  slides, bends and finger numbers all work on the eighth string, and the guitar gets a headstock with eight pegs.
  The eighth string is pink by default; you can change the colour in the F9 menu. Tunings are named like
  "F# Standard 8Str".
- **Five- and six-string bass.** A bass chart made for five strings (low B) or six strings (low B and high C) gets
  a real extended bass: its own strings, frets and a headstock with one peg per string. Notes on the extra strings
  are scored, the open low B included. The tuner starts on the low B, and the low B string is grey. The bass
  headstock is built from your own game files the first time you load such a song. Four-string bass songs are
  unchanged.
- **Local co-op.** Each player gets their own instrument. Player 2 can play a seven- or eight-string guitar or a
  five- or six-string bass, and each player's notes, tuner and scoring follow their own arrangement.
- **Low tunings without workarounds.** The game now listens as low as the lowest open string of the song's tuning,
  for bass and guitar. A five-string bass in A standard or drop G, or an eight-string guitar tuned down to B, no
  longer needs the A220 reference pitch trick or a separate low tuning fix. The lowest open string that can be
  detected is G0. Songs in standard tunings are unchanged.
- **String spacing.** You can set how far apart the strings are for each extended instrument, for example to make a
  six-string bass as narrow as a four-string one. See `[neck] spacing_bass5`, `spacing_bass6`, `spacing_guitar7`
  and `spacing_guitar8` in the [settings](SETTINGS.md); `0`, the default, keeps the normal spacing.
- **More in the F9 menu.** It now also sets the eighth string's colours and how many notes a very wide chord may
  miss and still count.
- **Songs with many arrangements.** A song with more than five arrangements no longer crashes the Learn a Song
  page. The extra arrangements are in a list you can scroll with the arrow keys, the mouse wheel or Page Up / Page
  Down.

### Changes

- **The game keeps running if the mod hits a problem.** If a step of rs7string runs into an error while you play,
  that step is skipped instead of crashing the game, and `rs7string.log` gets a line starting with
  `hook fault:`. Please include that line in bug reports.
- **Fewer settings.** Settings that only changed internal values are gone, and the `rs7string.ini` in the release
  no longer lists developer and test keys. An old `rs7string.ini` still loads; the log names each key that is no
  longer used.
- Eight-string charts always play with eight strings, so the `[neck] eight` setting is gone.

<details>
<summary>The removed settings</summary>

`[neck] string7_v`, `fret_extend`, `fret_halflen`, `headstock_peg`, `eight`; `[color] ramp_swap`, `allow_inexact`;
`[chords] frame_scale`, `frame_axis`, `native_chordloops`; `[debug] head_stretch`, `head_stretch_mode`.
Chord bends, sustain techniques and chord frames on the seventh string now always use the game's own chord code.
An ini value longer than 259 characters is no longer cut short and used: the log names it and the setting is
ignored.

</details>

### Fixes

Starting the game:

- The game no longer sometimes gets stuck on the white loading screen at start.

On the highway and the neck:

- The glowing box and bars that show where your hand goes for a chord or note now cover every string on all
  extended instruments. They used to stop before the last string.
- Chord frames on the highway always cover all strings of a seven-string guitar.
- The song camera stays lined up with the highway on extended instruments, so the fret numbers stay on screen, also
  with reversed strings and left-handed layouts.
- The seventh string no longer keeps vibrating after a note ends, and a bend on it bends the right string.

Tuner and menus:

- Right-handed seven-string tuner: the outer pegs and the high e letter are no longer cut off.
- After closing and reopening the F9 menu, the first click outside it reaches the game again.
- Numbers saved from the F9 menu are written as shown, like `1.34`, not `1.33999...`.

Colours and other mods:

- Rocksmith Audio Bridge is recognised like RSMods, so its Extended Range low B colour and the string glow fix
  also apply with Audio Bridge installed.
- With RSMods custom string colours, the seventh string no longer loses its colour after many songs in one session.
- Local co-op with a guitar and a five- or six-string bass: the bass's low B notes and string are grey, and the
  guitar's B string keeps its own colour.

Headstocks:

- Headstock models built from your game files are rebuilt once when a new rs7string version ships a changed
  headstock. A model file of your own that you set in `rs7string.ini` is never touched.
- An incomplete headstock build is repaired on the next start.

Stability:

- Many crash and glitch fixes from a full review of the code: starting the game, loading songs, graphics resets
  (such as Alt+Tab), the F9 menu, custom string spacing and co-op menus are all more robust.

<details>
<summary>Stability fixes in detail</summary>

- No crash when an extended guitar cannot be fully set up, or when its fret grid is still waiting to be expanded.
- Extended-bass profiles no longer hang after a logging failure.
- A rare startup timing problem could corrupt string colours or crash the game: rs7string now checks again right
  before it patches and leaves the game unpatched when the colours are already being built.
- If preparing a song's chords fails, the song still loads, without those chords.
- The highway floor finds its place again when the string positions only become ready after loading.
- The delayed tuner start covers every extended string.
- Extra-string colours apply consistently during play, and survive graphics resets, texture reloads and the F9
  menu opening.
- The F9 menu retries its start, gives the game its input back when it closes or fails, no longer leaves stale keys
  when reopened and no longer changes the selected arrangement while you navigate it.
- Patching the game is safer: a patch that cannot be written safely is left out instead of risked.
- Settings saved with a relative file name go to the same `rs7string.ini` they were read from.
- Custom string spacing keeps working after an internal error.
- Reopening co-op arrangement lists no longer leaks memory.
- Custom headstocks are kept in more cases: behind directory junctions, during builds and when they are named like
  temporary or cache files.

</details>

For chart makers:

- Chart tools: arrangement selection updates the matching tunings together, partly updated song data gets all
  missing guitar tuning offsets, raw PSARC data is kept and damaged compressed blocks are rejected. Release archives
  no longer include stray chord-diagram files.
- Docs: the documentation is now also a website with search,
  [someename.github.io/rs-extended-range](https://someename.github.io/rs-extended-range/), with clearer notes on headstock
  rebuilds, what bass charts need and which manifest keys set the string count.

### Known limits

- Local co-op with a guitar and a five- or six-string bass: the low B's string glow, fret wires, scale markers and
  chord diagram dots still use the guitar's B string colour.
- Local co-op, "Other arrangements" with more than eight arrangements: after scrolling, the song length in the
  header shows an extra digit ("1:001" for "1:00") until you leave the menu.
- Six-string bass in Riff Repeater: rarely, a note's tail is drawn in another string's colour. Pausing and resuming
  fixes it.

## 1.0.0-beta.3

### New

- Make the F9 menu easier for players: one tab bar (Seventh string, Guitar, Tuner, Menu, Advanced) opens on the
  everyday settings in plain words (string colours, guitar look, tuner, menu size and key), each with a `(?)` hint on
  hover and no scrolling. Technical settings are under the **Advanced** tab, and settings that need a game restart
  are marked `*`.
- Stop the tuner's wrong-instrument warning in seven-string Drop A, A Standard and G Standard. This is on by default
  (`[tuner] lowrange`); set it to `0` for the old behaviour.
- Use RSMods' Extended Range low B colour for the seventh string by default when that mode is enabled.
  Turn off `[color] rsmods_extended_range` to use your own normal and colourblind colours.
- Keep personal data out of `rs7string.log` by default: your Windows user name, user folder and computer name are
  replaced by `<user>`, `%USERPROFILE%` and `<pc>`, so the log can be shared as it is. `[debug] log_redact=0` turns
  it off.

### Fixes

- Stop clicks, the mouse wheel and typing in the F9 menu from also reaching the game behind it.
- Show seventh-string notes in the seventh string's colour when RSMods custom string colours or
  Extended Range are on. They were grey or white before.
- Fix RSMods custom, Extended Range and rainbow string colours addressing the wrong colours
  with rs7string, including colourblind mode, headstock pegs and fret numbers.
- Detect RSMods' Extended Range colour before its proxy DLL loads, including when Windows' XInput DLL is also loaded.
- Give the selected tuner peg of a 3+3 headstock a glow in the shape of the in-line peg that is
  shown. It followed the hidden stock peg before.
- Keep the seventh peg's tuner glow in the seventh string's colour. Bright colours such as RSMods'
  Extended Range low B turned cyan.
- Keep the selected tuner peg and its coloured glow in sync when RSMods applies Extended Range colours.
- Keep the seven-string tuner on low B when entering from a mode that selects the starting string twice.
- Show the glow outline of a pure red string (such as a low E of `800000`) with RSMods custom string
  colours. RSMods gave it a near-black glow, so the outline was invisible.
- Mark double stops like the stock game in songs whose chord data rs7string did not convert.
- Bend the seventh and eighth strings toward the neck's middle when plucked, like the low E.

### For testers

- Add test-only settings `force_colourblind`, `force_lefty` and `force_headstock` for automated in-game tests.
  They change only the running game; your profile keeps its own settings.

## 1.0

The first release: seven-string guitar charts in Rocksmith 2014 Remastered on Windows.

### Playing

- Play on a seven-string highway, with note detection and scoring on the low B string. Alternate
  tunings work.
- Play chords that use the seventh string, with seven-row chord diagrams, finger numbers,
  open-string bars and technique visuals.
- See a fret grid and fret bars that reach across all seven strings.
- Play with the game's reversed string order. The highway, fret bars and floor bars follow it.

### Guitar and tuner

- Select a seven-string song and the guitar is built with seven strings. Six-string songs rebuild it
  with six. Session Mode, Guitarcade, Lessons and the technique hub also return it to six strings.
- Tune all seven strings before a song, starting on low B. Seven-string tuning names such as
  `B Standard 7Str` appear in the song list, on song pages and in the tuner.
- Get a seven-peg headstock, built automatically from your own installed game. No separate
  model-building tools are needed. Do not share the generated model files.
- Use right- or left-handed profiles. The in-line seven-string headstock is shown with the game's
  6-in-line headstock option (German UI: "6 in Reihe"). With the 3+3 option a seven-string guitar
  shows the same in-line headstock and pegs; six-string guitars keep the stock 3+3 headstock.
- Give the seventh string its own colour (light grey by default), with a separate colourblind setting.

### Setup and tools

- Load plain (unencrypted) PSARC charts with the built-in loader. Any CDLC enabler for the supported
  game build works; no special plain PSARC enabler build is needed.
- Avoid the freeze caused by clicking in the CDLC enabler's console. Console QuickEdit is turned off
  by default.
- Change settings and check status in the F9 overlay.
- Seven-string support runs on the native game layouts only. The switches of the older seven-string
  code are gone; an `rs7string.ini` that still has them loads, and the log lists each one as ignored
  (see [Removed settings](SETTINGS.md#removed-settings)). If a part of the seven-string support cannot
  start, rs7string leaves the game unchanged (six strings) and says why in `rs7string.log`.

### For chart authors

- Seven-string charts use the normal Lead and Rhythm arrangements. See the
  [charting guide](CHARTING.md) for tuning, notes, chords and techniques.
- Existing six-string charts are not converted. Eight-string charts are not supported yet.

See [INSTALL](INSTALL.md) for requirements, setup and known limitations, and [SETTINGS](SETTINGS.md)
for defaults.
