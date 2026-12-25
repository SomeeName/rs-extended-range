# RS Extended Range architecture

**How the mod works, which decisions shaped it, and what is known to be open.**

[Contributing](../CONTRIBUTING.md) · [Development](DEVELOPMENT.md) · **Architecture** · [Extension block](architecture/extension-block.md) · [Chart tools](release/CHART-TOOLS.md) · [Releasing](RELEASING.md) · [Agents](../AGENTS.md)

These pages explain how the mod changes the running game. For build, test and tooling, see
[DEVELOPMENT.md](DEVELOPMENT.md). Player documentation is in the [README](../README.md) and
[docs/release](release/README.md).

> [!NOTE]
> **Tags.** **CONFIRMED** means checked against the game's code (address given), an emulator run or
> an in-game test. **HYPOTHESIS** means a plausible reading that has not been verified.
> Results described as "automated test runs" or "automated in-game runs" come from the maintainer's private test
> builds, which are not part of the public tree or the released DLL.

> [!IMPORTANT]
> **Addresses** are for the Steam Rocksmith 2014 Remastered executable of September 2022 (PE checksum
> `0x00B13D7C`, image base `0x400000`, 32-bit, VMProtect-packed on disk, unpacked in memory at run
> time). The Learn & Play build has its own tables with every address at the same preferred base, plus the load
> offset at run time ([Learn & Play](architecture/learn-and-play.md)). Function names such as `Rnd_FretGrid_GetCellPos` are our own labels from reverse
> engineering, not Ubisoft names. The mod ships no Ubisoft data and uses no Ubisoft keys.

Commit hashes in these docs point into the maintainer's private development history. This includes the
commits of the frozen stub fixtures in chapter 14. The fixture files themselves are in the tree. Older notes, job
reports and review logs from the 1.0 work live only in that private history.

## Find a topic

### Start with the model

| Chapter | What it explains |
|---|---|
| [1. What the mod does](architecture/01-what-the-mod-does.md) | From chart data to the built instrument. |
| [2. Patch mechanism](architecture/02-patch-mechanism.md) | Startup checks, sites, hooks and failure handling. |
| [3. String-count model](architecture/03-the-string-count-model.md) | How instrument builds and per-song state agree on the count. |
| [4. Native capacity-eight layouts](architecture/04-native-capacity-8-layouts.md) | The extended arrays used by gameplay features. |

### Gameplay

| Chapter | What it explains |
|---|---|
| [5. Rendering](architecture/05-rendering-the-extra-strings.md) | Lanes, colors, strings, frets and headstocks. |
| [6. Detection and scoring](architecture/06-detection-and-scoring.md) | Expected pitches, low tunings and extended bass. |
| [7. Chords](architecture/07-chords-on-the-extra-strings.md) | Expanded records, matching and rendering. |
| [8. Tuner and tuning names](architecture/08-tuner-and-tuning-names.md) | Tuning order, name resolution and limits. |
| [9. Chord diagrams](architecture/09-chord-diagrams.md) | Extra-string data and in-memory movie patches. |
| [12. Eight strings](architecture/12-eight-strings.md) | The eighth slot, patches and validation. |

### Integration and development

| Chapter | What it explains |
|---|---|
| [10. Plain PSARC loading](architecture/10-plain-psarc-loading.md) | Unencrypted custom packages and enabler coexistence. |
| [Native format](NATIVE-FORMAT.md) | How the mod implements the native chart format: N-string packages, manifests and charts, translated at load. The format itself is specified in [release/NATIVE-FORMAT.md](release/NATIVE-FORMAT.md). |
| [11. Window, input, overlay and logging](architecture/11-window-input-overlay-logging.md) | Window handling, F9 and diagnostics. |
| [13. Known limitations and open risks](architecture/13-known-limitations-and-open-risks.md) | Outstanding checks and release-candidate risks. |
| [14. Mid-hook contract](architecture/14-mid-hook-contract-and-cold-site-conversion.md) | CPU state, callbacks, relocation and conversion tests. |
| [15. Source layout](architecture/15-source-layout.md) | Code layers and how to add a feature. |
| [Embedding in RSMods](PORTING-RSMODS.md) | The mod library, the host interface and what overlaps with RSMods. |

## Menu load retry (`menuload`)

This feature fixes a menu that never finishes loading. The game can lose a menu's movie request during boot and
never ask again. The feature resends that request.

CONFIRMED: the menu load-group update (`0x59DB80`) can wait forever with objectReady (`+0x10`) set and
movieMade (`+0x11`) clear. It happens like this:

1. The movie request (`0xC192A0`, resolved from its setup call) asks the asset locator for the menu's Flash file.
2. While boot is still building the local file index, this lookup fails.
3. The locator discards the request (`0x906C38 -> 0x906C8D`, state `+0x120` zero) and returns false.
4. The caller (`0xC19335`) ignores the result, and nothing asks again.

