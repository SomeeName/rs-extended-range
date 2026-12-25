# Preparing a release

**How the maintainer prepares and publishes an RS Extended Range release.**

[Contributing](../CONTRIBUTING.md) · [Development](DEVELOPMENT.md) · [Architecture](ARCHITECTURE.md) · [Extension block](architecture/extension-block.md) · [Chart tools](release/CHART-TOOLS.md) · **Releasing** · [Agents](../AGENTS.md)

> [!IMPORTANT]
> The static preparation on this page does not prove that the release is ready in the game. Before you
> publish, complete the maintainer's release acceptance process separately. Its manual in-game part is the
> [test checklist](TEST-CHECKLIST.md).

## Contents

- [Release workflow](#release-workflow)
- [Where the release files come from](#where-the-release-files-come-from)
- [Before you start](#before-you-start)
- [Dry run](#dry-run)
- [Gates](#gates)
- [Outputs](#outputs)
- [CI mode](#ci-mode)
- [The converter's bootloader](#the-converters-bootloader)
- [Publishing explicitly](#publishing-explicitly)

## Release workflow

GitHub builds the release files, not the maintainer's PC. `.github/workflows/release.yml` runs on the public
repository when a tag `v<version>` is pushed there:

1. It builds and tests on a Windows runner with `scripts\release.ps1 -Version <version> -CI` (see
   [CI mode](#ci-mode)). This writes the zip, the symbols zip, `SHA256SUMS.txt` and the release notes.
2. It attests the build provenance of the zip, the symbols zip and `bin/Release/dinput8.dll` (`actions/attest-build-provenance`).
   Players can check a download with `gh attestation verify` ([INSTALL.md](release/INSTALL.md#check-your-download)).
3. It creates a **draft** release `v<version>` with the zip, the symbols zip and `SHA256SUMS.txt`, and the changelog section as its
   text.

The steps for a release:

1. Run the gates once, on the release commit in the private repository: the full local dry run
   (`scripts\release.ps1 -Version <version> -DryRun`, see [Gates](#gates)), which includes `tools\sitecheck.py`
   with your own game executable. CI has no game executable, so this is the only run of that gate.
2. Update the public repository with the release commit (pull request `update/v<version>`, rebase merge). The
   public copy is gated by GitHub's checks only (`ci.yml` on the pull request, the `release` workflow on the tag).
   There is no second local run.
3. Tag that commit on the public repository and push the tag:

    ```powershell
    git tag -a v1.0.0-beta.10 -m "RS Extended Range 1.0.0-beta.10"
    git push origin v1.0.0-beta.10
    ```

4. Wait for the `release` workflow. Check the draft release, its files and the attestation (`gh attestation verify
   <zip> -R SomeeName/rs-extended-range`).
5. Do the in-game release acceptance (the [test checklist](TEST-CHECKLIST.md)) with the files from the draft, not
   with a local build. The release must be the tested build. Fetch the draft's zip, or the workflow artifact, and
   install its DLL:

    ```powershell
    # from the draft release (gh can download draft assets when you are signed in as the maintainer)
    gh release download v1.0.0-beta.10 -R SomeeName/rs-extended-range -p "rsxr-*.zip" -p SHA256SUMS.txt -D dist\draft
    # or from the workflow run's artifact
    gh run download <run id> -R SomeeName/rs-extended-range -n rsxr-1.0.0-beta.10 -D dist\draft
    Move-Item dist\draft\dist\* dist\draft  # the artifact keeps its own dist folder
    Expand-Archive dist\draft\rsxr-1.0.0-beta.10.zip dist\draft\zip
    # install the DLL into the game folder, for example with the maintainer's game script
    uv run python scripts\rsgame.py use dist\draft\zip\bin\Release\dinput8.dll
    ```

   Check the zip's hash against `SHA256SUMS.txt` first. If the acceptance finds a problem, delete the draft and the
   tag, fix it in the private repository and start again.
6. Publish the draft by hand.

A manual run (**Actions > release > Run workflow**) with a version is a dry run. It builds the same files and keeps
them as a workflow artifact, but creates no attestation and no release. With **draft_release** set, it also attests
and drafts a release at the commit it built. On the private repository the attestation is skipped (artifact
attestations need a public repository on this plan), and a pushed tag builds nothing.

The workflow needs no secrets. Its actions are pinned to commit hashes. The build job can only read the
repository. Only the release job may write releases and attestations (`contents: write`, `id-token: write`,
`attestations: write`).

## Where the release files come from

Every input is in the repository. Nothing reads the game folder or other game files.

| File in the zip | Source |
|---|---|
| `bin/Release/dinput8.dll` | Built from `src/` by `build.ps1 -Public`. |
| `bin/Release/rsxr_headstock*.bin`, `rsxr_headstock.LICENSE.md` | Committed in `data/headstock/` and copied by `build.ps1`. The maintainer generates them offline with `tools/gen_headstock.py` from their own extracted assets. They hold our geometry, our procedural textures and copy instructions, but no run of 16 or more bytes from the game's templates (`audit*.json`). The game's model data is added on the player's PC from their own game files. |
| `bin/Release/chord-diagrams/*.rsxrda`, `LICENSE`, `README.md` | Committed in `data/chord-diagrams/`. Generated offline with `tools/diagram_patch.py`. They hold rebuild steps and hashes, not movies or game bytecode. |
| `bin/Release/rsxr.ini` | Generated by `scripts\package.ps1` from the settings tables in `src/`. |
| `tools/rsxr-convert.exe` | Built by `scripts\package.ps1` from `tools/rsxr_convert.py` with a pinned PyInstaller, whose bootloader is compiled from source (see [The converter's bootloader](#the-converters-bootloader)). |
| `docs/release/*.md`, `docs/release/img/*` | Copied from `docs/release/`. Links to other docs point to the docs site. |

To change the headstock or chord-diagram data, regenerate it locally and commit it with its audit files. CI only
packages what is committed.

## Before you start

| Requirement | Notes |
|---|---|
| Tools | The build tools from [DEVELOPMENT.md](DEVELOPMENT.md#build-and-test), plus Git. The Python dependencies come from `pyproject.toml`. |
| Clean checkout | Commit the release changes and the changelog first. Untracked files also make the checkout dirty. Ignored build outputs and `dist/` are allowed. |
| Changelog | `-Version` must match a `##` heading in [CHANGELOG.md](release/CHANGELOG.md) exactly, for example `1.0.0-beta.4`. Bracketed headings and a ` - date` suffix are also accepted. Missing, duplicate or empty sections fail before building. |
| Tag | The tag is `v<version>`. An existing local tag fails before building. If the checkout may be missing remote tags, fetch the tags first. |

## Dry run

A local dry run builds the same files on your PC. Use it to check a release before you tag it.

```powershell
.\scripts\release.ps1 -Version 1.0.0-beta.4 -DryRun
```

- Omitting `-DryRun` has the same effect.
- A dry run runs all static gates and writes the artifacts.
- It never tags, pushes, publishes, launches the game or accesses the game folder.
- It does not need `gh`. It needs network access, because `package.ps1` fetches the PyInstaller source on every run.

> [!TIP]
> On Windows, Unicorn's handled first-chance exceptions can flood pytest's faulthandler output. If that
> happens, turn off only that reporting, as `tools/tests/emu_harness.py` describes. All tests still
> run:
>
> ```powershell
> $env:PYTEST_ADDOPTS = '-p no:faulthandler'
> .\scripts\release.ps1 -Version 1.0.0-beta.4 -DryRun
> ```

## Gates

The script runs these in order and stops at the first failure:

1. `build.ps1`, including the C++ unit tests, with `/p:PostBuildEventUseInBuild=false` and
   `/p:PlatformToolset=v145`.
2. `uv run pytest tools\tests -q`.
3. `uv run python tools\sitecheck.py`. It needs a local analysis copy of your own game executable (see
   [DEVELOPMENT.md](DEVELOPMENT.md#build-and-test)).
4. `uv run python tools\check_exports.py bin\Release\dinput8.dll`.
5. `scripts\package.ps1`. It builds again, refuses game/Ubisoft files and checks the archive against an
   allowlist.

> [!WARNING]
> Do not bypass the package script's refusal and allowlist checks.

## Outputs

All outputs are ignored by Git:

| File | Contents |
|---|---|
| `dist/rsxr-<version>.zip` | The release zip. `scripts\package.ps1` writes it as `rsxr-<commit>.zip`, and the release script renames it to the version. |
| `dist/rsxr-<version>-symbols.zip` | `dinput8.pdb` and a copy of `dinput8.dll` of the same build, for crash reports ([Crash symbols](#crash-symbols)). A separate release asset, not part of the player zip. |
| `dist/SHA256SUMS.txt` | SHA-256 hashes for the zip, the symbols zip and the built DLL. The zip entry is its file name. The DLL entry is `bin/Release/dinput8.dll`, its path inside the zip, so it checks against the extracted zip. |
| `dist/release-notes-<version>.md` | Only the requested changelog section, without its version heading. Links are absolute for the version tag and wrapped lines are joined. |

At the end, the script prints the exact PowerShell commands for publishing. Review them and the artifacts.

- Both commands pin the current full commit hash.
- The GitHub command uses the extracted notes as the release body.
- It attaches the zip, the symbols zip and the checksums.

## Crash symbols

Every release comes with `rsxr-<version>-symbols.zip`. It holds `dinput8.pdb` and the `dinput8.dll` that was built
with it. The public build links with `/DEBUG` and `/PDBALTPATH:%_PDB%` (`rsxr.vcxproj`), so the DLL names its PDB as
plain `dinput8.pdb`, not as a path on the build machine. `package.ps1` checks that. The PDB is for the maintainer and
contributors, not for players. `rsxr-convert.exe` (PyInstaller) has no useful symbols and is not in it.

The mod has no crash handler of its own, so a game crash leaves no module and offset in `rsxr.log`. What the log can
show:

- `hook fault: callback dinput8+0012AB failed with exception ...`: a hook of ours faulted and was skipped. The number
  after `dinput8+` is the offset (RVA) inside `dinput8.dll`. This is always logged.
- With `[debug] veh_log=1`, `veh: thread ... code ... at <address>` lines for the first exceptions, and a line of return
  addresses. Addresses inside the game are absolute and addresses in the mod are offsets in the module. The `at` address
  is absolute: in `dinput8.dll` it is the fixed image base `0x5E000000` plus the offset, and `llvm-symbolizer` takes it
  without `--relative-address`.
- A real crash is only in the Windows crash dump (`%LOCALAPPDATA%\CrashDumps` when the player turned on WER LocalDumps,
  or the Reliability Monitor entry) with the faulting module and offset.

To resolve an offset, unzip the symbols zip of the player's version and use one of these:

```powershell
# llvm-symbolizer (from LLVM): the offset from the log is the RVA, which --relative-address takes as it is
llvm-symbolizer --obj=dinput8.dll --relative-address 0x0012AB

# WinDbg or cdb on a minidump: put dinput8.pdb and dinput8.dll in one folder
cdb -z crash.dmp -y C:\symbols\rsxr-1.0.0-beta.10 -c ".reload /f dinput8.dll; ln dinput8+0x12AB; q"
```

The DLL and the PDB must be the same build: check with `llvm-pdbutil dump -summary dinput8.pdb` (its GUID and age) against
`llvm-readobj --coff-debug-directory dinput8.dll`. A DLL from another build, including a local one, does not match.
The PDB lists the source paths of the machine that built it, so keep it to developers and attach it only to trusted
bug reports. Only the `llvm-symbolizer` command was tried on this build. The `cdb` command was not.

## CI mode

```powershell
.\scripts\release.ps1 -Version 1.0.0-beta.10 -CI
```

`-CI` is the dry run the release workflow uses on a machine without the game:

- `build.ps1` and `package.ps1` build with `-Toolset auto -SkipAnalysis`. The `/analyze` baseline needs the
  maintainer's MSVC version, as in `ci.yml`. The runner's toolset can differ from the maintainer's v145, so the
  released DLL is not byte-identical to a local build. That is fine: the draft's DLL is the one that gets the
  in-game acceptance (step 5 of the [release workflow](#release-workflow)).
- The tests that need game files skip, as with `scripts\pytest_nogame.ps1`.
- `sitecheck.py` is skipped. Run it locally before tagging.
- An existing tag `v<version>` is accepted if it points at the checked-out commit.

It can't be combined with `-Publish`.

## The converter's bootloader

PyInstaller puts a small prebuilt program, the bootloader, in front of the Python code. The same prebuilt bootloader
is in many unrelated programs, some of them malware, so a few antivirus engines flag every program that contains it.
`scripts\package.ps1` therefore installs the pinned PyInstaller from its source package with
`PYINSTALLER_COMPILE_BOOTLOADER=1` and `--no-cache`, which compiles the bootloader with the installed MSVC on every
build (about 20 seconds), locally and in CI. It needs the same Visual Studio Build Tools as the DLL. The bootloader
is compiled as a 64-bit program because uv's Python is 64-bit.

## Publishing explicitly

The release workflow replaces this step. It stays as a fallback if GitHub Actions is not available. Don't use it while
Actions runs. The tag it creates starts the workflow, whose last job then fails because the release already exists.

```powershell
.\scripts\release.ps1 -Version 1.0.0-beta.4 -Publish
```

You can't combine `-Publish` and `-DryRun`. Publishing does these steps:

1. Reruns the preparation.
2. Checks that the tag is absent on `origin`. It fails if the remote can't be checked.
3. Checks `gh` authentication.
4. Creates a local annotated tag.
5. Runs `gh release create`. GitHub creates the remote tag at the specified commit. There is no `git push` step,
   and no branch is pushed.

Before you publish:

- The commit must already exist on GitHub.
- `origin` and `gh` must refer to the intended repository.

If something fails:

- If GitHub publication fails after tagging, the script deletes the local tag again. Inspect the failure and the
  local/remote state before retrying.
- The script refuses existing tags and does not overwrite an existing release.

### The public tree

The public repository gets one commit per release. Its tree has every tracked file of the private repository. The
maintainer's private-only files are left out: internal plans, handover notes and the tooling that lists them.

### Pull requests on the public repository

Outside contributors open pull requests on the public repository, and accepted ones are merged there. The release
commit replaces the public tree with the private one. So a merged change that is not in the private repository
would be undone by the next release.

1. Bring each merged change over. `git apply` its diff on a private branch, and keep the contributor as the commit
   author.
2. Before every release, check a clone of the public repository:

    ```powershell
    uv run python tools\public_merged.py <public clone>
    ```

The tool lists the public commits since the last "Update to v..." commit as `present`, `missing` or `unclear`.
`unclear` means the commit was changed again since. Compare those by hand. The tool fails unless all are present.
