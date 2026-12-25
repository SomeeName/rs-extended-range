# Install RS Extended Range

**Install, check, update and remove RS Extended Range on Windows.**

[README](../../README.md) · **Install** · [Settings](SETTINGS.md) · [Charting](CHARTING.md) · [Changelog](CHANGELOG.md)

**The game folder** is the folder with `Rocksmith2014.exe`. Custom songs (CDLC) are `.psarc`
packages in its `dlc` folder. The game needs a CDLC enabler to load them, for example
[RSCDLCEnabler-TooManyCoresFix](https://github.com/Lovrom8/RSCDLCEnabler-TooManyCoresFix), which installs as
`D3DX9_42.dll`. [RSMods](https://github.com/Lovrom8/RSMods) (game tweaks) and RS_ASIO (ASIO audio interfaces) are
optional.

> [!TIP]
> Close the game and back up. Copy the mod files into the game folder and a chart into `dlc`. Start the game and
> press **F9** to see that the mod runs.

## Requirements

- Rocksmith 2014 Remastered on Steam, the **September 2022 build** or **Learn & Play**. The same files work on both.
  On any other build the mod changes nothing in the game. It shows a short message on screen, and `rsxr.log` says
  `unsupported game build ... nothing patched`.
- A CDLC enabler for that build.
- A seven- or eight-string guitar, or a five- or six-string bass, that already works with Rocksmith.
- Charts made for RS Extended Range. Most are named `*_rsxr_p.psarc` and need the mod. Shared packages have a normal
  name (`*_p.psarc`), and players without the mod can play their normal arrangements. See the
  [charting guide](CHARTING.md).

The mod loads both kinds by itself (`[psarc] plain=1`, the default), so a normal CDLC enabler is enough. The
plain-PSARC build from
[RSCDLCEnabler-TooManyCoresFix pull #1](https://github.com/Lovrom8/RSCDLCEnabler-TooManyCoresFix/pull/1) works too.

## Check your download

The release files are built by GitHub from the public source code, not on someone's PC. GitHub signs a record of
which workflow and commit built them. This check is optional.

- With the [GitHub CLI](https://cli.github.com/), check the zip you downloaded. Run `gh auth login` once before the
  first check, because the command needs a GitHub account:

    ```powershell
    gh attestation verify rsxr-<version>.zip -R SomeeName/rs-extended-range
    ```

    It says `Verification succeeded!` when the file was built by this repository. The same command works for the
    extracted `bin\Release\dinput8.dll`.
- Without it, compare the SHA-256 hash with the line for the zip in `SHA256SUMS.txt` from the same release:

    ```powershell
    Get-FileHash rsxr-<version>.zip -Algorithm SHA256
    ```

    The hash must be the same (capital or small letters do not matter). If either check fails, do not install the
    files.

A few small antivirus engines flag `dinput8.dll` or `tools\rsxr-convert.exe`. The mod changes the game's code in
memory, and the converter is a Python program packed into one file. Both look like what some malware does, so these
engines warn about them without finding anything harmful. The release files are built on GitHub from the public
source code, and the check above shows that. If your antivirus flags them, please report it to its vendor as a false
positive.

## 1. Close the game and back up

> [!WARNING]
> Never change files in the game folder while Rocksmith is running.

1. Close Rocksmith completely.
2. In Steam, open Rocksmith 2014's **Properties > Installed Files > Browse**. This opens the game folder.
3. Move any existing `dinput8.dll`, `rsxr.ini` or `chord-diagrams` folder to a backup folder outside the game
   folder. If that `dinput8.dll` belongs to another mod, read [Compatibility](#compatibility) first.
4. Install a CDLC enabler with its own instructions. Back up any file it replaces.

## 2. Copy the mod files

1. Download the zip from the [latest release](https://github.com/SomeeName/rs-extended-range/releases/latest) and
   extract it to a folder **outside** the game folder. The mod files are in its `bin\Release` folder.
2. Copy these into the game folder, not into `dlc`:
   - `dinput8.dll` (the mod) and `rsxr.ini` (its settings)
   - `rsxr_headstock.bin`, `rsxr_headstock_lh.bin`, `rsxr_headstock_bass.bin`, `rsxr_headstock_bass_lh.bin` and
     `rsxr_headstock.LICENSE.md`, the data for building the headstock
   - the whole `chord-diagrams` folder, for seven- and eight-row chord diagrams

<details markdown="1">
<summary>Details</summary>

The `chord-diagrams` folder holds `commonlib.rsxrda`, `contentpanel.rsxrda`, `ge_game.rsxrda`, `LICENSE` and
`README.md`. With `[chords] diagrams7=1`, the default, the mod uses these recipes to change the game's chord-diagram
movies in memory. If a movie doesn't match a recipe, the mod leaves it unchanged.

</details>

## 3. Headstock (built on first use)

The extended headstock models are made from the game's own files, so the release can't include them. The mod
builds them the first time the game loads a guitar (once per hand) or a five- or six-string bass, which can take a
moment. They go into `rsxr\headstock` in the game folder and are reused later. If the build fails, the mod
uses the models from an earlier build, or the stock headstock if there are none.

Extended instruments always use the mod's headstock. For RSMods' Remove Headstock, see [RSMods](#rsmods).

<details markdown="1">
<summary>Details</summary>

The builder needs the `.bin` files next to `dinput8.dll`. It reads the game's files through the game's own loader
and uses no keys. When a new version changes the headstock, it rebuilds the default models.

In `rsxr.log`, `hsbuild: built` or `hsbuild: cached` means the model is ready, and
`assetload: self-built ... model in use` means the game shows it. `hsbuild: FAILED` gives the reason, and
`hsbuild: missing/unreadable <bin> next to DLL` means a `.bin` file is missing.

</details>

<details markdown="1">
<summary><b>Advanced: use your own headstock model</b></summary>

1. Close Rocksmith. Copy your model into `rsxr\headstock`, with its `.dds` textures beside it. Use names that
   differ from the generated files, so a rebuild doesn't replace them.
2. In `rsxr.ini`, under `[assets]`, set `headstock8_file` and `headstock8_file_lh` for the right- and left-handed
   eight-peg models, and `headstock7_file` and `headstock7_file_lh` for the seven-peg models. Use absolute paths, or
   names relative to `[assets] dir`.
3. Save the file as `rsxr.ini`, not `rsxr.ini.txt`.

Alternate models for other stock headstocks are named `<dir>\<stock base><suffix>.nif`. Copying `rsxr_peg.nif`
alone doesn't replace the peg. The game uses the stock peg unless you supply a file named as above.

With `selfbuild=1` (the default), a missing standard model gets built, but a file you named yourself never does. If
`selfbuild` is off, the build fails or your file is missing, the mod looks for an edited file named as above, and
otherwise keeps the stock model. An empty value, `none`, `off` or `0` for `headstock8_file` or `headstock8_file_lh`
turns off the guitar builder for that hand. The seven-peg keys only turn off the seven-peg models. `selfbuild=0`
turns off all headstock builds, including bass.

</details>

## 4. Add a test chart and check the install

Convert charts made for an earlier version first with the
[chart converter](CHARTING.md#charts-made-for-earlier-versions).

1. Close Rocksmith. Copy a chart (`*_rsxr_p.psarc`) that you know works into the `dlc` folder. Back up any package
   with the same name first. No chart yet? Make one with [DotCharter](https://github.com/SomeeName/DotCharter), as
   the [charting guide](CHARTING.md) explains.
2. Start Rocksmith and press **F9** to open the mod's overlay. Under **Advanced**, check the **Status** and **Log**
   tabs for errors.
3. Choose the extended arrangement. The tuning name shows the string count, such as `B Standard 7Str`.
4. Play the chart. Compare it with the table below, and check that notes on the extra strings are detected.
5. Play an ordinary six-string or four-string song. It should look and play as before.

| Instrument | Extra strings in standard tuning | Headstock |
|---|---|---|
| 7-string guitar | low B | seven pegs |
| 8-string guitar | low B, low F# | eight pegs |
| 5-string bass | low B | five pegs, in line |
| 6-string bass | low B, high C | six pegs, in line |

## Logs and settings

The log `rsxr.log` and the settings file `rsxr.ini` are next to `dinput8.dll`. The log shows what the mod patched at
startup and how many strings each song uses. It replaces your Windows user name, user folder and computer name with
`<user>`, `%USERPROFILE%` and `<pc>`, but read it before you post it anyway. A key missing from `rsxr.ini` uses its
default. [SETTINGS](SETTINGS.md) lists every key and when a change takes effect. The log of the start before is
kept as `rsxr.previous.log`, so a failed start's log is still there after one more start.

## Update

1. Close Rocksmith.
2. Replace `dinput8.dll`, the four `.bin` files, `rsxr_headstock.LICENSE.md` and the `chord-diagrams` folder with
   the new ones. Keep your own `rsxr.ini` if you changed it.
3. Leave the `rsxr\headstock` folder alone. The mod rebuilds its own models when needed and keeps yours.

### Updating from 1.0.0-beta.4 or earlier

1. Close Rocksmith. To keep your settings, rename `rs7string.ini` to `rsxr.ini` and use it instead of the one in the
   zip. Copy the other files as in [step 2](#2-copy-the-mod-files). The log names any old settings it ignores.
2. Move your own models from `rs7string\headstock` to `rsxr\headstock`. If `dir` under `[assets]` points to the old
   folder, change it to `rsxr\headstock\` or delete the line.
3. Delete `rs7string.log`, the `rs7string_headstock*` files, the `rs7string` folder and the `*.rs7da` files in
   `chord-diagrams`.
4. The mod no longer reads old charts. Convert them once by dragging your `dlc` folder, or single `_p.psarc`
   files, onto `tools\rsxr-convert.exe` from the zip.

The converter writes `<name>_rsxr_p.psarc` next to each old chart and moves the old one to
`old-format\<name>_p.disabled.psarc`. It skips other songs and deletes nothing. When everything plays, delete the
`old-format` folders. To go back to an older
mod version, rename an old file to `<name>_p.psarc`, move it out of `old-format` and delete its `<name>_rsxr_p.psarc`.

## Compatibility

| Component | Works? | What to know |
|---|---|---|
| CDLC enabler | Required | Any enabler for your game build. |
| RSMods | Yes | Tested with 1.2.8.4 and 2.0.0.0. See [RSMods](#rsmods). |
| Rocksmith Audio Bridge | Yes | Tested with 4.3.1. See [Audio Bridge](#rocksmith-audio-bridge). |
| RS_ASIO | Yes | |
| Another mod using `dinput8.dll` | Maybe | Only if your setup can load both. Back up the other mod's file first. |
| macOS | No | |
| Wine/Proton, Steam Deck | Not tested | |

### RSMods

RSMods 2.0 also uses F9. When it does, the overlay moves to F6, or to F7, F8 or F11 if F6 is taken, and the log says
which. Set `[overlay] hotkey` to pick a key yourself.

With RSMods' Extended Range on, the 7th string and a bass's low B take RSMods' low string color
(`[color] rsmods_extended_range`, on by default). With RSMods 2.0's Separate Note Colors set to Custom, their notes
take its first note color instead, while the string line keeps the string color. The 8th string always uses the mod's own color. The mod reads RSMods' colors when the game
starts.

With RSMods' Remove Headstock on, the mod's headstock is hidden along with the stock one.

RSMods 2.0's "More than five arrangements" works together with the mod: it adds a scroll bar to the mod's list of
extra arrangements in Learn a Song.

### Rocksmith Audio Bridge

The Audio Bridge replaces RSMods' `xinput1_3.dll` and installs its own `RSMods\RSMods.exe`. Don't mix its files with
RSMods 2.0's. That mix crashes the game a few seconds after the main menu, with or without RS Extended Range. Install
one or the other with its own installer.

## Troubleshooting

| Problem | What to do |
|---|---|
| No overlay and no log | Put `dinput8.dll` and `rsxr.ini` next to `Rocksmith2014.exe`. Check the game build, and that no other mod replaced `dinput8.dll`. |
| The log reports patch or site failures | Check the game build. |
| F9 does nothing, but the log exists | Check `enabled=1` and `hotkey` under `[overlay]`, then restart. With RSMods 2.0 the overlay may be on F6. Search the log for `overlay: hotkey`. |
| The chart is missing or fails to load | It must be a PC chart in `dlc`, and you need a CDLC enabler. The log should say `plain psarc: provided by RSXR` or `plain psarc: provided by the CDLC enabler`. If it does, ask the chart author to check the `ExtendedRange` marker and tuning in the [native format](NATIVE-FORMAT.md). |
| The enabler logs `Plain PSARC: pattern not found` | That's expected when the enabler has its own plain PSARC support and RS Extended Range patched the game first. |
| Wrong number of strings | The chart must be made for your extended instrument. Renaming an ordinary chart doesn't help. |
| Stock headstock, or no headstock build | Check that the `.bin` files are next to `dinput8.dll`, that `selfbuild` isn't `0`, and the `hsbuild:` lines in the log. Restart after you change asset settings. To retry a build, close the game and rename `rsxr\headstock`. |
| Wrong gem color on an extra string | Check the `[color]` settings. RSMods custom note colors can override them. |
| A song stops after about seven seconds with orange speaker rings, or detection is poor on all strings | That's a game or audio-device problem. Test your audio setup with a normal six-string song. If you use RS_ASIO, check its settings and log. |
| Arrow keys don't select tuner strings | They only work in the precision view. Press Space or play a note to enter it. |
| A setting seems ignored | Most edits need a game restart, some a new tuner session. See [SETTINGS](SETTINGS.md). |

> [!TIP]
> Report bugs in the [issue tracker](https://github.com/SomeeName/rs-extended-range/issues). Include the mod
> version, game build, chart, tuning, changed settings, other mods, the steps and the relevant lines of `rsxr.log`.
> Remove personal file paths and don't attach game files.

## Known limitations

- Tuning names are English only, and not every alternate tuning has its own name for the extended instruments.
- The tuning filter in Nonstop Play (PAUSENLOS SPIELEN in the German UI) lists only common extended tunings
  (B Standard, Drop A and A Standard 7Str, F# Standard and E Standard 8Str, B Standard 5Str and 6Str). Songs in
  other extended tunings show up under Any Tuning.
- By default you can miss up to two notes of a seven- or eight-note chord. Set `[chords] wide_misses=0` for strict
  checks.
- Extended guitars and basses always show the mod's in-line headstock. Six-string guitars and four-string basses
  keep the headstock you chose.
- Distant gems on the extra strings can blend neighboring colors on some textures.

Bends, slides, harmonics and chord techniques on the extra strings, the bend reset after seeking or restarting, and
tuner thresholds in low tunings haven't had a final check with a real guitar yet.

## Uninstall

1. Close Rocksmith.
2. Delete `dinput8.dll`, `rsxr.ini`, the four `rsxr_headstock*.bin` files, `rsxr_headstock.LICENSE.md` and the
   `chord-diagrams` folder from the game folder.
3. Restore the files you backed up in [step 1](#1-close-the-game-and-back-up).
4. Move `*_rsxr_p.psarc` charts out of `dlc`, because the game can't load them without the mod. Shared packages can
   stay. The game then shows only their normal arrangements.
5. If you like, delete `rsxr.log` and the `rsxr` folder.

Keep or remove the CDLC enabler, RSMods and RS_ASIO with their own instructions.
