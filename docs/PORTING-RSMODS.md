# Embedding RS Extended Range in RSMods

[Development](DEVELOPMENT.md) · [Architecture](ARCHITECTURE.md) · [Source layout](architecture/15-source-layout.md)

RS Extended Range (RSXR) normally ships as its own `dinput8.dll`. The mod itself is a static library, so
another DLL that is loaded into Rocksmith 2014 can host it instead. This page explains how RSMods
(`xinput1_3.dll`) could do that, where the two mods overlap, and what must not run twice.

## The build

`rsxr_core.vcxproj` builds `obj\lib\Release\rsxr_core.lib`. It holds every feature, the platform layer, the D3D
device hooks, the F9 overlay, the startup worker and the host interface.

`rsxr.vcxproj` builds `dinput8.dll` from a thin shell around it. The shell has three files:

| File | Job |
|---|---|
| `src/dllmain.cpp` | Calls the host interface. |
| `src/proxy.cpp` | Forwards the DirectInput exports to the system DLL. |
| `src/proxy.def` | Lists those exports. |

The host interface is `include/rsxr_api.h`. It is plain C:

| Function | What it does |
|---|---|
| `RsxrApi_Init(&cfg)` | Opens the log, installs the window hooks, starts the console thread and the startup worker. Call it once from `DllMain(DLL_PROCESS_ATTACH)`. |
| `RsxrApi_OnDirectInput8(di8)` | Optional. Wraps the game's DirectInput object so the overlay can take mouse and keyboard input. |
| `RsxrApi_Shutdown()` | Detaches the log sink. The patches stay in place until the game exits. |
| `RsxrApi_ApiVersion()`, `RsxrApi_Version()` | The interface version and the RSXR release. |

`RsxrHostConfig` takes the host module, the folder for `rsxr.log`, the path of the settings file and an optional
log callback. Set `size` to `sizeof(RsxrHostConfig)`. Every other field may be left zero. Then RSXR uses the folder of the host DLL and `rsxr.ini` in it. That is
the game folder in both cases.

## How to embed it in RSMods

1. Build `rsxr_core.vcxproj` (Release, Win32, toolset v145) or add it to `RSMods.sln`.
2. Link the library into `xinput1_3.dll` with `/WHOLEARCHIVE:rsxr_core.lib`. Without that flag the linker drops
   the hook objects that nothing references by name, and those hooks would then be missing.
3. Keep `/SAFESEH:NO`, which RSMods already uses in Release. The library is built with `/MT`, like RSMods'
   Release build. A Debug build of RSMods (`/MTd`) cannot link it.
4. Add the `include` folder to the include path and call the interface from RSMods' `DllMain`:

```cpp
#include "rsxr_api.h"

case DLL_PROCESS_ATTACH:
    SetupLogging();
    DisableThreadLibraryCalls(hModule);
    // ... pin, Proxy::Init() as today ...
    {
        RsxrHostConfig cfg = {};
        cfg.size = sizeof cfg;
        cfg.module = hModule;
        RsxrApi_Init(&cfg);  // before Initialize(): the window hooks must be in place before the game window
    }
    Initialize();
    return TRUE;
case DLL_PROCESS_DETACH:
    RsxrApi_Shutdown();
```

### What happens at startup

RSXR starts its own threads. Its startup worker waits until `d3d9.dll` is loaded, which tells it that VMProtect
has unpacked the game code. It then checks the game build, resolves its sites and patches the game. RSMods'
threads do not need to wait for it, and it does not need to wait for them.

### Other details

- **Overlay input.** RSMods does not see `DirectInput8Create`. If it wants the overlay input mask, it can hook
  that function and pass the result to `RsxrApi_OnDirectInput8`. Without it RSXR works, but clicks in RSXR's F9
  overlay also reach the game.
