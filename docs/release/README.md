# RS Extended Range documentation

**Start here if you downloaded the release zip.**

[README](../../README.md) · [Install](INSTALL.md) · [Settings](SETTINGS.md) · [Charting](CHARTING.md) · [Changelog](CHANGELOG.md)

RS Extended Range (RSXR) adds seven- and eight-string guitar and five- and six-string bass to Rocksmith 2014
Remastered (Steam, September 2022 build or Learn & Play). You need charts made for the extra strings.

## Play in five minutes

1. Close Rocksmith. In the game folder (with `Rocksmith2014.exe`), back up any `dinput8.dll`, `rsxr.ini` and
   `chord-diagrams` folder. If `dinput8.dll` belongs to another mod, check
   [compatibility](INSTALL.md#compatibility) first.
2. Install a CDLC enabler, the mod that lets the game load custom songs, for example
   [RSCDLCEnabler-TooManyCoresFix](https://github.com/Lovrom8/RSCDLCEnabler-TooManyCoresFix).
3. From the zip's `bin\Release` folder, copy `dinput8.dll`, `rsxr.ini`, the four `rsxr_headstock*.bin` files,
   `rsxr_headstock.LICENSE.md` and the `chord-diagrams` folder into the game folder.
4. Put a chart made for RS Extended Range (usually `*_rsxr_p.psarc`) in the game's `dlc` folder.
5. Start the game and press **F9**. **Advanced > Status** shows whether the mod is running. No overlay? See
   [troubleshooting](INSTALL.md#troubleshooting).

## What do you want to do?

| I want to... | Read |
|---|---|
| Install, update, remove or fix the mod | [Install guide](INSTALL.md) |
| Change colors, the overlay key and more | [Settings](SETTINGS.md) |
| See what's new | [Changelog](CHANGELOG.md) |
| Make a chart | [Charting guide](CHARTING.md) |
| Convert charts made for earlier versions | [Chart converter](CHARTING.md#charts-made-for-earlier-versions) |
| Add extended-range export to a chart tool | [Native format](NATIVE-FORMAT.md) |
| Prepare a release (maintainers) | [Releasing](../RELEASING.md) |

## License and game assets

RSXR is MIT licensed. The chord diagrams and headstock data have their own MIT licenses in `chord-diagrams/LICENSE`
and `rsxr_headstock.LICENSE.md`. `tools\rsxr-convert.exe` is `tools/rsxr_convert.py` packed with
[PyInstaller](https://pyinstaller.org). It includes the Python runtime, under the
[PSF license](https://docs.python.org/3/license.html).

The release has no Ubisoft assets or keys. Don't share the headstocks and chord diagrams the mod builds from your
game files.
