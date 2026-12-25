# RS Extended Range settings

**Every `rsxr.ini` key, its default, and when a change takes effect.**

Coming from 1.0.0-beta.4 or earlier? Rename `rs7string.ini` to `rsxr.ini` to keep your settings
([update steps](INSTALL.md#updating-from-100-beta4-or-earlier)).

[README](../../README.md) · [Install](INSTALL.md) · **Settings** · [Charting](CHARTING.md) · [Changelog](CHANGELOG.md)

> [!TIP]
> **Most players never need to change anything.** Press **F9** in the game for the common settings.

## The settings most people change

| To change | Setting | Where |
|---|---|---|
| Seventh or eighth string color | `string6_color`, `string7_color`, plus `_cb` for colorblind mode | [Color](#color-color), F9 |
| Tuning names (`B Standard 7Str`) | `name_prefix`, `name_suffix`, or `names=0` for stock names | [Tuner](#tuner-tuner), F9 |
| Neck width | `spacing_guitar7`, `spacing_guitar8`, `spacing_bass5`, `spacing_bass6` | [Neck](#neck-neck), F9 |
| Allowed misses in big chords | `wide_misses=0` | [Chords](#chords-chords), F9 |
| Overlay key | `hotkey` | [Overlay](#overlay-overlay), F9 |

## How settings work

`rsxr.ini` is in the game folder, next to `dinput8.dll`. Change it in the game with **F9**, or close
the game and edit the file. Move the mouse over a control in the **Advanced** tab to see the name of its key. **Save to rsxr.ini** writes only the
keys you changed and keeps your other keys and comments.

A missing key uses its default. Switches are `0` (off) or `1` (on). A switch or whole number with any other value
counts as `0`, and the log says so. A decimal, text or color with an invalid value uses its default. The overlay
only accepts valid values. If it doesn't know a `hotkey` name, it uses F9 from the next start.

The `string<N>_*` color keys count strings from 0, like the game does, so `string6_*` is the seventh string and
`string7_*` the eighth.

**Applies** says when a change takes effect. **Live** means at once from the overlay. A file edit during play may
not be reloaded. **Restart** means restart Rocksmith, and the overlay marks these with `*`. **Next build** means
after a restart or when a song needs a different instrument or string count. **F9** says whether the overlay has a
control for the key.

<details markdown="1"><summary>Details</summary>

A few switches are read once at startup, for example `[debug] log_redact` and `[window] console_quickedit_off`. They
follow the same rule as the other settings. Only 0 and 1 are valid, and any other value turns the switch off and is
logged. The two exceptions are `log_redact`, where an invalid value keeps your log redacted, and
`console_quickedit_off`, where an invalid value keeps QuickEdit off.

</details>

## Overlay: `[overlay]`

| Key | Default | What it does | Applies | F9 |
|---|---|---|---|---|
| `enabled` | `1` | `0` turns the overlay off completely. | Restart | yes |
| `hotkey` | `F9` | The key that shows or hides the overlay. | Restart | yes |
| `open` | `0` | `1` shows the overlay from the first frame. | Restart | yes |
| `notices` | `1` | When the mod could not start or some features are off, a short message shows once in the main menu. `0` writes it to `rsxr.log` only. | Restart | yes |
| `scale` | `0` | Overlay size. `0` follows the window height (height / 720, limited to 1-3). Otherwise a fixed scale from 0.5 to 4. | Live | yes |

`hotkey` takes F1-F24, INSERT, DELETE, HOME, END, PGUP, PGDN, PAUSE, SCROLL, NUMLOCK, OEM_1 to OEM_8, OEM_PLUS,
OEM_MINUS, OEM_COMMA, OEM_PERIOD, A-Z, 0-9, or a virtual-key code from `0x01` to `0xFE`. RSMods' `VK_` names such
as `VK_F9` work too.

If RSMods 2.0 already uses your key (its settings window uses F9), the overlay takes the first free key of F6, F7,
F8 and F11 for that session and shows it in its title and the log. Your setting stays as it is.

## Color: `[color]`

Colors are `RRGGBB`, with an optional `#`. Invalid text uses the default, and the log says so.

| Key | Default | What it does | Applies | F9 |
|---|---|---|---|---|
| `rsmods_extended_range` | `1` | Uses the RSMods Extended Range low B color if RSMods has `ExtendedRange=on`. | Live | yes |
| `string6_color` | `A0A0A0` | Seventh string, and the low B on five- and six-string bass. Used for gems, sparks, hit/miss text, string line, glow and tuner. | Live | yes |
| `string6_color_cb` | same as `string6_color` | Colorblind mode. If missing or empty, it copies `string6_color` at startup. | Live | yes |
| `string7_color` | `FF66CC` | Eighth string, used for gems, string line, glow and sparks. | Live | yes |
| `string7_color_cb` | `FF66CC` | Colorblind mode. | Live | yes |
| `bass_high_c_b` | `1` | `1` colors a six-string bass's high C like the B string (green by default), `0` like the high e (purple by default). | Live | yes |

With `rsmods_extended_range=1`, the standard color modes use `00C68E` and the custom mode uses RSMods'
`[String Colors] string0_CB`, in both color modes. If you never changed that color in RSMods, its default `C12A2A` is
used. If the RSMods settings are missing or invalid, your own colors stay. Your saved colors are never overwritten.

If the game's color texture has no room for the extra color bands, eighth-string gems are gray. Only with RSMods'
rainbow notes they take the 6th (high e) string's color.

## Tuner: `[tuner]`

| Key | Default | What it does | Applies | F9 |
|---|---|---|---|---|
| `lowrange` | `1` | The seven-string tuner follows the arrangement's lowest note, so Drop A, A Standard and G Standard don't warn. | Live | yes |
| `names` | `1` | Shows names like `B Standard 7Str` in the song list, song pages and tuner, and the string count in the arrangement labels of songs with an extended arrangement, like `Bass (5 str)`. `0` shows stock names and labels. | Restart | yes |
| `name_prefix` | empty | Text before an extended tuning name. `7Str` gives `7Str B Standard`. | Restart | yes |
| `name_suffix` | `7Str` | Text after an extended tuning name. Its first `7` becomes the string count (`8Str`, `5Str`). | Restart | yes |

Both take printable ASCII, at most 31 characters. Invalid text uses the default.

| `name_prefix` | `name_suffix` | 7-string | 8-string | 5-string bass |
|---|---|---|---|---|
| empty | `7Str` (default) | `B Standard 7Str` | `F# Standard 8Str` | `B Standard 5Str` |
| empty | `7-string` | `B Standard 7-string` | `F# Standard 8-string` | `B Standard 5-string` |
| `ERG` | `7` | `ERG B Standard 7` | `ERG F# Standard 8` | `ERG B Standard 5` |
| empty | empty | `B Standard` | `F# Standard 8Str` | `B Standard 5Str` |

A suffix without a `7` keeps the default mark on eight strings and bass (last row).

Tuning names are in English. With `names=1` the tuning filter in Nonstop Play (the instrument tuning slider) also
lists common extended tunings under these names. With `names=0` it has no extended entries, and those songs only
show up under Any Tuning.

## Chords: `[chords]`

| Key | Default | What it does | Applies | F9 |
|---|---|---|---|---|
| `wide_misses` | `2` | Notes you can miss in a seven- or eight-note chord (0-2). Five- and six-note chords allow one, smaller chords none. | Live | yes |
| `diagrams7` | `1` | Chord diagrams with rows for the seventh and eighth strings. Experimental. | Restart | no |

`diagrams7` uses the `chord-diagrams` folder. It was made for the September 2022 build and is not fully tested on Learn &
Play. If a file does not match, you get the stock diagrams.

## Headstock files: `[assets]`

The mod builds its in-line headstock models from your own game the first time it needs them.

| Key | Default | What it does | Applies | F9 |
|---|---|---|---|---|
| `selfbuild` | `1` | Builds missing headstock models into `dir`. Experimental. | Restart | no |
| `headstock7_file` | `rsxr_inline7.nif` | Extra model shown on seven-string guitars, right-handed. | Restart | yes |
| `headstock7_file_lh` | `rsxr_inline7_lh.nif` | Extra model shown on seven-string guitars, left-handed. | Restart | no |
| `headstock8_file` | `rsxr_inline8.nif` | Main eight-peg model, right-handed. | Restart | yes |
| `headstock8_file_lh` | `rsxr_inline8_lh.nif` | Main eight-peg model, left-handed. | Restart | no |
| `headstock7_wood` | `0.6` | Wood brightness from 0.05 to 1 (`1` = as built). Other values use `0.6`. | Restart | yes |
| `dir` | `rsxr\headstock\` | Folder for built and edited models (`<dir>\<stock base><suffix>.nif`), relative to the game folder. | Restart | yes |
| `suffix` | `_7inline` | File-name suffix of edited models. `\`, `/`, `:` or `.` in it gives `_7inline`. | Restart | yes |

The build needs the four `rsxr_headstock*.bin` files next to the DLL
([install guide](INSTALL.md#3-headstock-built-on-first-use)). When the package changes, it also rebuilds the
default models. If a build fails, you keep the earlier models, or the stock headstock if there are none.
`selfbuild=0` turns off all headstock builds.

Model names are relative to `dir`. An empty value, `none`, `off` or `0` turns off the extra seven-string model,
but not the builder. For an eight-peg model it means only `dir` + `suffix` is used, and that hand's guitar
headstock isn't built.

Give your own models other file names so a rebuild doesn't replace them. Never share generated `.nif` files.

## Plain packages: `[psarc]`

| Key | Default | What it does | Applies | F9 |
|---|---|---|---|---|
| `plain` | `1` | Loads plain (unencrypted) PSARC charts with any CDLC enabler. | Restart | no |

You still need a CDLC enabler, but not its plain-PSARC build.

## Window: `[window]`

| Key | Default | What it does | Applies | F9 |
|---|---|---|---|---|
| `console_quickedit_off` | `1` | Turns off QuickEdit in the CDLC enabler's console, so a click there can't freeze the game. | Restart | no |

Edit > Mark in the console menu can still freeze the game. Press Enter in the console to end the selection.

## Fixes: `[fixes]`

| Key | Default | What it does | Applies | F9 |
|---|---|---|---|---|
| `menu_retry` | `1` | Stops a menu from hanging on the white loading screen. | Restart | no |
| `song_load` | `1` | Stops a rare crash while a song loads. | Restart | no |

If another mod already changed the same loading code, the fix for it stays off.

## Neck: `[neck]`

> [!WARNING]
> Advanced settings. Keep the defaults unless you are adjusting the visuals.

| Key | Default | What it does | Applies | F9 |
|---|---|---|---|---|
| `string7_line` | `1` | Shows the extra string line for single notes and chords. | Restart | yes |
| `spacing_bass5` | `0` | Five-string bass spacing on the neck and highway. | Next build | yes |
| `spacing_bass6` | `0` | Six-string bass. | Next build | yes |
| `spacing_guitar7` | `0` | Seven-string guitar. | Next build | yes |
| `spacing_guitar8` | `0` | Eight-string guitar. | Next build | yes |

Spacing `0` is normal. Valid values are 0.1-4, and less than 0.1 counts as `0`. The headstock narrows with the neck.

| Instrument | `0` keeps | As wide as a six-string guitar | As wide as a four-string bass |
|---|---|---|---|
| Seven-string guitar | 1.608 (guitar spacing) | `1.34` | |
| Eight-string guitar | 1.608 (guitar spacing) | `1.15` | |
| Five-string bass | 2.68 (bass spacing) | | `2.01` |
| Six-string bass | 2.68 (bass spacing) | | `1.608` |

Five- and six-string bass have no setting. They turn on when a bass chart in the
[native format](NATIVE-FORMAT.md) has five or six strings, and use `rsxr_bass5*.nif` or `rsxr_bass6*.nif` from the
headstock folder.

## Debug: `[debug]`

> [!WARNING]
> For finding problems only. Leave these at their defaults for normal play.

| Key | Default | What it does | Applies | F9 |
|---|---|---|---|---|
| `log_redact` | `1` | Writes your user name, user folder and PC name to `rsxr.log` as `<user>`, `%USERPROFILE%` and `<pc>`. Never post a log made with `0`. | Restart | no |
| `grid_fail_count` | `0` | Test only. `1` to `9` makes the next that many neck builds of a seven- or eight-string guitar time out after 5 s, as if the neck had failed, so the rebuild at the next song select can be tested. Any other value counts as `0`. | Restart | no |

Developer keys are in [DEVELOPMENT.md](../DEVELOPMENT.md#developer-and-test-settings).

## Removed settings

Version 1.0 removed these keys. An `rsxr.ini` that still has them loads normally, and the log says
`ignored, removed in 1.0` for each one.

- `[neck]` `native_colours`, `native_tuner`, `native_pegset`, `peg7_k`, `peg7_offset`, `native_strings`,
  `string7_draw_fix`, `native_nextgrid`, `native_fretgrid`, `native_pitch`, `native_publish`, `clite`, `string7_v`,
  `fret_extend`, `fret_halflen`, `headstock_peg`, and `eight` (eight strings are always on)
- `[debug]` `string6_as_string0`, `tuner_trace`, `string7_gpu_diag`, `head_stretch`, `head_stretch_mode`,
  `song_end_log`, `head_cull`
- `[assets]` `headstocks`, `headstock7`, `follow_rsmods_headstock` (extended instruments always use the mod's
  headstock, and the log says `is no longer used`)
- `[color]` `ramp_swap`, `allow_inexact`
- `[chords]` `frame_scale`, `frame_axis`, `native_chordloops`
- `[tuner]` `seven_slot`
