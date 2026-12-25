<#
Prepare a release using static gates only. Default: -DryRun (no tag or publication).
  .\scripts\release.ps1 -Version 1.0 -DryRun
  .\scripts\release.ps1 -Version 1.0 -Publish
  .\scripts\release.ps1 -Version 1.0 -CI        the release workflow (.github/workflows/release.yml): no game files
Version must match a level-two heading in docs/release/CHANGELOG.md exactly.
-CI is a dry run for a build machine without the game: the build uses -Toolset auto and skips the /analyze gate (its
baseline needs the maintainer's MSVC), the game-file tests skip, sitecheck.py is left out, and an existing tag v<version>
is accepted when it points at the checked-out commit (a tag push starts the workflow).
#>
[CmdletBinding(DefaultParameterSetName = 'DryRun')]
param(
    [Parameter(Mandatory = $true)]
    [ValidatePattern('^(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)(\.(0|[1-9][0-9]*))?(-[0-9A-Za-z]+([.-][0-9A-Za-z]+)*)?$')]
    [string]$Version,
    [Parameter(ParameterSetName = 'DryRun')]
    [switch]$DryRun,
    [Parameter(ParameterSetName = 'DryRun')]
    [switch]$CI,
    [Parameter(Mandatory = $true, ParameterSetName = 'Publish')]
    [switch]$Publish
)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\common.ps1"
$root = Split-Path -Parent $PSScriptRoot
$tag = "v$Version"

function Assert-Clean {
    $status = @(git status --porcelain --untracked-files=all)
    if ($LASTEXITCODE -ne 0) { throw 'git status failed' }
    if ($status.Count) { throw 'Working tree must be clean, including untracked files. Commit or stash changes first.' }
}

function Quote-Argument([string]$Value) {
    "'" + $Value.Replace("'", "''") + "'"
}

# The changelog section as text for the release page, which keeps line breaks and has no folder for relative links.
# Wrapped lines are joined and relative links (from docs/release/) point to the files of the version's tag.
function ConvertTo-ReleaseNotes([string]$Text) {
    $out = [Collections.Generic.List[string]]::new()
    $fence = $false
    $open = $false  # the last line of $out is text that the next line can continue
    foreach ($line in ($Text -split '\r?\n')) {
        $isFence = $line -match '^\s*(```|~~~)'
        if ($fence -or $isFence) {
            $out.Add($line)
            if ($isFence) { $fence = -not $fence }
            $open = $false
            continue
        }
        $starts = $line -match '^\s*([-*+]\s|\d+[.)]\s|#{1,6}\s|>|\||$)'
        if ($open -and -not $starts) {
            $out[$out.Count - 1] = $out[$out.Count - 1].TrimEnd() + ' ' + $line.Trim()
        } else {
            $out.Add($line)
        }
        $open = $line -notmatch '^\s*(#{1,6}\s|>|\||$)'
    }
    $base = [Uri]"https://github.com/SomeeName/rs-extended-range/blob/$tag/docs/release/CHANGELOG.md"
    # A code span matches first, so a link in it stays as it is. An address with a scheme is absolute already.
    $link = '`[^`]*`|(?<=\]\()(?![A-Za-z][A-Za-z0-9+.-]*:)[^)\s]+'
    $fence = $false
    $lines = foreach ($line in $out) {
        $isFence = $line -match '^\s*(```|~~~)'
        if ($isFence) { $fence = -not $fence }
        if ($fence -or $isFence) { $line; continue }
        [regex]::Replace($line, $link, [Text.RegularExpressions.MatchEvaluator]{
            param($m)
            if ($m.Value.StartsWith('`')) { $m.Value } else { [Uri]::new($base, $m.Value).AbsoluteUri }
        })
    }
    ($lines -join "`n").Trim() + "`n"
}

Push-Location $root
try {
    Assert-Clean
    $commit = git rev-parse HEAD
    if ($LASTEXITCODE -ne 0) { throw 'git rev-parse failed' }
    $short = git rev-parse --short HEAD
    if ($LASTEXITCODE -ne 0) { throw 'git rev-parse failed' }
    $existing = @(git tag --list $tag)
    if ($LASTEXITCODE -ne 0) { throw 'git tag --list failed' }
    if ($existing.Count) {
        if (-not $CI) { throw "Tag $tag already exists locally." }
        $tagged = git rev-list -n 1 $tag
        if ($LASTEXITCODE -ne 0) { throw 'git rev-list failed' }
        if ($tagged -ne $commit) { throw "Tag $tag already exists and points at $tagged, not at $commit." }
    }

    # Extract before building so an unknown/empty/duplicate version fails early.
    $changelog = Get-Content -Raw -Encoding UTF8 -LiteralPath (Join-Path $root 'docs\release\CHANGELOG.md')
    $heading = '(?m)^##[ \t]+\[?' + [regex]::Escape($Version) + '\]?(?:[ \t]+-[ \t]+[^\r\n]+)?[ \t]*\r?$'
    $sections = [regex]::Matches($changelog, $heading)
    if ($sections.Count -ne 1) { throw "Expected exactly one changelog section for $Version." }
    $section = $sections[0]
    $tail = $changelog.Substring($section.Index + $section.Length)
    $next = [regex]::Match($tail, '(?m)^##[ \t]+')
    if ($next.Success) { $tail = $tail.Substring(0, $next.Index) }
    if (-not $tail.Trim()) { throw "Changelog section $Version is empty." }
    $notes = ConvertTo-ReleaseNotes $tail  # without the heading: the release title has the version

    Write-Host "Preparing $tag from $commit (static gates$(if ($CI) { ', CI mode' }))"
    # build.ps1 pins v145 and disables post-build events; package.ps1 builds with it too (-Public).
    # CI: the runner's newest toolset, and no /analyze gate (as in ci.yml).
    $buildArgs = if ($CI) { @{ Toolset = 'auto'; SkipAnalysis = $true } } else { @{} }
    $build = Join-Path $root 'build.ps1'
    Invoke-Checked { & $build @buildArgs | Out-Host } "$build failed (exit {exit})"
    # Unicorn's first-chance exceptions make the faulthandler dump stacks into the log (AGENTS.md "Build and gates").
    if (-not $env:PYTEST_ADDOPTS) { $env:PYTEST_ADDOPTS = '-p no:faulthandler' }
    if ($CI) {
        # As scripts\pytest_nogame.ps1: an empty folder for the game files, so the tests that need them skip.
        $noGame = Join-Path ([IO.Path]::GetTempPath()) 'rsxr-no-game-files'
        New-Item -ItemType Directory -Force $noGame | Out-Null
        if (Get-ChildItem -LiteralPath $noGame -Force) { throw "$noGame is not empty" }
        $env:RSXR_GAME_FILES = $noGame
    }
    Invoke-Checked { uv run pytest tools\tests -q | Out-Host } 'uv failed (exit {exit})'
    if ($CI) {
        Write-Host 'sitecheck.py skipped: it needs the game executable. Run it locally before tagging (docs/RELEASING.md).'
    } else {
        Invoke-Checked { uv run python tools\sitecheck.py | Out-Host } 'uv failed (exit {exit})'
    }
    Invoke-Checked { uv run python tools\check_exports.py bin\Release\dinput8.dll | Out-Host } 'uv failed (exit {exit})'
    Assert-Clean
    $package = Join-Path $PSScriptRoot 'package.ps1'
    Invoke-Checked { & $package @buildArgs | Out-Host } "$package failed (exit {exit})"
    Assert-Clean
    # package.ps1 rebuilds with -Public: check the exports of the DLL that ships, not only the full build's.
    Invoke-Checked { uv run python tools\check_exports.py bin\Release\dinput8.dll | Out-Host } 'uv failed (exit {exit})'

    # package.ps1 names its zip after the commit; the release asset carries the version.
    $built = Join-Path $root "dist\rsxr-$short.zip"
    if (-not (Test-Path -LiteralPath $built -PathType Leaf)) { throw "Missing release artifact: $built" }
    $zip = Join-Path $root "dist\rsxr-$Version.zip"
    Move-Item -LiteralPath $built -Destination $zip -Force
    # The symbols zip (dinput8.pdb and a copy of dinput8.dll) is a separate asset, never part of the player zip.
    $builtSymbols = Join-Path $root "dist\rsxr-$short-symbols.zip"
    if (-not (Test-Path -LiteralPath $builtSymbols -PathType Leaf)) { throw "Missing release artifact: $builtSymbols" }
    $symbols = Join-Path $root "dist\rsxr-$Version-symbols.zip"
    Move-Item -LiteralPath $builtSymbols -Destination $symbols -Force
    $dll = Join-Path $root 'bin\Release\dinput8.dll'
    foreach ($file in @($zip, $symbols, $dll)) {
        if (-not (Test-Path -LiteralPath $file -PathType Leaf)) { throw "Missing release artifact: $file" }
    }
    $sums = Join-Path $root 'dist\SHA256SUMS.txt'
    # Filenames are relative to dist (the DLL: to the zip) so standard checksum tools can verify the files.
    $hashes = @(
        (Get-FileHash -LiteralPath $zip -Algorithm SHA256).Hash.ToLowerInvariant() + '  ' + [IO.Path]::GetFileName($zip)
        (Get-FileHash -LiteralPath $symbols -Algorithm SHA256).Hash.ToLowerInvariant() + '  ' + [IO.Path]::GetFileName($symbols)
        (Get-FileHash -LiteralPath $dll -Algorithm SHA256).Hash.ToLowerInvariant() + '  bin/Release/dinput8.dll'
    )
    [IO.File]::WriteAllLines($sums, [string[]]$hashes, [Text.Encoding]::ASCII)
    $notesPath = Join-Path $root "dist\release-notes-$Version.md"
    [IO.File]::WriteAllText($notesPath, $notes, [Text.UTF8Encoding]::new($false))

    $tagArgs = @('tag', '-a', $tag, $commit, '-m', "RS Extended Range $Version")
    $releaseArgs = @('release', 'create', $tag, '--target', $commit, '--title', "RS Extended Range $Version",
                     '--notes-file', $notesPath, $zip, $symbols, $sums)
    Write-Host 'Prepared release artifacts. Commands (PowerShell, from this repository):'
    Write-Host ('git tag ' + (($tagArgs[1..($tagArgs.Count - 1)] | ForEach-Object { Quote-Argument $_ }) -join ' '))
    Write-Host ('gh release create ' + (($releaseArgs[2..($releaseArgs.Count - 1)] | ForEach-Object { Quote-Argument $_ }) -join ' '))
    if ($Publish) {
        # gh creates the remote tag at this exact commit if it does not already exist.
        # Check the remote explicitly before creating even a local release tag.
        $remote = @(git ls-remote --exit-code --tags origin "refs/tags/$tag")
        $remoteExit = $LASTEXITCODE
        if ($remoteExit -eq 0) { throw "Tag $tag already exists on origin." }
        if ($remoteExit -ne 2) { throw "Cannot check origin tag (exit $remoteExit)." }
        Invoke-Checked { gh auth status | Out-Host } 'gh failed (exit {exit})'
        Assert-Clean
        Invoke-Checked { git @tagArgs | Out-Host } 'git failed (exit {exit})'
        try {
            Invoke-Checked { gh @releaseArgs | Out-Host } 'gh failed (exit {exit})'
        } catch {
            # No release was created: do not leave the local tag behind (a retry would stop at "tag already exists").
            git tag -d $tag | Out-Host
            throw
        }
    } else {
        Write-Host 'Dry run complete: no tag created and no release published.'
    }
} finally { Pop-Location }
