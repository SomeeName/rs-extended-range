# RS Extended Range

**Play seven- and eight-string guitar or five- and six-string bass in Rocksmith 2014 Remastered.**

[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)
[![Platform: Windows](https://img.shields.io/badge/platform-Windows-0078D6.svg)](#requirements)
[![Game: Rocksmith 2014 Remastered PC](https://img.shields.io/badge/game-Rocksmith%202014%20Remastered%20PC-orange.svg)](#requirements)
[![Game build: September 2022 and Learn & Play](https://img.shields.io/badge/game%20build-Sept%202022%20%7C%20Learn%20%26%20Play-lightgrey.svg)](#requirements)
[![Release](https://img.shields.io/github/v/release/SomeeName/rs-extended-range?include_prereleases&label=release)](https://github.com/SomeeName/rs-extended-range/releases)
[![Docs](https://img.shields.io/badge/docs-someename.github.io%2Frs--extended--range-8A2BE2.svg)](https://someename.github.io/rs-extended-range/)

RS Extended Range (RSXR) adds seven- and eight-string guitar and five- and six-string bass to Rocksmith 2014
Remastered. Seven-string guitar adds a low B, and eight-string a low F# below it. Five-string bass adds a low B, and
six-string a high C. You need charts made for the extra strings. Normal songs play as before.

> [!TIP]
> These docs are also on the [website](https://someename.github.io/rs-extended-range/), with search.

## Start here

- **Play:** read the [install guide](docs/release/INSTALL.md), then [settings](docs/release/SETTINGS.md) and the [FAQ](#faq) if you need them.
- **Make charts:** start with the [charting guide](docs/release/CHARTING.md). Tool authors want [chart tools](docs/release/CHART-TOOLS.md).
- **Work on the code:** start with [developer start](docs/GETTING-STARTED.md), then [development](docs/DEVELOPMENT.md).

<img width="1922" height="1107" alt="Rocksmith gameplay with RS Extended Range" src="https://github.com/user-attachments/assets/f8ecad58-917e-4565-abb6-996a14270a64" />

## Features

- Seven- and eight-string guitar and five- and six-string bass. Alternate tunings work, down to G0.
- Local co-op. Player 2 can play extended-range guitar or bass too.
- Songs with more than five arrangements.
- Extra-string colors, with their own colorblind settings.
- Fret bars, chord diagrams and the tuner cover all the strings. Tunings get names such as `B Standard 7Str`.
- Headstocks for seven-string, eight-string and bass, built from your own game files.
- Reversed string order works.
- RSXR loads plain (unencrypted) custom songs, called CDLC. Any CDLC enabler for your game build works alongside it.
- Clicking in the CDLC enabler's console no longer freezes the game.
- Press F9 in the game for settings and the mod's status.

Every change is in the [changelog](docs/release/CHANGELOG.md).

## Requirements

| You need | Details |
|---|---|
| Rocksmith 2014 Remastered for PC (Steam) | The **September 2022 build** or **Learn & Play** (the December 2024 update). The same `dinput8.dll` works on both. On any other build RSXR does nothing. |
| A CDLC enabler for that build | It lets the game load CDLC, for example [RSCDLCEnabler-TooManyCoresFix](https://github.com/Lovrom8/RSCDLCEnabler-TooManyCoresFix). |
| A seven- or eight-string guitar, or a five- or six-string bass | Plus a working Rocksmith audio input. |
| Extended-range charts | Made for RSXR, for example with [DotCharter](https://github.com/SomeeName/DotCharter). |

[RSMods](https://github.com/Lovrom8/RSMods) and RS_ASIO are optional and work with RSXR. macOS, Wine/Proton
and Steam Deck are untested.

## Quick install

1. Close Rocksmith. In your game folder (with `Rocksmith2014.exe`), back up any `dinput8.dll`, `rsxr.ini` and
   `chord-diagrams` folder. If `dinput8.dll` belongs to another mod, read the
   [compatibility notes](docs/release/INSTALL.md#compatibility) first.
2. Install a CDLC enabler for your game build.
3. Download the [latest release](https://github.com/SomeeName/rs-extended-range/releases/latest) ZIP and extract it
   outside your game folder.
4. From its `bin\Release` folder, copy `dinput8.dll`, `rsxr.ini`, all four `rsxr_headstock*.bin` files,
   `rsxr_headstock.LICENSE.md` and the `chord-diagrams` folder into your game folder.
5. Copy your extended-range charts (`*_rsxr_p.psarc` files) into the game's `dlc` folder.
6. Start Rocksmith and press F9. **Advanced > Status** in the overlay shows whether the mod is running.

The first load of a guitar or extended bass is slower because RSXR builds the headstocks then. The
[install guide](docs/release/INSTALL.md) covers troubleshooting and uninstalling.

## Known issues

- By default a seven- or eight-note chord counts with up to two notes missed. See `[chords] wide_misses` in
  [Settings](docs/release/SETTINGS.md).

All but the chord misses are only visual. See the [full list](docs/release/INSTALL.md#known-limitations) and the
[technical notes](docs/architecture/13-known-limitations-and-open-risks.md#13-known-limitations-and-open-risks-10).

## Making charts

Use [DotCharter](https://github.com/SomeeName/DotCharter), a free chart editor for Windows.

1. Download the latest [DotCharter release](https://github.com/SomeeName/DotCharter/releases/latest).
2. Create a song or import audio, Guitar Pro, Editor on Fire, Rocksmith XML or MIDI.
3. In the arrangement settings, set the string count and tuning, for example seven strings in B Standard.
4. Chart as usual, with the extra strings as extra rows.
5. Export with **RS Extended Range** and copy the `*_rsxr_p.psarc` file into the game's `dlc` folder.

For other tools, read the [charting guide](docs/release/CHARTING.md) and the
[native format](docs/release/NATIVE-FORMAT.md). To convert charts made for earlier versions, see
[Charts made for earlier versions](docs/release/CHARTING.md#charts-made-for-earlier-versions).

## Settings

Settings are in `rsxr.ini`, next to `dinput8.dll`. You can change many of them in the **F9** overlay too.
[SETTINGS.md](docs/release/SETTINGS.md) lists every setting and its default.

## FAQ

<details markdown="1">
<summary><b>Does it work in local co-op?</b></summary>

Yes. Each player has their own instrument, arrangement, tuning and scoring. Player 2 can play extended-range guitar
or bass too.

</details>

<details markdown="1">
<summary><b>Can I play a six-string chart on a seven-string guitar?</b></summary>

No. You need a chart made for the extra strings. Renaming a six-string chart or changing its tuning doesn't convert
it.

</details>

<details markdown="1">
<summary><b>Does RSXR change game files or include Ubisoft assets?</b></summary>

No. RSXR changes the game only in memory, and deleting its files uninstalls it. It contains no Ubisoft assets or
keys. It builds the headstocks and chord diagrams from your own game files. **Don't share those files.**

</details>

## How this project was made

RS Extended Range was built with a lot of help from [Claude Code](https://claude.com/claude-code), Anthropic's AI
coding agent.

AI agents reverse-engineered the game and wrote most of the code, tests and docs. The maintainer set the goals,
made the design decisions, and tested the results in Rocksmith with a real guitar.

The developer docs mark each claim about game behavior as verified or not yet verified. Verified means checked
against the game's code or in the game.

Expect rough edges, and please report them.

## Contributing

To report a bug, open an [issue](https://github.com/SomeeName/rs-extended-range/issues) and attach your `rsxr.log`
without personal paths or game files. For code, read [CONTRIBUTING.md](CONTRIBUTING.md), [DEVELOPMENT.md](docs/DEVELOPMENT.md),
[ARCHITECTURE.md](docs/ARCHITECTURE.md) and, for coding agents, [AGENTS.md](AGENTS.md). Security issues go through
[SECURITY.md](SECURITY.md). Please follow the [Code of Conduct](CODE_OF_CONDUCT.md).

## License

RS Extended Range is released under the [MIT License](LICENSE). The
[chord-diagram recipes](https://github.com/SomeeName/rs-extended-range/blob/main/data/chord-diagrams/LICENSE) and
[headstock data](https://github.com/SomeeName/rs-extended-range/blob/main/data/headstock/LICENSE.md) have their own
MIT licenses. Bundled libraries are in
[third_party](https://github.com/SomeeName/rs-extended-range/tree/main/third_party) and [NOTICE.md](NOTICE.md).

Rocksmith is a trademark of Ubisoft. RS Extended Range is not affiliated with or endorsed by Ubisoft.

Thanks to the authors of the Rocksmith CDLC enablers, [RSMods](https://github.com/Lovrom8/RSMods), RS_ASIO and Dear
ImGui.

## Support

RS Extended Range is free. If you like it, you can support it on Ko-fi.

[![ko-fi](https://ko-fi.com/img/githubbutton_sm.svg)](https://ko-fi.com/A3U028PMFM)
