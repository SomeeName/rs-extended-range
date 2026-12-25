# Learn & Play

**How one `dinput8.dll` supports both Steam builds of Rocksmith 2014 Remastered.**

[Architecture](../ARCHITECTURE.md) · [Patch mechanism](02-patch-mechanism.md) · [Development](../DEVELOPMENT.md) · **Learn & Play**

Steam ships two builds of the game. Learn & Play moves most functions and loads at a random base address. This
page explains how the mod finds the build, maps its sites and addresses, and keeps RS ASIO working there.

## The two builds

| | September 2022 | Learn & Play (December 2024) |
|---|---|---|
| PE checksum | `0x00B13D7C` | `0x0176EC34` |
| Image base | fixed `0x400000` | ASLR: preferred `0x400000`, a different base at every start |
| Code | | Mostly the same functions, moved. Some of them changed. |

Steam installs both into the same `Rocksmith2014` folder, so a player has one or the other.

CONFIRMED (when the port was made, with 688 sites): 683 of them matched in Learn & Play with the same bytes, once
image addresses and branch fields are masked. The other five needed help. Examples (all CONFIRMED in the two unpacked images):

- **Guitar profile setup (GKC, GKB).** Learn & Play calls the setup function directly where September
  2022 uses `call edi`. The `mov bl, [esp+1Ah]` after the bass branch is gone. The patched bytes are the
  same, so the sites only needed a shorter pattern. The GKB resume address is the end of the patched bytes in
  both builds.
- **`Play_Tuning_ApplyToDetection` (TS8PA, TS8PZ).** Learn & Play passes the profile in ECX instead of on
  the stack. The entry and exit bytes the hooks use are the same.

## How the mod handles it

| Part | How it works |
|---|---|
| Detection | `startup.cpp` (`FindGameText`) reads the PE checksum. `RsxrBuild_Set` stores the build and the load offset (load base minus `0x400000`, so 0 for September 2022). Any other checksum patches nothing. |
| Sites | `sites_lp.json` is a second site table with the same rows in the same order. Its patterns come from the Learn & Play image. Every image address in its expect and write bytes is stored at the preferred base and listed in `relocs`. The resolver adds the load offset to those fields (`Rsxr_ApplyRelocs`). A site without a Learn & Play row gets an empty pattern. It does not resolve, and its feature group stays off (unit isolation). |
| Addresses in the source | The source keeps writing September 2022 addresses. `Rsxr_GameVA(va)` turns one into the running build's address through `addrmap_lp.json` plus the load offset. |
| Function copies | `RsxrFn_Build`, `fncopy_lp.json`. Each entry holds the Learn & Play address, a hash of the live bytes with image addresses at the preferred base, the edit bytes that differ and the branch targets. On Learn & Play a copy without an entry refuses to build. |
| Rewritten-code copies | Tuner session copies and publish pitch readers (`RsxrCode_Stock`, `RsxrCode_Assemble`, `code_lp.json`). Details below. |

### Addresses in the source

- `RsxrVA` maps constants (`constexpr RsxrVA kX{0x...}`).
- `RSXR_GAME_VAR` maps addresses that inline asm reads (`mov eax, dword ptr g_x`). Those variables sit in
  their own section (`.rsxrgv`) and are constant-initialised. They hold the September 2022 address until
  `RsxrBuild_Set` rewrites them.

### Rewritten-code copies

The headers keep no stock code, only pieces. Each piece is a range of the stock function or of bytes we wrote
(`tools/rsxrlib/codecopy.py`).

At startup the DLL checks the live stock function against its hash. On Learn & Play the hash uses the image
addresses at the preferred base. Then it builds the copy from the live function.

The overlay holds the same as for function copies, plus every image address in the built copy. Import slots
are matched by DLL and function name, because the import table moved.

## RS ASIO

### The problem

CONFIRMED in the running Learn & Play game: VMProtect replaces the first 5 bytes of
`ntdll!NtProtectVirtualMemory` (`mov eax, 50h`) with a jump to its own guard. The jump is `e9`, then
`jmp [..]` to `0x01E76E60` inside the exe at base `0x00EE0000`.

The guard refuses the protection changes RS ASIO makes in its DllMain. What happens then:

- RS ASIO 0.7.5 logs "Failed to change memory protection" for each of its five patches.
- The game gets no ASIO input and shows "cable removed".
- The sound drops out.

RS ASIO tries to avoid the hook by copying the function from `ntdll.dll` on disk. But it opens the file
without `FILE_SHARE_READ`. That open fails with error 32 on Windows 11, because every process that has
`ntdll.dll` loaded counts as holding it open.

### The fix

RSXR changes protection with the syscall itself (`Rsxr_Protect`), so the hook does not affect it.

For RS ASIO, `dinput8.dll` registers a DLL-load notification in DllMain on Learn & Play
(`platform/ntprotect_unhook.cpp`). It is a static import, so it loads before RS ASIO. When `RS_ASIO.dll`
loads, before its DllMain runs, RSXR writes the original `mov eax, <syscall number>` back in one 8-byte
exchange.

CONFIRMED: after that, all five RS ASIO patches succeed, and `rsxr.log` shows
`rs asio: removed VMProtect's jump`.

## Generating the tables

They need your own memory snapshot of the Learn & Play build, analysed like the September 2022 one (`lp/` next to
`original/`, see `tools/rsxrlib/game_files.py`).

```powershell
uv run python tools\gen_lp_sites.py      # sites_lp.json
uv run python tools\lp_addrmap.py --emit # addrmap_lp.json
uv run python tools\gen_lp_fncopy.py     # fncopy_lp.json
uv run python tools\gen_lp_code.py       # code_lp.json
```

`build.ps1` turns them into headers (`gen_sites.py`, `gen_addrmap.py`).

`tools/tests/test_lp_tables.py` does three things:

- regenerates all four tables and fails when a committed table is out of date or anything is missing
- checks every Learn & Play site against the Learn & Play image
- is skipped without the images

So a change to `sites.json`, to an address in the source or to a generated copy is checked against both
builds without starting Learn & Play.

The site placer maps each site in three tries: through its pattern, then through the site itself, and last
through the site's own instructions only. A placement whose shift disagrees with both neighbouring sites is
retried at a neighbour's shift. This caught TS8PZ, which first matched the exit of a different function.

## What is not verified yet

- CONFIRMED in the game (1.0.0-beta.7, 3 December 2026, test input): seven- and eight-string guitar, five- and
  six-string bass, the edited headstocks, the tuner, 26 tone slots (also with Riff Repeater and two players) and the
  change back to six strings for Session Mode and the tuner menu. The log shows no faults. The release DLL also ran a
  seven-string song there (tuner, highway, no faults).
- The smoke test step `menutuner` fails on Learn & Play, because it expects the September 2022 address `745E46` in the
  log. The game logs the mapped address `7468D6` (plus the load offset), and the tuner shows six pegs.
- CONFIRMED: the chord-diagram recipe for `CommonLib.gfx` matches. HYPOTHESIS: the ones for `contentpanel.gfx` and
  `ge_game.gfx` match too. Those movies were not opened in the test. If one doesn't match, the mod leaves it unchanged.
- Not tested on Learn & Play: the F9 overlay with a mouse, the RSMods variants, Guitarcade games and lessons.