- **Settings.** They stay in `rsxr.ini`. RSMods can pass another path in `cfg.ini_path`, for example to keep both
  files in one folder. RSXR looks for its data files (`rsxr_headstock*.bin`, `chord-diagrams\`) next to that file.
- **Exports.** The library exports about 650 symbols (`__declspec(dllexport)` on hook stubs and data). RSXR's
  emulator tests use them, and they do no harm in `xinput1_3.dll`.
- **Image base.** `dinput8.dll` is linked at the fixed base `0x5E000000` only so that its log lines and tests
  show the same addresses. RSXR does not need that base.

## Open issue: two copies of Dear ImGui

Both mods vendor Dear ImGui. RSXR uses v1.92.9b with its own config (`src/overlay/imconfig_rsxr.h`). RSMods has
its own copy in `DLL/Lib/ImGUI`.

Linked into one DLL, the two copies define the same symbols. Each mod also creates its own ImGui context and
assumes it owns the current context on the render thread. This has to be settled before a combined build links.
The options:

- Build RSXR's overlay against RSMods' ImGui. This needs the same ImGui version and config in both, and every
  RSXR overlay call must set its own context first.
- Leave RSXR's F9 overlay out of the combined build. RSMods would then need its own way to show RSXR's settings.
- Keep RSXR in its own DLL. The two mods already run side by side today.

## Where the two mods overlap

RSXR was written to run next to RSMods, so it already avoids most conflicts. These are the places where they meet.

| Area | RSMods | RSXR |
|---|---|---|
| Extended Range colors | `ExtendedRange` and the string colors in `RSMods.ini` write the game's color manager. | Keeps the stock six-column tables at `+0x350` that RSMods writes, and appends its own eight-column tables. With `[color] rsmods_extended_range=1` it takes the seventh string's color from `RSMods.ini` (`features/colours/rsmods.cpp`): `string0_CB` for the string, and with RSMods 2.0's `SeparateNoteColors=on` and `SeparateNoteColorsMode=2` (custom) `note0_CB` for its note gems (the V6 band of the ramps). The other note color modes keep the string color on the gems. The eighth string has no RSMods color. See [Rendering](architecture/05-rendering-the-extra-strings.md#rsmods-color-compatibility). |
| Headstock | Remove Headstock hides the headstock. | RSMods only knows the stock headstocks, so the mod hides its own headstock and pegs at the same times: always with `RemoveHeadstockWhen = startup`, outside the tuner with `song`. RSMods.ini is read again when it changes (`RsxrAsset_RsmodsNow` in `features/headstock/assetload_config.cpp`, `HideForRsmods` in `assetload_head.cpp`). |
| D3D hooks | Reads the d3d9 function addresses from the vtable of a dummy device and inline-hooks the function bodies, among them `EndScene` and `Reset`. Skips its menu when `EndScene` is called from outside the game exe. | Hooks the device vtable slots for `Present` (17), `Reset` (16) and the texture binds, never `EndScene` (`d3d/present.h`, `d3d/swap_hook.cpp`). It draws its overlay in its own `BeginScene`/`EndScene` pair before `Present`. |
| Window procedure | Subclasses the game window with `SetWindowLongPtr`. | Hooks window creation and the F9 overlay's input (`features/window`, `overlay/capture.h`). |
| Note ramps | Captures and replaces note color textures. | Paints the extra strings' bands into RSMods' ramps in place at their first bind (`d3d/swap_foreign.cpp`). RSMods' textures stay bound and nothing is swapped. |
| Game functions | Detours some function prologues (for example `0x7E4870`, `0xC167A0`, `0x59DB80`). | Places its own patches after those prologues, or isolates the feature when it finds another mod's detour at a site. |

RSXR finds RSMods by reading the version resource of `xinput1_3.dll` in the game folder. It reads `RSMods.ini`
next to the game exe. Both still work when RSXR lives inside `xinput1_3.dll`.

## The hooking approach

RSXR does not use fixed addresses for its patches. Every patch site is a byte pattern in `sites.json` (and
`sites_lp.json` for Learn & Play). At startup the worker does this for each site:

1. Find the pattern in the unpacked `.text` section.
2. Check that the bytes are still stock.
3. Only then write the patch.

A site that is not found or not stock turns off its feature (its failure group) and nothing else. This is also
why RSXR tolerates RSMods' detours.

Most hooks are C++ mid-hooks (`platform/midhook.h`). A mid-hook copies the replaced instructions to a trampoline
and calls a C++ callback with the saved registers. Some older hooks are naked `__asm` stubs.

For Learn & Play the game code sits at other addresses, and `addrmap_lp.json`, `code_lp.json` and
`fncopy_lp.json` translate them. See [Patch mechanism](architecture/02-patch-mechanism.md) and the
[mid-hook contract](architecture/14-mid-hook-contract-and-cold-site-conversion.md).

## What must not happen twice

When the combined DLL runs, RSXR must not also run as `dinput8.dll`.

- Remove RSXR's `dinput8.dll` from the game folder. Two copies would patch every site twice. The second copy
  would find the first copy's jumps, treat them as foreign and turn off most of its features. Both would still
  start their own threads, overlays and logs.
- Call `RsxrApi_Init` once. A second call returns 0 and does nothing.
- Do not let RSMods also start RSXR's features by other means, for example by applying its own Extended Range
  color writes to the seventh and eighth string. RSXR owns the strings after the sixth.
- Keep only one ImGui context per overlay, as described above.

The plain PSARC loader in RSXR coexists with the CDLC enabler (`D3DX9_42.dll`). RSMods does not load packages,
so nothing changes there.

## Reading the installed version

A settings program that runs outside the game should not load `dinput8.dll` to call `RsxrApi_Version()`.
Loading it starts RSXR. Read the DLL's version resource instead, for example with
`FileVersionInfo.GetVersionInfo` in .NET.

- `ProductVersion` is the full release name (`1.0.0-beta.8`).
- The numeric file version holds only major, minor and patch.

So compare `ProductVersion` to tell pre-releases apart.