How the feature handles it:

- It records each request at setup (`0xC167A0`) and reads the locator's answer at `0xC19335` (AL; ESI = movie + 9Ch).
- The index writer's tail (`0x49DF80`, index lock released, `[EBP-38h]` = file name) tells it when a file with the
  requested name is published.
- On the next load-group update, the game thread sends that rejected request once more. Accepted requests are never
  resent.
- If no matching file is seen within 5 s, it resends the rejected request anyway. It does this every 5 s, at most
  6 times, and logs a warning. This loss path has not been observed yet.
- Before each request, it checks the movie vtable, the owner and that the Flash instance is absent.
- Full mid-hooks and a full call-in preserve CPU state without new assembly stubs.

`[fixes] menu_retry=0` disables the feature. Any mismatch at its sites isolates this feature before writes. Another
mod's detour counts as a mismatch. RSMods 2.0's Fast Load soft-lock retry hooks `0xC167A0` and `0x59DB80` for its
own timed retry. It installs once from its main thread, byte-checks both sites and fails closed, and never restores
them (CONFIRMED, RSMods `QualityOfLife.cpp` `RetryFastLoadUponSoftLock`, retained `PatchedSiteGroup`).

The writer checks each site's bytes again inside the patch freeze, right before it writes, so a patch another mod made
between the resolve and the write is never overwritten; that site's feature goes off instead (`RsxrPatchOps::intact`).
The FretGrid sites, written later on the game thread, are all compared before the first of them is written.
When the menu sites are then RSMods' jumps (`startup_foreign.cpp`: the jump's module is `xinput1_3.dll` with an RSMods
version resource), the log says the menu loading retry is handled by RSMods' Fast Load, and the feature gets no
startup notice (`Rsxr_SetFeatureHandledBy`).

## Song load fix (`songload`)

This feature fixes a rare crash of the stock game while a song loads. The crash is at `0x55A0A3`, where the game reads
from a chart that does not exist.

CONFIRMED in the code of both builds. The main thread (`0x568CA0`) creates a load job, requests the chart and then the
song's sound bank. Job +0Ch counts the parts that are not finished. Two callbacks lower it under the manager's lock,
`0x568AE0` for the chart and `0x568E00` for the bank. The one that reaches 0 completes the song and frees the job. The
stock game starts with a count of 1 and adds the bank at `0x568D93`, after the bank request returned. This goes wrong
in two ways if the main thread is held up there:

- The bank finishes before the chart. The song is completed without a chart, which is the crash.
- The chart finishes first and frees the job. The bank callback and the main thread then use freed memory.

Skipping only the missing chart in the bank callback is not enough. The second case stays. If the chart then finishes
after the bank but before the count is raised, the count ends at 0 without a callback seeing it, and the song loads
forever. So the fix counts both parts from the start:

- `SongLoadStart` (`0x568D36`) sets the count to 2 before the chart request. No other thread knows the job yet.
- `SongBankState` (`0x568D71`) and `SongBankResult` (`0x568D8E`) handle a bank that will send no callback, because it is
  already loaded or its request was refused. They call the game's bank callback, which takes the lock and lowers the
  count. The bank manager calls back only for a request it answered with 2 (`0xC4DA50`).
- After an accepted request, `SongBankResult` skips the stock increment. The main thread does not touch the job again.
- `SongBankLast` (`0x568E29`) runs when the bank is the last part. A missing chart now always means that its load
  failed, so the hook goes to the unlock at `0x568E71`. The game crashes here without the fix. The 16-byte job is not
  freed, as in the game's own path for a chart that fails last.
- `SongChartFailed` (`0x568C44`) logs the chart's name each time a chart does not load.

Every callback order is tried on the game code of both builds in `tools/tests/test_songload.py`.

If a chart really does not load, the player sits in the empty venue and has to close the game, see
[Native format](NATIVE-FORMAT.md). If the chart callback never comes, the song loads forever, as in the stock game.

If the chart finishes before the main thread has handled a bank without a callback, the main thread completes the song.
In the stock game the chart callback does that. The completion runs under the same lock on any of these threads. The
chart callback calls `0x559570` before it completes a song and the bank callback does not, also in the stock game.

`[fixes] song_load=0` turns the fix off. The six sites are one group, so a site that is missing or changed by another
mod turns off only this fix. `[debug] song_load_delay_ms` makes the main thread wait at `SongBankResult`, which forces
the bank to finish first. It also works with `song_load=0` and then shows the stock crash.

## Tones

Native tone registration findings and the isolated E..Z resource-preload design are in the
[tone implementation notes](agents/tones-notes.md#native-registration). Full shared-store reader integration waits
until its aliases and lifetime are mapped. Until then, playback keeps the full-object apply path and reads the stock
per-player Tone Plan override properties. The editor's dynamic rows and viewport limit are in the
[demo-first editor notes](agents/tones-notes.md#demo-first-editor-implementation).
